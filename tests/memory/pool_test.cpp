#include <ecscope/memory/pool.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecscope::memory::PoolAllocator;

struct Block {
    unsigned char* start;
    std::size_t size;
    unsigned char content;
};

bool keeps_its_content(const Block& block) {
    return std::all_of(block.start, block.start + block.size,
                       [&block](unsigned char byte) { return byte == block.content; });
}

// Takes blocks and gives them back in random order. Each one is filled with its
// own number, so a block with two owners would lose its content.
TEST(PoolAllocator, NeverGivesABlockThatIsInUse) {
    constexpr unsigned seed = 20250917;
    SCOPED_TRACE("seed " + std::to_string(seed));
    std::mt19937 random(seed);
    PoolAllocator pool(48, 16, 16, "test");
    std::vector<Block> in_use;

    for (int step = 0; step < 5000; ++step) {
        SCOPED_TRACE("step " + std::to_string(step));
        if (in_use.empty() || random() % 5 < 3) {
            auto* start = static_cast<unsigned char*>(pool.allocate());
            ASSERT_NE(start, nullptr);
            ASSERT_EQ(reinterpret_cast<std::uintptr_t>(start) % 16, 0u);
            in_use.push_back({start, pool.block_size(), static_cast<unsigned char>(step)});
            std::memset(start, in_use.back().content, pool.block_size());
        } else {
            std::swap(in_use[random() % in_use.size()], in_use.back());
            ASSERT_TRUE(keeps_its_content(in_use.back()));
            pool.deallocate(in_use.back().start);
            in_use.pop_back();
        }
        ASSERT_EQ(pool.allocated_count(), in_use.size());
    }

    for (const Block& block : in_use) EXPECT_TRUE(keeps_its_content(block));
    EXPECT_EQ(pool.free_count(), pool.total_capacity() - in_use.size());
    EXPECT_TRUE(pool.validate_integrity());
}

TEST(PoolAllocator, UsesAgainTheBlocksThatAreGivenBack) {
    PoolAllocator pool(32, 4, 16, "test");
    const std::size_t capacity = pool.total_capacity();

    for (int i = 0; i < 100; ++i) {
        void* block = pool.allocate();
        ASSERT_NE(block, nullptr);
        pool.deallocate(block);
    }

    EXPECT_EQ(pool.total_capacity(), capacity);
    EXPECT_TRUE(pool.is_empty());
}

TEST(PoolAllocator, GrowsWhenItIsFullOnlyIfItIsAllowedTo) {
    PoolAllocator pool(32, 4, 16, "test");
    std::set<void*> blocks;
    for (int i = 0; i < 4; ++i) blocks.insert(pool.allocate());
    EXPECT_TRUE(pool.is_full());

    EXPECT_EQ(pool.try_allocate(), nullptr);
    pool.set_expansion_enabled(false);
    EXPECT_EQ(pool.allocate(), nullptr);
    EXPECT_EQ(pool.total_capacity(), 4u);

    pool.set_expansion_enabled(true);
    blocks.insert(pool.allocate());
    EXPECT_EQ(blocks.size(), 5u);
    EXPECT_FALSE(blocks.contains(nullptr));
    EXPECT_EQ(pool.total_capacity(), 8u);
}

TEST(PoolAllocator, RejectsAPointerThatIsNotOneOfItsBlocks) {
    PoolAllocator pool(32, 4, 16, "test");
    auto* block = static_cast<unsigned char*>(pool.allocate());
    int outside = 0;

    pool.deallocate(&outside);
    pool.deallocate(block + 1);

    EXPECT_FALSE(pool.owns(&outside));
    EXPECT_FALSE(pool.owns(block + 1));
    EXPECT_EQ(pool.allocated_count(), 1u);
}

TEST(PoolAllocator, AResetGivesBackEveryBlock) {
    PoolAllocator pool(32, 4, 16, "test");
    for (int i = 0; i < 6; ++i) pool.allocate();

    pool.reset();

    EXPECT_TRUE(pool.is_empty());
    EXPECT_EQ(pool.free_count(), 8u);
    EXPECT_TRUE(pool.validate_integrity());
}

TEST(PoolAllocator, ItsBlocksHaveRoomForTheTypeAndItsAlignment) {
    struct alignas(32) Matrix {
        float values[12];
    };
    PoolAllocator pool = PoolAllocator::create_for_type<Matrix>(4);

    EXPECT_GE(pool.block_size(), sizeof(Matrix));
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(pool.allocate()) % 32, 0u);
    }
}

}  // namespace
