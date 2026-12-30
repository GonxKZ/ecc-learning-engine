#include <ecscope/memory/arena.hpp>

#include <gtest/gtest.h>

#include "block.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using ecscope::core::KB;
using ecscope::core::MB;
using ecscope::memory::arena_allocate;
using ecscope::memory::arena_construct;
using ecscope::memory::ArenaAllocator;
using ecscope::memory::ScopedArena;
using test::Block;
using test::fill;
using test::is_aligned;
using test::keeps_its_content;

constexpr std::size_t largest_size = std::numeric_limits<std::size_t>::max();

TEST(ArenaAllocator, GivesAlignedBlocksThatDoNotOverlap) {
    constexpr unsigned seed = 20250917;
    SCOPED_TRACE("seed " + std::to_string(seed));
    std::mt19937 random(seed);
    std::uniform_int_distribution<std::size_t> any_size(1, 200);
    std::uniform_int_distribution<int> any_exponent(0, 6);  // alignments from 1 to 64

    ArenaAllocator arena(64 * KB, "test");
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < 200; ++i) {
        const std::size_t size = any_size(random);
        const std::size_t alignment = std::size_t{1} << any_exponent(random);
        void* start = arena.allocate(size, alignment);
        ASSERT_NE(start, nullptr);
        EXPECT_TRUE(is_aligned(start, alignment)) << "block " << i << ", alignment " << alignment;
        EXPECT_TRUE(arena.owns(start));
        blocks.push_back(fill(start, size, i));
    }

    for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block)) << int{block.content};
}

TEST(ArenaAllocator, KeepsTheContentOfSmallAndLargeBlocks) {
    ArenaAllocator arena(1 * MB, "test");
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < 1000; ++i) blocks.push_back(fill(arena.allocate(8 + i % 16), 8 + i % 16, i));
    for (std::size_t i = 0; i < 10; ++i) {
        const std::size_t size = 1024 + 128 * i;
        blocks.push_back(fill(arena.allocate(size), size, 100 + i));
    }

    for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block)) << int{block.content};
}

// The sum of a size like these and of what is in use starts again from zero, so
// comparing that sum with the size of the arena would let them in.
TEST(ArenaAllocator, RejectsTheSizesThatDoNotFit) {
    ArenaAllocator arena(1 * MB, "test");
    arena.allocate(1, 1);

    for (const std::size_t size : {largest_size, largest_size - 7, largest_size - 40, 1 * MB, 1 * MB + 1}) {
        SCOPED_TRACE("size " + std::to_string(size));
        for (const std::size_t alignment : {1, 16, 4096}) {
            EXPECT_FALSE(arena.can_allocate(size, alignment));
            EXPECT_EQ(arena.allocate(size, alignment), nullptr);
            EXPECT_EQ(arena.try_allocate(size, alignment), nullptr);
        }
    }
    EXPECT_EQ(arena.used_size(), 1u);
    EXPECT_EQ(arena.stats().allocation_count, 1u);
}

TEST(ArenaAllocator, GivesAllItsMemoryInOneBlock) {
    ArenaAllocator arena(1 * MB, "test");
    EXPECT_EQ(arena.allocate(1 * MB + 1), nullptr);

    void* all = arena.allocate(1 * MB);

    ASSERT_NE(all, nullptr);
    EXPECT_TRUE(keeps_its_content(fill(all, 1 * MB, 7)));
    EXPECT_EQ(arena.available_size(), 0u);
    EXPECT_EQ(arena.allocate(1, 1), nullptr);
}

TEST(ArenaAllocator, GivesTheAlignmentThatIsAskedFor) {
    ArenaAllocator arena(1 * MB, "test");
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2) {
        SCOPED_TRACE("alignment " + std::to_string(alignment));
        ASSERT_NE(arena.allocate(1, 1), nullptr);  // The next free byte is at an odd distance.
        EXPECT_TRUE(arena.can_allocate(24, alignment));
        void* block = arena.allocate(24, alignment);
        ASSERT_NE(block, nullptr);
        EXPECT_TRUE(is_aligned(block, alignment));
    }
}

TEST(ArenaAllocator, RejectsAnAlignmentThatIsNotAPowerOfTwo) {
    ArenaAllocator arena(1 * MB, "test");
    const Block before = fill(arena.allocate(16), 16, 7);

    for (const std::size_t alignment : {std::size_t{0}, std::size_t{3}, std::size_t{48}, largest_size}) {
        SCOPED_TRACE("alignment " + std::to_string(alignment));
        EXPECT_FALSE(arena.can_allocate(8, alignment));
        EXPECT_EQ(arena.allocate(8, alignment), nullptr);
        EXPECT_EQ(arena.try_allocate(8, alignment), nullptr);
    }
    EXPECT_EQ(arena.used_size(), 16u);
    EXPECT_TRUE(keeps_its_content(before));
}

TEST(ArenaAllocator, GivesNothingWhenZeroBytesAreAskedFor) {
    ArenaAllocator arena(1 * MB, "test");

    EXPECT_FALSE(arena.can_allocate(0));
    EXPECT_EQ(arena.allocate(0), nullptr);
    EXPECT_EQ(arena.try_allocate(0), nullptr);
    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(arena.stats().allocation_count, 0u);
}

TEST(ArenaAllocator, AnEmptyOneHasNoRoom) {
    ArenaAllocator arena(0, "test");

    EXPECT_EQ(arena.allocate(1, 1), nullptr);
    EXPECT_EQ(arena.usage_ratio(), 0.0);
}

TEST(ArenaAllocator, ThrowsWhenItsMemoryCannotExist) {
    EXPECT_THROW(ArenaAllocator(largest_size, "test"), std::bad_alloc);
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

TEST(ArenaAllocator, HasRoomAgainAfterBeingFull) {
    ArenaAllocator arena(1 * MB, "test");
    for (int life = 0; life < 2; ++life) {
        for (int i = 0; i < 1024; ++i) ASSERT_NE(arena.allocate(1024), nullptr) << "block " << i;
        EXPECT_EQ(arena.allocate(1, 1), nullptr);
        arena.reset();
    }
}

// The padding depends on where the previous block ends, so a size is not
// rounded up to its alignment.
TEST(ArenaAllocator, UsesOnlyWhatIsAskedForAndThePadding) {
    ArenaAllocator arena(1 * KB, "test");

    arena.allocate(5, 8);
    EXPECT_EQ(arena.used_size(), 5u);
    EXPECT_EQ(arena.stats().wasted_bytes, 0u);

    arena.allocate(8, 8);
    EXPECT_EQ(arena.used_size(), 16u);
    EXPECT_EQ(arena.stats().wasted_bytes, 3u);

    arena.reset();
    EXPECT_EQ(arena.stats().wasted_bytes, 0u);
}

TEST(ArenaAllocator, ItsBlocksReachItsFirstAndItsLastByte) {
    ArenaAllocator arena(1 * MB, "test");
    const Block first = fill(arena.allocate(256 * KB), 256 * KB, 1);
    const Block rest = fill(arena.allocate(arena.available_size()), 768 * KB, 2);

    EXPECT_EQ(arena.available_size(), 0u);
    EXPECT_EQ(first.start + first.size, rest.start);
    EXPECT_TRUE(keeps_its_content(first));
    EXPECT_TRUE(keeps_its_content(rest));
    EXPECT_TRUE(arena.owns(first.start));
    EXPECT_TRUE(arena.owns(rest.start + rest.size - 1));
    EXPECT_FALSE(arena.owns(rest.start + rest.size));
}

TEST(ArenaAllocator, StartsAgainAfterAReset) {
    ArenaAllocator arena(1024, "test");
    void* first = arena.allocate(100, 1);
    arena.allocate(200, 1);

    arena.reset();

    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(arena.stats().active_allocations, 0u);
    EXPECT_TRUE(arena.get_active_allocations().empty());
    EXPECT_EQ(arena.get_allocation_size(first), 0u);
    EXPECT_EQ(arena.allocate(100, 1), first);
    EXPECT_EQ(arena.stats().allocation_count, 3u);
    EXPECT_EQ(arena.stats().peak_usage, 300u);
}

TEST(ArenaAllocator, ForgetsWhatItCountedWhenItIsCleared) {
    ArenaAllocator arena(1024, "test");
    arena.allocate(100, 1);

    arena.clear();

    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(arena.stats().allocation_count, 0u);
    EXPECT_EQ(arena.stats().peak_usage, 100u);
}

TEST(ArenaAllocator, KnowsWhichMemoryIsItsOwn) {
    ArenaAllocator arena(1024, "test");
    ArenaAllocator other(1024, "other");
    void* mine = arena.allocate(16);

    EXPECT_TRUE(arena.owns(mine));
    EXPECT_FALSE(other.owns(mine));
    EXPECT_FALSE(arena.owns(nullptr));
}

TEST(ArenaAllocator, KnowsTheSizeOfWhatIsAlive) {
    ArenaAllocator arena(1024, "test");
    const void* first = arena.allocate(100, 1);
    const void* second = arena.allocate(50, 1);

    EXPECT_EQ(arena.get_allocation_size(first), 100u);
    EXPECT_EQ(arena.get_allocation_size(second), 50u);
    EXPECT_EQ(arena.get_allocation_size(static_cast<const char*>(first) + 1), 0u);
    EXPECT_EQ(arena.get_allocation_size(&arena), 0u);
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
    EXPECT_EQ(destination.get_allocation_size(number), sizeof(int));
}

TEST(ArenaAllocator, IsLeftWithoutMemoryWhenItIsMoved) {
    ArenaAllocator source(1024, "test");
    arena_allocate<int>(source);
    ArenaAllocator destination(64, "destination");

    destination = std::move(source);

    // What is left is part of the contract.
    // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    EXPECT_EQ(source.total_size(), 0u);
    EXPECT_EQ(source.stats().used_size, 0u);
    EXPECT_EQ(source.allocate(1, 1), nullptr);
    // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    EXPECT_EQ(destination.total_size(), 1024u);
    EXPECT_EQ(destination.used_size(), sizeof(int));
}

TEST(ArenaAllocator, FillsTheMemoryToShowMistakes) {
    ArenaAllocator arena(64, "test");
    arena.set_debug_patterns(std::byte{0x11}, std::byte{0x22});
    arena.set_debug_fill_enabled(true);

    auto* const start = static_cast<unsigned char*>(arena.allocate(16, 1));
    EXPECT_TRUE(keeps_its_content({start, 16, 0x11}));
    arena.reset();
    EXPECT_TRUE(keeps_its_content({start, 16, 0x22}));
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

TEST(ArenaAllocator, ARecordOfAMacroSaysWhereItWasCalled) {
    ArenaAllocator arena(1024, "test");
    const double* numbers = ARENA_ALLOC_T(arena, double, 4);
    const int line = __LINE__ - 1;

    ASSERT_NE(numbers, nullptr);
    const auto records = arena.get_active_allocations();
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(records[0].ptr, numbers);
    EXPECT_EQ(records[0].size, 4 * sizeof(double));
    EXPECT_STREQ(records[0].category, "double");
    EXPECT_STREQ(records[0].file, __FILE__);
    EXPECT_EQ(records[0].line, line);
}

// One arena is for one thread, but each thread can have its own while others
// create, destroy and list them.
TEST(ArenaAllocator, EachThreadCanHaveItsOwn) {
    std::array<bool, 4> kept{};
    std::vector<std::thread> threads;
    for (std::size_t id = 0; id < kept.size(); ++id) {
        threads.emplace_back([&kept, id] {
            bool all = true;
            for (int life = 0; life < 20; ++life) {
                ArenaAllocator arena(16 * KB, "thread");
                std::vector<Block> blocks;
                for (int i = 0; i < 50; ++i) blocks.push_back(fill(arena.allocate(100), 100, id));
                all = all && std::all_of(blocks.begin(), blocks.end(), keeps_its_content);
                all = all && !ecscope::memory::arena_registry::get_all_arenas().empty();
            }
            kept[id] = all;
        });
    }
    for (std::thread& thread : threads) thread.join();

    for (const bool all : kept) EXPECT_TRUE(all);
}

TEST(ArenaCheckpoint, ReleasesWhatCameAfterIt) {
    ArenaAllocator arena(1024, "test");
    const Block kept = fill(arena.allocate(16, 1), 16, 1);
    const auto outer = arena.create_checkpoint();
    const Block second = fill(arena.allocate(32, 1), 32, 2);
    const auto inner = arena.create_checkpoint();
    arena.allocate(64, 1);

    arena.restore_checkpoint(inner);
    EXPECT_EQ(arena.used_size(), 48u);
    EXPECT_TRUE(keeps_its_content(second));

    arena.restore_checkpoint(outer);
    EXPECT_EQ(arena.used_size(), 16u);
    EXPECT_TRUE(keeps_its_content(kept));
    EXPECT_EQ(arena.allocate(32, 1), second.start);
}

TEST(ArenaCheckpoint, KeepsTheCountOfWhatIsAlive) {
    for (const bool tracking : {true, false}) {
        SCOPED_TRACE(tracking ? "with tracking" : "without tracking");
        ArenaAllocator arena(1 * KB, "test", tracking);
        for (int i = 0; i < 5; ++i) arena.allocate(16);
        const auto checkpoint = arena.create_checkpoint();

        for (int i = 0; i < 4; ++i) {
            arena.allocate(1, 1);
            arena.allocate(16);
            arena.restore_checkpoint(checkpoint);
            EXPECT_EQ(arena.stats().active_allocations, 5u);
            EXPECT_EQ(arena.stats().wasted_bytes, 0u);
            EXPECT_EQ(arena.get_active_allocations().size(), tracking ? 5u : 0u);
        }
        EXPECT_EQ(arena.stats().allocation_count, 13u);
    }
}

// The reset has already released what the checkpoint was going to release, and
// what is alive now came later.
TEST(ArenaCheckpoint, DoesNothingAfterAReset) {
    ArenaAllocator arena(1024, "test");
    arena.allocate(16, 1);
    const auto checkpoint = arena.create_checkpoint();
    arena.reset();
    const Block later = fill(arena.allocate(64, 1), 64, 7);

    arena.restore_checkpoint(checkpoint);

    EXPECT_EQ(arena.used_size(), 64u);
    EXPECT_TRUE(keeps_its_content(later));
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

// With a copy, each of them would release at its end what the other one uses.
static_assert(!std::is_copy_constructible_v<ScopedArena>);
static_assert(!std::is_copy_assignable_v<ScopedArena>);

// The bytes of so many elements start again from zero and look like eight.
TEST(ArenaAllocate, RejectsACountThatDoesNotFitInMemory) {
    constexpr std::size_t count = largest_size / sizeof(std::uint64_t) + 2;
    ArenaAllocator arena(1024, "test");

    EXPECT_EQ(arena_allocate<std::uint64_t>(arena, count), nullptr);
    EXPECT_EQ(ARENA_ALLOC_T(arena, std::uint64_t, count), nullptr);
    ScopedArena scope(arena);
    EXPECT_EQ(scope.allocate<std::uint64_t>(count), nullptr);
    EXPECT_EQ(arena.used_size(), 0u);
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

// An arena never calls a destructor, so an object that needs one does not go in
// it: a string would lose the memory of its text.
template <typename T>
concept ArenaConstructs = requires(ArenaAllocator& arena) { arena_construct<T>(arena); };
static_assert(ArenaConstructs<int>);
static_assert(!ArenaConstructs<std::string>);

TEST(ArenaRegistry, HasTheArenasThatAreAlive) {
    using ecscope::memory::arena_registry::get_all_arenas;
    const std::size_t before = get_all_arenas().size();
    {
        ArenaAllocator arena(1024, "test");
        const std::vector<ArenaAllocator*> alive = get_all_arenas();
        EXPECT_EQ(alive.size(), before + 1);
        EXPECT_NE(std::find(alive.begin(), alive.end(), &arena), alive.end());
    }
    EXPECT_EQ(get_all_arenas().size(), before);
}

TEST(ArenaRegistry, FollowsAnArenaThatIsMoved) {
    ArenaAllocator source(1024, "test");
    const ArenaAllocator destination(std::move(source));

    const std::vector<ArenaAllocator*> alive = ecscope::memory::arena_registry::get_all_arenas();
    EXPECT_NE(std::find(alive.begin(), alive.end(), &destination), alive.end());
}

TEST(ArenaRegistry, AddsUpWhatTheArenasUse) {
    using ecscope::memory::arena_registry::get_combined_stats;
    const auto before = get_combined_stats();
    ArenaAllocator first(1024, "first");
    ArenaAllocator second(2048, "second");
    first.allocate(100, 1);
    second.allocate(200, 1);

    const auto after = get_combined_stats();

    EXPECT_EQ(after.total_size, before.total_size + 3072);
    EXPECT_EQ(after.used_size, before.used_size + 300);
    EXPECT_EQ(after.active_allocations, before.active_allocations + 2);
}

}  // namespace
