#include <ecscope/memory/pool.hpp>

#include <gtest/gtest.h>

#include "block.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using ecscope::memory::AllocationInfo;
using ecscope::memory::make_pooled;
using ecscope::memory::PoolAllocator;
using ecscope::memory::PoolPtr;
using ecscope::memory::ScopedPool;
using test::Block;
using test::fill;
using test::is_aligned;
using test::keeps_its_content;
using test::LoggedProblems;

constexpr std::size_t largest_size = std::numeric_limits<std::size_t>::max();

// A block with a number of its own written all over it. If the block had two
// owners, or was released while in use, the number would change.
struct Numbered {
    static constexpr std::size_t words = 6;

    std::uint64_t* start;
    std::uint64_t number;

    Numbered(void* block, std::uint64_t own)
        : start(static_cast<std::uint64_t*>(block))
        , number(own) {
        std::fill_n(start, words, number);
    }
    bool is_intact() const {
        return std::all_of(start, start + words, [this](std::uint64_t word) { return word == number; });
    }
};

// Takes blocks, gives them back in any order and lets the pool shrink, with the
// number of blocks in use going up and down so that whole chunks become empty.
TEST(PoolAllocator, NeverTouchesABlockThatIsInUse) {
    constexpr unsigned seed = 20250917;
    for (const bool tracking : {true, false}) {
        SCOPED_TRACE("seed " + std::to_string(seed) + (tracking ? ", with tracking" : ", without tracking"));
        std::mt19937 random(seed);
        PoolAllocator pool(Numbered::words * sizeof(std::uint64_t), 16, 16, "test", tracking);
        std::vector<Numbered> in_use;
        std::size_t removed_chunks = 0;

        for (std::uint64_t step = 0; step < 100'000; ++step) {
            const bool growing = step / 2000 % 2 == 0;
            const unsigned choice = random() % 100;
            if (choice == 0) {
                removed_chunks += pool.shrink_pool();
            } else if (in_use.empty() || choice < (growing ? 60u : 40u)) {
                void* block = pool.allocate();
                ASSERT_NE(block, nullptr);
                ASSERT_TRUE(is_aligned(block, 16));
                in_use.emplace_back(block, step);
            } else {
                std::swap(in_use[random() % in_use.size()], in_use.back());
                ASSERT_TRUE(in_use.back().is_intact()) << "step " << step;
                pool.deallocate(in_use.back().start);
                in_use.pop_back();
            }
            ASSERT_EQ(pool.allocated_count(), in_use.size()) << "step " << step;
        }

        for (const Numbered& block : in_use) EXPECT_TRUE(block.is_intact()) << block.number;
        EXPECT_GT(removed_chunks, 0u);
        EXPECT_EQ(pool.free_count(), pool.total_capacity() - in_use.size());
        EXPECT_TRUE(pool.validate_integrity());
    }
}

TEST(PoolAllocator, UsesAgainTheBlocksThatAreGivenBack) {
    PoolAllocator pool(32, 4, 16, "test");
    const std::size_t capacity = pool.total_capacity();

    for (int i = 0; i < 1000; ++i) {
        void* block = pool.allocate();
        ASSERT_NE(block, nullptr);
        pool.deallocate(block);
    }

    EXPECT_EQ(pool.total_capacity(), capacity);
    EXPECT_TRUE(pool.is_empty());
}

TEST(PoolAllocator, TakesBackABatchFromTheLastToTheFirst) {
    PoolAllocator pool(64, 100, 16, "test");
    for (int batch = 0; batch < 10; ++batch) {
        std::vector<Block> blocks;
        for (std::size_t i = 0; i < 100; ++i) blocks.push_back(fill(pool.allocate(), 64, i));
        for (; !blocks.empty(); blocks.pop_back()) {
            EXPECT_TRUE(keeps_its_content(blocks.back()));
            pool.deallocate(blocks.back().start);
        }
        EXPECT_EQ(pool.allocated_count(), 0u);
    }
    EXPECT_EQ(pool.total_capacity(), 100u);
}

TEST(PoolAllocator, FillsTheHolesBeforeGrowing) {
    PoolAllocator pool(64, 1000, 16, "test");
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < 1000; ++i) blocks.push_back(fill(pool.allocate(), 64, i));
    std::set<void*> holes;
    for (std::size_t i = 0; i < 1000; i += 2) {
        holes.insert(blocks[i].start);
        pool.deallocate(blocks[i].start);
    }
    EXPECT_EQ(pool.get_free_list_info().max_contiguous_free, 1u);

    for (std::size_t i = 0; i < 1000; i += 2) blocks[i] = fill(pool.allocate(), 64, i);

    for (std::size_t i = 0; i < 1000; i += 2) EXPECT_EQ(holes.erase(blocks[i].start), 1u);
    for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block)) << int{block.content};
    EXPECT_EQ(pool.total_capacity(), 1000u);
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

    pool.set_max_chunks(2);
    EXPECT_FALSE(pool.expand_pool());
    EXPECT_EQ(pool.total_capacity(), 8u);
}

TEST(PoolAllocator, HasRoomAgainAfterBeingFull) {
    PoolAllocator pool(64, 1000, 16, "test");
    pool.set_expansion_enabled(false);
    std::vector<void*> blocks;
    for (int i = 0; i < 1000; ++i) blocks.push_back(pool.allocate());
    EXPECT_EQ(std::ranges::count(blocks, nullptr), 0);
    EXPECT_EQ(pool.allocate(), nullptr);

    for (int i = 0; i < 500; ++i) pool.deallocate(blocks[static_cast<std::size_t>(i)]);
    for (int i = 0; i < 500; ++i) EXPECT_NE(pool.allocate(), nullptr);
    EXPECT_EQ(pool.allocate(), nullptr);
}

TEST(PoolAllocator, ReleasesOnlyTheChunksThatNobodyUses) {
    PoolAllocator pool(32, 4, 16, "test");
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < 12; ++i) blocks.push_back(fill(pool.allocate(), 32, i));
    ASSERT_EQ(pool.chunk_count(), 3u);
    for (std::size_t i = 4; i < 8; ++i) pool.deallocate(blocks[i].start);
    blocks.erase(blocks.begin() + 4, blocks.begin() + 8);

    EXPECT_EQ(pool.shrink_pool(), 1u);

    EXPECT_EQ(pool.chunk_count(), 2u);
    EXPECT_EQ(pool.total_capacity(), 8u);
    EXPECT_EQ(pool.stats().total_memory_used, 8u * 32u);
    EXPECT_EQ(pool.shrink_pool(), 0u);
    for (std::size_t i = 12; i < 16; ++i) blocks.push_back(fill(pool.allocate(), 32, i));
    for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block)) << int{block.content};
    EXPECT_TRUE(pool.validate_integrity());
}

TEST(PoolAllocator, KeepsItsFirstChunkWhenItShrinks) {
    PoolAllocator pool(32, 4, 16, "test");
    ASSERT_TRUE(pool.expand_pool(10));

    EXPECT_EQ(pool.shrink_pool(), 1u);

    EXPECT_EQ(pool.total_capacity(), 4u);
}

TEST(PoolAllocator, RejectsABlockThatIsAlreadyFree) {
    PoolAllocator pool(64, 1000, 16, "test");
    void* block = pool.allocate();
    pool.deallocate(block);
    const LoggedProblems problems;

    pool.deallocate(block);

    EXPECT_TRUE(problems.mention("already free"));
    EXPECT_EQ(pool.allocated_count(), 0u);
    EXPECT_EQ(pool.free_count(), 1000u);
    EXPECT_NE(pool.allocate(), pool.allocate());
    EXPECT_TRUE(pool.validate_integrity());
}

TEST(PoolAllocator, RejectsAPointerThatIsNotOneOfItsBlocks) {
    PoolAllocator pool(64, 1000, 16, "test");
    PoolAllocator neighbor(64, 1000, 16, "neighbor");
    auto* block = static_cast<unsigned char*>(pool.allocate());
    std::array<unsigned char, 64> on_the_stack{};
    const auto on_the_heap = std::make_unique<std::array<unsigned char, 64>>();

    const LoggedProblems problems;
    for (void* pointer : {static_cast<void*>(on_the_stack.data()), static_cast<void*>(on_the_heap.get()),
                          neighbor.allocate(), static_cast<void*>(block + 1), static_cast<void*>(block + 16),
                          static_cast<void*>(block + pool.total_capacity() * pool.block_size())}) {
        pool.deallocate(pointer);
        EXPECT_FALSE(pool.owns(pointer));
    }
    EXPECT_EQ(problems.count(), 6u);

    pool.deallocate(nullptr);  // As with free(), it does nothing.
    EXPECT_FALSE(pool.owns(nullptr));
    EXPECT_EQ(problems.count(), 6u);
    EXPECT_TRUE(pool.owns(block));
    EXPECT_EQ(pool.allocated_count(), 1u);
    EXPECT_EQ(neighbor.allocated_count(), 1u);
}

TEST(PoolAllocator, AResetGivesBackEveryBlock) {
    PoolAllocator pool(32, 4, 16, "test");
    for (int i = 0; i < 6; ++i) pool.allocate();

    pool.reset();

    EXPECT_TRUE(pool.is_empty());
    EXPECT_EQ(pool.free_count(), 8u);
    EXPECT_TRUE(pool.get_active_allocations().empty());
    EXPECT_EQ(pool.stats().total_allocations, 6u);
    EXPECT_EQ(pool.stats().total_deallocations, 6u);
    EXPECT_TRUE(pool.validate_integrity());
    std::set<void*> blocks;
    for (int i = 0; i < 8; ++i) blocks.insert(pool.allocate());
    EXPECT_EQ(blocks.size(), 8u);

    pool.clear();
    EXPECT_EQ(pool.stats().total_allocations, 0u);
    EXPECT_EQ(pool.free_count(), 8u);
}

TEST(PoolAllocator, RemembersTheMostBlocksThatHaveBeenInUse) {
    PoolAllocator pool(32, 4, 16, "test");
    void* const first = pool.allocate();
    void* const second = pool.allocate();
    pool.deallocate(first);
    pool.deallocate(second);
    pool.allocate();

    EXPECT_EQ(pool.stats().total_allocated, 1u);
    EXPECT_EQ(pool.stats().peak_allocated, 2u);
}

TEST(PoolAllocator, CountsAgainWithoutForgettingWhatIsInUse) {
    PoolAllocator pool(32, 4, 16, "test");
    void* first = pool.allocate();
    void* second = pool.allocate();
    pool.deallocate(first);

    pool.reset_stats();
    pool.deallocate(second);

    EXPECT_EQ(pool.allocated_count(), 0u);
    EXPECT_EQ(pool.stats().peak_allocated, 1u);
    EXPECT_EQ(pool.stats().total_allocations, 1u);
    EXPECT_EQ(pool.stats().total_deallocations, 1u);
}

TEST(PoolAllocator, ItsBlocksHaveRoomForTheTypeAndItsAlignment) {
    struct alignas(32) Matrix {
        float values[12];
    };
    PoolAllocator pool = PoolAllocator::create_for_type<Matrix>(4);

    EXPECT_GE(pool.block_size(), sizeof(Matrix));
    for (int i = 0; i < 4; ++i) EXPECT_TRUE(is_aligned(pool.allocate(), 32));
}

// A free block keeps a pointer in it, whatever size and alignment were asked
// for.
TEST(PoolAllocator, ItsBlocksHaveRoomForAPointer) {
    for (const std::size_t size : {1, 4, 12, 20}) {
        for (const std::size_t alignment : {1, 2, 4}) {
            SCOPED_TRACE(std::to_string(size) + " bytes, alignment " + std::to_string(alignment));
            PoolAllocator pool(size, 8, alignment, "test");
            std::vector<Block> blocks;
            for (std::size_t i = 0; i < 8; ++i) {
                void* block = pool.allocate();
                EXPECT_TRUE(is_aligned(block, alignof(void*)));
                blocks.push_back(fill(block, pool.block_size(), i));
            }
            for (const Block& block : blocks) EXPECT_TRUE(keeps_its_content(block));
        }
    }
}

TEST(PoolAllocator, RejectsAnAlignmentThatIsNotAPowerOfTwo) {
    for (const std::size_t alignment : {std::size_t{0}, std::size_t{3}, std::size_t{48}, largest_size}) {
        EXPECT_THROW(PoolAllocator(32, 4, alignment, "test"), std::invalid_argument) << alignment;
    }
}

// The bytes of these would start again from zero and look like a few.
TEST(PoolAllocator, RejectsTheSizesThatDoNotExist) {
    EXPECT_THROW(PoolAllocator(largest_size, 1, 16, "test"), std::bad_alloc);
    EXPECT_THROW(PoolAllocator(32, largest_size / 32 + 2, 16, "test"), std::bad_alloc);

    PoolAllocator pool(32, 4, 16, "test");
    EXPECT_FALSE(pool.expand_pool(largest_size / 32 + 2));
    EXPECT_EQ(pool.total_capacity(), 4u);
    EXPECT_NE(pool.allocate(), nullptr);
}

TEST(PoolAllocator, CanStartWithoutBlocks) {
    PoolAllocator pool(32, 0, 16, "test");
    EXPECT_EQ(pool.allocate(), nullptr);
    EXPECT_EQ(pool.utilization_ratio(), 0.0);
    EXPECT_EQ(pool.get_free_list_info().fragmentation_score, 0.0);

    ASSERT_TRUE(pool.expand_pool(2));

    EXPECT_NE(pool.allocate(), nullptr);
    EXPECT_EQ(pool.utilization_ratio(), 0.5);
}

TEST(PoolAllocator, KeepsItsBlocksWhenItIsMoved) {
    PoolAllocator source(32, 4, 16, "test");
    const Block first = fill(source.allocate("first"), 32, 1);

    PoolAllocator destination(std::move(source));
    const Block second = fill(destination.allocate(), 32, 2);

    EXPECT_NE(first.start, second.start);
    EXPECT_TRUE(keeps_its_content(first));
    EXPECT_EQ(destination.allocated_count(), 2u);
    EXPECT_STREQ(destination.get_active_allocations()[0].category, "first");
    destination.deallocate(first.start);
    EXPECT_EQ(destination.allocated_count(), 1u);
    // What is left is part of the contract.
    // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    EXPECT_EQ(source.total_capacity(), 0u);
    EXPECT_FALSE(source.owns(first.start));
    EXPECT_EQ(source.allocate(), nullptr);
    EXPECT_FALSE(source.expand_pool(4));
    // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)

    PoolAllocator last(64, 2, 16, "last");
    last = std::move(destination);
    EXPECT_EQ(last.name(), "test");
    EXPECT_TRUE(last.is_allocated(second.start));
}

TEST(PoolAllocator, RemembersOnlyTheBlocksInUse) {
    PoolAllocator pool(32, 4, 16, "test");
    for (int i = 0; i < 1000; ++i) pool.deallocate(pool.allocate("short"));
    EXPECT_TRUE(pool.get_active_allocations().empty());

    void* block = POOL_ALLOC_CATEGORY(pool, "long");
    const int line = __LINE__ - 1;
    const std::vector<AllocationInfo> active = pool.get_active_allocations();
    ASSERT_EQ(active.size(), 1u);
    EXPECT_EQ(active[0].ptr, block);
    EXPECT_EQ(active[0].size, 32u);
    EXPECT_STREQ(active[0].category, "long");
    EXPECT_STREQ(active[0].file, __FILE__);
    EXPECT_EQ(active[0].line, line);

    pool.deallocate(block);
    EXPECT_FALSE(pool.find_allocation_info(block));
}

// It used to be a pointer to a list that later allocations moved.
TEST(PoolAllocator, WhatItSaysOfABlockLastsAsLongAsItIsKept) {
    PoolAllocator pool(32, 4, 16, "test");
    void* block = pool.allocate("first");

    const AllocationInfo info = pool.find_allocation_info(block).value_or(AllocationInfo{});
    for (int i = 0; i < 1000; ++i) pool.allocate("other");

    EXPECT_EQ(info.ptr, block);
    EXPECT_STREQ(info.category, "first");
}

TEST(PoolAllocator, DescribesEachBlockAndEachChunk) {
    PoolAllocator pool(32, 4, 16, "test", false);
    std::vector<void*> blocks;
    for (int i = 0; i < 5; ++i) blocks.push_back(pool.allocate());
    pool.deallocate(blocks[1]);
    pool.set_tracking_enabled(true);
    void* tracked = pool.allocate("tracked");

    const auto layout = pool.get_memory_layout();
    ASSERT_EQ(layout.size(), 8u);
    for (const auto& block : layout) {
        EXPECT_EQ(block.allocated, pool.is_allocated(block.ptr));
        EXPECT_STREQ(block.category, block.ptr == tracked ? "tracked" : nullptr);
    }
    EXPECT_EQ(std::ranges::count(layout, true, &PoolAllocator::BlockInfo::allocated), 5);

    const auto chunks = pool.get_chunk_info();
    ASSERT_EQ(chunks.size(), 2u);
    EXPECT_EQ(chunks[0].allocated_blocks + chunks[1].allocated_blocks, 5u);
    EXPECT_FALSE(chunks[0].can_be_freed);
    EXPECT_FALSE(chunks[1].can_be_freed);

    const auto free_list = pool.get_free_list_info();
    EXPECT_EQ(free_list.total_free, 3u);
    EXPECT_EQ(free_list.free_blocks.size(), 3u);
    for (void* block : free_list.free_blocks) EXPECT_FALSE(pool.is_allocated(block));
}

TEST(PoolAllocator, NoticesThatSomebodyWroteInAFreeBlock) {
    PoolAllocator pool(32, 4, 16, "test");
    void* block = pool.allocate();
    pool.deallocate(block);
    ASSERT_TRUE(pool.validate_integrity());

    const std::uintptr_t anything = 0x1234;
    std::memcpy(block, &anything, sizeof anything);

    const LoggedProblems problems;
    EXPECT_FALSE(pool.validate_integrity());
    EXPECT_TRUE(problems.mention("free blocks"));
    pool.reset();
    EXPECT_TRUE(pool.validate_integrity());
}

TEST(PoolAllocator, FillsTheBlocksToShowMistakes) {
    PoolAllocator pool(32, 1, 16, "test");
    pool.set_debug_patterns(std::byte{0x11}, std::byte{0x22});

    pool.set_debug_fill_enabled(true);
    auto* block = static_cast<unsigned char*>(pool.allocate());
    EXPECT_TRUE(keeps_its_content({block, 32, 0x11}));
    pool.deallocate(block);
    EXPECT_TRUE(keeps_its_content({block + sizeof(void*), 32 - sizeof(void*), 0x22}));

    pool.set_debug_fill_enabled(false);
    pool.allocate();
    EXPECT_TRUE(keeps_its_content({block + sizeof(void*), 32 - sizeof(void*), 0x22}));
}

// Four threads take blocks, give them back and lose nobody's content, while
// another one asks for everything that can be asked.
TEST(PoolAllocator, SeveralThreadsCanUseIt) {
    PoolAllocator pool(Numbered::words * sizeof(std::uint64_t), 16, 16, "test");
    std::atomic<bool> finished = false;
    std::array<bool, 4> intact{};
    std::vector<std::thread> threads;
    for (std::size_t id = 0; id < intact.size(); ++id) {
        threads.emplace_back([&pool, &intact, id] {
            std::mt19937 random(static_cast<unsigned>(id));
            bool all = true;
            std::vector<Numbered> in_use;
            for (std::uint64_t step = 0; step < 5000; ++step) {
                if (in_use.empty() || random() % 2 == 0) {
                    in_use.emplace_back(pool.allocate(), id << 32 | step);
                } else {
                    all = all && in_use.back().is_intact();
                    pool.deallocate(in_use.back().start);
                    in_use.pop_back();
                }
                if (step % 500 == 0) pool.shrink_pool();
            }
            for (const Numbered& block : in_use) {
                all = all && block.is_intact();
                pool.deallocate(block.start);
            }
            intact[id] = all;
        });
    }
    std::thread reader([&pool, &finished] {
        while (!finished) {
            EXPECT_TRUE(pool.validate_integrity());
            const auto stats = pool.stats();
            EXPECT_LE(stats.total_allocated, stats.total_capacity);
            pool.get_memory_layout();
            pool.get_free_list_info();
            pool.get_active_allocations();
            EXPECT_FALSE(ecscope::memory::pool_registry::generate_system_report().empty());
        }
    });
    for (std::thread& thread : threads) thread.join();
    finished = true;
    reader.join();

    for (const bool all : intact) EXPECT_TRUE(all);
    EXPECT_EQ(pool.allocated_count(), 0u);
}

TEST(PoolAllocator, WithoutThreadSafetyItWorksTheSame) {
    PoolAllocator pool(32, 4, 16, "test");
    pool.set_thread_safety_enabled(false);

    void* block = pool.allocate();
    pool.deallocate(block);
    pool.deallocate(block);

    EXPECT_FALSE(pool.is_thread_safety_enabled());
    EXPECT_EQ(pool.free_count(), 4u);
}

struct Point {
    float x = 0;
    float y = 0;
};

TEST(PoolObjects, HaveABlockIfTheyFit) {
    PoolAllocator pool = PoolAllocator::create_for_type<Point>(4);

    Point* point = pool.construct<Point>(1.0f, 2.0f);
    ASSERT_NE(point, nullptr);
    EXPECT_EQ(point->y, 2.0f);
    EXPECT_NE(pool.allocate<Point>(), nullptr);
    EXPECT_EQ(pool.allocated_count(), 2u);

    struct alignas(64) Aligned {
        char content;
    };
    const LoggedProblems problems;
    EXPECT_EQ(pool.allocate<Point>(2), nullptr);
    EXPECT_EQ(pool.allocate<Point>(largest_size / sizeof(Point) + 2), nullptr);
    EXPECT_EQ(pool.allocate<Aligned>(), nullptr);
    EXPECT_EQ(pool.construct<Aligned>(), nullptr);
    EXPECT_EQ(problems.count(), 4u);
    EXPECT_EQ(pool.allocated_count(), 2u);

    pool.destroy(point);
    EXPECT_EQ(pool.allocated_count(), 1u);
}

TEST(PoolObjects, DoNotGoInABlockWithASmallerAlignment) {
    struct alignas(64) Aligned {
        char content;
    };
    PoolAllocator pool(sizeof(Aligned), 4, 16, "test");
    const LoggedProblems problems;

    EXPECT_EQ(pool.allocate<Aligned>(), nullptr);
    EXPECT_EQ(problems.count(), 1u);
}

TEST(PoolObjects, AreDestroyedOnce) {
    const auto life = std::make_shared<int>(0);
    PoolAllocator pool = PoolAllocator::create_for_type<std::shared_ptr<int>>(4);
    auto* object = pool.construct<std::shared_ptr<int>>(life);
    EXPECT_EQ(life.use_count(), 2);

    pool.destroy(object);
    EXPECT_EQ(life.use_count(), 1);
    pool.destroy(object);
    EXPECT_EQ(life.use_count(), 1);
    EXPECT_EQ(pool.allocated_count(), 0u);
}

TEST(PoolObjects, GiveTheirBlockBackIfTheConstructorThrows) {
    struct Failing {
        Failing() { throw std::runtime_error("no"); }
    };
    PoolAllocator pool = PoolAllocator::create_for_type<Failing>(4);

    EXPECT_THROW(pool.construct<Failing>(), std::runtime_error);

    EXPECT_EQ(pool.allocated_count(), 0u);
}

TEST(PoolObjects, LiveAsLongAsTheirPointer) {
    PoolAllocator pool = PoolAllocator::create_for_type<Point>(4);
    {
        const PoolPtr<Point> without_arguments = make_pooled<Point>(pool);
        PoolPtr<Point> with_arguments = make_pooled<Point>(pool, 1.0f, 2.0f);
        ASSERT_NE(without_arguments, nullptr);
        EXPECT_EQ(with_arguments->x, 1.0f);

        const PoolPtr<Point> moved = std::move(with_arguments);
        EXPECT_EQ(moved->y, 2.0f);
        EXPECT_EQ(pool.allocated_count(), 2u);
    }
    EXPECT_EQ(pool.allocated_count(), 0u);
}

// Seen as one of its bases, an object may not begin where its block does, and
// the pool would not find it.
struct Named {
    virtual ~Named() = default;
};
struct Drawn {
    virtual ~Drawn() = default;
};
struct Ship : Named, Drawn {};
static_assert(std::is_constructible_v<std::unique_ptr<Drawn>, std::unique_ptr<Ship>>);
static_assert(!std::is_constructible_v<PoolPtr<Drawn>, PoolPtr<Ship>>);

TEST(ScopedPool, DestroysItsObjectsFromTheLastToTheFirst) {
    struct Noted {
        std::vector<int>& notes;
        int number;
        Noted(std::vector<int>& list, int own)
            : notes(list)
            , number(own) {}
        ~Noted() { notes.push_back(number); }
    };
    std::vector<int> notes;
    {
        ScopedPool<Noted> pool(2);
        for (int i = 1; i <= 3; ++i) ASSERT_NE(pool.construct(notes, i), nullptr);
        EXPECT_EQ(pool.pool().allocated_count(), 3u);
    }
    EXPECT_EQ(notes, (std::vector<int>{3, 2, 1}));
}

// A tree in which each node builds its child in the same pool. The parent is
// finished later, so it goes first and can still use its child.
TEST(ScopedPool, DestroysTheObjectsThatOthersBuild) {
    struct Node {
        std::vector<int>& notes;
        int depth;
        Node* child;
        Node(ScopedPool<Node>& pool, std::vector<int>& list, int own)
            : notes(list)
            , depth(own)
            , child(own == 3 ? nullptr : pool.construct(pool, list, own + 1)) {}
        ~Node() { notes.push_back(depth); }
    };
    std::vector<int> notes;
    {
        ScopedPool<Node> pool(2);
        const Node* const root = pool.construct(pool, notes, 1);
        ASSERT_NE(root, nullptr);
        EXPECT_EQ(root->depth, 1);
        ASSERT_NE(root->child, nullptr);
        EXPECT_EQ(root->child->depth, 2);
        EXPECT_EQ(pool.pool().allocated_count(), 3u);
    }
    EXPECT_EQ(notes, (std::vector<int>{1, 2, 3}));
}

TEST(PoolRegistry, AddsUpAndDescribesThePoolsThatAreAlive) {
    using namespace ecscope::memory::pool_registry;
    const std::size_t before = get_all_pools().size();
    const auto sum_before = get_combined_stats();
    {
        PoolAllocator first(32, 4, 16, "first");
        PoolAllocator second(64, 8, 16, "second");
        first.allocate();
        second.allocate();
        second.allocate();

        EXPECT_EQ(get_all_pools().size(), before + 2);
        EXPECT_EQ(get_combined_stats().total_capacity, sum_before.total_capacity + 12);
        EXPECT_EQ(get_combined_stats().total_allocated, sum_before.total_allocated + 3);
        const std::string report = generate_system_report();
        EXPECT_NE(report.find("'first': 1 of 4 blocks of 32 bytes in use"), std::string::npos) << report;
        EXPECT_NE(report.find("'second': 2 of 8 blocks of 64 bytes in use"), std::string::npos) << report;
        EXPECT_NE(first.generate_diagnostic_report().find("In use: 1 of 4 (25.0 %), 1 at most"), std::string::npos)
            << first.generate_diagnostic_report();
    }
    EXPECT_EQ(get_all_pools().size(), before);
}

TEST(PoolRegistry, FollowsAPoolThatIsMoved) {
    using namespace ecscope::memory::pool_registry;
    PoolAllocator source(32, 4, 16, "moved");
    const PoolAllocator destination(std::move(source));

    const std::vector<PoolAllocator*> alive = get_all_pools();
    EXPECT_NE(std::find(alive.begin(), alive.end(), &destination), alive.end());
}

}  // namespace
