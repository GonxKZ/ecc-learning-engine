#include <ecscope/memory/arena.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecscope::memory::arena_allocate;
using ecscope::memory::arena_construct;
using ecscope::memory::ArenaAllocator;
using ecscope::memory::ScopedArena;

bool is_aligned(const void* pointer, std::size_t alignment) {
    return reinterpret_cast<std::uintptr_t>(pointer) % alignment == 0;
}

struct Block {
    unsigned char* start;
    std::size_t size;
    unsigned char content;
};

bool keeps_its_content(const Block& block) {
    return std::all_of(block.start, block.start + block.size,
                       [&block](unsigned char byte) { return byte == block.content; });
}

// Each block is filled with its own number. If two overlapped, one of them
// would lose its content.
TEST(ArenaAllocator, GivesAlignedBlocksThatDoNotOverlap) {
    constexpr unsigned seed = 20250917;
    SCOPED_TRACE("seed " + std::to_string(seed));
    std::mt19937 random(seed);
    std::uniform_int_distribution<std::size_t> any_size(1, 200);
    std::uniform_int_distribution<int> any_exponent(0, 6);  // alignments from 1 to 64

    ArenaAllocator arena(64 * ecscope::core::KB, "test");
    std::vector<Block> blocks;
    for (int i = 0; i < 200; ++i) {
        const std::size_t size = any_size(random);
        const std::size_t alignment = std::size_t{1} << any_exponent(random);
        auto* start = static_cast<unsigned char*>(arena.allocate(size, alignment));
        ASSERT_NE(start, nullptr);
        EXPECT_TRUE(is_aligned(start, alignment)) << "block " << i << ", alignment " << alignment;
        EXPECT_TRUE(arena.owns(start));
        blocks.push_back({start, size, static_cast<unsigned char>(i)});
        std::memset(start, blocks.back().content, size);
    }

    for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block)) << int{block.content};
}

TEST(ArenaAllocator, ReturnsNullWhenThereIsNoRoomAndCanStillGiveLess) {
    ArenaAllocator arena(128, "test");
    ASSERT_NE(arena.allocate(96, 1), nullptr);

    EXPECT_FALSE(arena.can_allocate(33, 1));
    EXPECT_EQ(arena.allocate(33, 1), nullptr);
    EXPECT_EQ(arena.used_size(), 96u);

    EXPECT_NE(arena.allocate(32, 1), nullptr);
    EXPECT_EQ(arena.available_size(), 0u);
}

TEST(ArenaAllocator, StartsAgainAfterAReset) {
    ArenaAllocator arena(1024, "test");
    void* first = arena.allocate(100, 1);
    arena.allocate(200, 1);

    arena.reset();

    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(arena.allocate(100, 1), first);
    EXPECT_EQ(arena.stats().peak_usage, 300u);
}

TEST(ArenaAllocator, KnowsWhichMemoryIsItsOwn) {
    ArenaAllocator arena(1024, "test");
    ArenaAllocator other(1024, "other");
    void* mine = arena.allocate(16);

    EXPECT_TRUE(arena.owns(mine));
    EXPECT_FALSE(other.owns(mine));
    EXPECT_FALSE(arena.owns(nullptr));
}

TEST(ArenaAllocator, KeepsItsMemoryWhenItIsMoved) {
    ArenaAllocator source(1024, "test");
    int* number = arena_allocate<int>(source);
    ASSERT_NE(number, nullptr);
    *number = 7;

    ArenaAllocator destination(std::move(source));

    EXPECT_EQ(*number, 7);
    EXPECT_TRUE(destination.owns(number));
    EXPECT_EQ(destination.used_size(), sizeof(int));
    EXPECT_EQ(destination.name(), "test");
}

TEST(ArenaAllocator, ItsLayoutCoversAllTheMemory) {
    ArenaAllocator arena(1024, "test");
    arena.allocate(100, 1, "names");
    arena.allocate(64, 64, "matrices");  // Starts at 128 and leaves a gap of 28.

    const auto regions = arena.get_memory_layout();

    ASSERT_EQ(regions.size(), 4u);
    EXPECT_TRUE(regions[0].allocated);
    EXPECT_STREQ(regions[0].category, "names");
    EXPECT_FALSE(regions[1].allocated);
    EXPECT_EQ(regions[1].size, 28u);
    EXPECT_TRUE(regions[2].allocated);
    EXPECT_STREQ(regions[2].category, "matrices");
    EXPECT_EQ(regions[2].offset, 128u);
    EXPECT_FALSE(regions[3].allocated);
    std::size_t covered = 0;
    for (const auto& region : regions) {
        EXPECT_EQ(region.offset, covered);
        covered += region.size;
    }
    EXPECT_EQ(covered, 1024u);
}

TEST(ScopedArena, GivesBackWhatWasAllocatedInItsScope) {
    ArenaAllocator arena(1024, "test");
    int* before = arena_allocate<int>(arena);
    *before = 7;
    {
        ScopedArena scope(arena);
        ASSERT_NE(scope.allocate<int>(100), nullptr);
        EXPECT_EQ(arena.used_size(), 101 * sizeof(int));
    }

    EXPECT_EQ(arena.used_size(), sizeof(int));
    EXPECT_EQ(*before, 7);
}

TEST(ArenaConstruct, PassesTheArgumentsToTheConstructor) {
    struct Point {
        Point(int x_, int y_)
            : x(x_)
            , y(y_) {}
        int x;
        int y;
    };
    ArenaAllocator arena(1024, "test");

    const Point* point = arena_construct<Point>(arena, 3, 4);

    ASSERT_NE(point, nullptr);
    EXPECT_EQ(point->x, 3);
    EXPECT_EQ(point->y, 4);
}

TEST(ArenaRegistry, HasTheArenasThatAreAlive) {
    const auto is_registered = [](const ArenaAllocator* arena) {
        const auto all = ecscope::memory::arena_registry::get_all_arenas();
        return std::find(all.begin(), all.end(), arena) != all.end();
    };
    const ArenaAllocator* address = nullptr;
    {
        ArenaAllocator arena(1024, "test");
        address = &arena;
        EXPECT_TRUE(is_registered(address));
    }
    EXPECT_FALSE(is_registered(address));
}

}  // namespace
