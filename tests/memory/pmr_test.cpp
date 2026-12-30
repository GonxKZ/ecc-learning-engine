#include <ecscope/memory/pmr.hpp>

#include <gtest/gtest.h>

#include "block.hpp"
#include <cstddef>
#include <list>
#include <memory_resource>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using namespace ecscope::memory;
using ecscope::core::KB;
using test::is_aligned;

// Both have room for what the tests ask for, and no more.
struct OnAnArena {
    ArenaAllocator memory{256 * KB, "containers"};
    ArenaMemoryResource resource{memory};
};
struct OnAPool {
    PoolAllocator memory{16 * KB, 16, 64, "containers"};
    PoolMemoryResource resource{memory};

    OnAPool() { memory.set_expansion_enabled(false); }
};

template <typename Place>
class PmrContainers : public testing::Test {
protected:
    Place place_;
};
using Places = testing::Types<OnAnArena, OnAPool>;
TYPED_TEST_SUITE(PmrContainers, Places, );

TYPED_TEST(PmrContainers, AVectorTakesItsMemoryFromThere) {
    std::pmr::vector<int> numbers(&this->place_.resource);
    for (int i = 0; i < 1000; ++i) numbers.push_back(i);

    EXPECT_TRUE(this->place_.memory.owns(numbers.data()));
    for (int i = 0; i < 1000; ++i) ASSERT_EQ(numbers[static_cast<std::size_t>(i)], i);
}

TYPED_TEST(PmrContainers, AMapAndItsStringsTakeTheirMemoryFromThere) {
    std::pmr::unordered_map<int, std::pmr::string> texts(&this->place_.resource);
    const auto text = [](int i) { return std::string(100, static_cast<char>('a' + i)); };
    for (int i = 0; i < 5; ++i) texts.emplace(i, text(i));

    for (int i = 0; i < 5; ++i) {
        EXPECT_EQ(std::string_view(texts.at(i)), text(i));
        EXPECT_TRUE(this->place_.memory.owns(texts.at(i).data()));
    }
    EXPECT_EQ(texts.erase(3), 1u);
    EXPECT_FALSE(texts.contains(3));
}

TYPED_TEST(PmrContainers, ThrowWhenThereIsNoRoom) {
    std::pmr::vector<int> numbers(1000, 7, &this->place_.resource);
    EXPECT_THROW(numbers.resize(1'000'000), std::bad_alloc);
    EXPECT_EQ(numbers, std::pmr::vector<int>(1000, 7));

    std::pmr::unordered_map<int, int> squares(&this->place_.resource);
    const auto fill_the_memory = [&squares] {
        for (int i = 0; i < 10'000; ++i) squares.emplace(i, i * i);
    };
    EXPECT_THROW(fill_the_memory(), std::bad_alloc);
    EXPECT_GT(squares.size(), 5u);
    for (const auto& [number, square] : squares) ASSERT_EQ(square, number * number);
}

TYPED_TEST(PmrContainers, LeaveTheMemoryToItsOwner) {
    const test::Block block = test::fill(this->place_.resource.allocate(64), 64, 0x5A);
    {
        decltype(this->place_.resource) resource(this->place_.memory);
        const std::pmr::vector<int> numbers({1, 2, 3}, &resource);
    }

    EXPECT_TRUE(test::keeps_its_content(block));
    EXPECT_TRUE(this->place_.memory.owns(block.start));
    const std::pmr::vector<int> numbers({4, 5, 6}, &this->place_.resource);
    EXPECT_EQ(numbers.back(), 6);
}

TYPED_TEST(PmrContainers, GetTheAlignmentThatTheyAskFor) {
    std::pmr::memory_resource& resource = this->place_.resource;
    for (std::size_t alignment = 1; alignment <= 64; alignment *= 2) {
        // Something small first, so that the next free address is not aligned.
        void* const odd = resource.allocate(1, 1);
        void* const start = resource.allocate(3, alignment);
        EXPECT_TRUE(is_aligned(start, alignment)) << alignment;
        resource.deallocate(start, 3, alignment);
        resource.deallocate(odd, 1, 1);
    }

    // For zero bytes the standard also asks for an address, and different ones.
    void* const first = resource.allocate(0, 1);
    void* const second = resource.allocate(0, 1);
    EXPECT_NE(first, nullptr);
    EXPECT_NE(first, second);
}

// If they are equal, a container can take the memory of another one instead of
// copying what it has.
TYPED_TEST(PmrContainers, KnowIfTheirMemoryIsTheSame) {
    const TypeParam other;
    const decltype(this->place_.resource) same(this->place_.memory);

    EXPECT_TRUE(same == this->place_.resource);
    EXPECT_FALSE(other.resource == this->place_.resource);
    EXPECT_FALSE(*std::pmr::new_delete_resource() == this->place_.resource);
}

TEST(ArenaMemoryResource, ReleasesNothingUntilTheArenaIsReset) {
    ArenaAllocator arena(4096);
    ArenaMemoryResource resource(arena);
    {
        const std::pmr::vector<char> bytes(1000, 'x', &resource);
    }
    EXPECT_GE(arena.used_size(), 1000u);

    arena.reset();
    EXPECT_EQ(arena.used_size(), 0u);
    const std::pmr::vector<char> bytes(4096, 'x', &resource);
    EXPECT_EQ(bytes.size(), 4096u);
}

TEST(PoolMemoryResource, GivesTheBlocksBack) {
    PoolAllocator pool(64, 4);
    PoolMemoryResource resource(pool);
    {
        std::pmr::list<int> numbers(&resource);
        for (int i = 0; i < 100; ++i) numbers.push_back(i);
        EXPECT_GE(pool.allocated_count(), 100u);
    }
    EXPECT_EQ(pool.allocated_count(), 0u);
}

TEST(PoolMemoryResource, RejectsWhatDoesNotFitInABlock) {
    PoolAllocator pool(64, 4, 16);
    PoolMemoryResource resource(pool);

    EXPECT_THROW(static_cast<void>(resource.allocate(65, 8)), std::bad_alloc);
    EXPECT_THROW(static_cast<void>(resource.allocate(8, 32)), std::bad_alloc);
    EXPECT_EQ(pool.allocated_count(), 0u);
    EXPECT_NE(resource.allocate(64, 16), nullptr);
}

// The nodes of a map are small and all alike. Its table is large, and grows.
TEST(PoolMemoryResource, CanAskAnotherResourceForWhatDoesNotFit) {
    PoolAllocator pool(64, 1024);
    ArenaAllocator arena(64 * KB);
    ArenaMemoryResource tables(arena);
    PoolMemoryResource resource(pool, &tables);
    {
        std::pmr::unordered_map<int, int> squares(&resource);
        for (int i = 0; i < 1000; ++i) squares.emplace(i, i * i);

        EXPECT_EQ(squares.at(999), 998'001);
        EXPECT_GE(pool.allocated_count(), 1000u);
        EXPECT_GE(arena.used_size(), 1000 * sizeof(void*));
    }
    EXPECT_EQ(pool.allocated_count(), 0u);
    EXPECT_FALSE(resource == PoolMemoryResource(pool));
}

TEST(PoolMemoryResource, GivesBackToTheOtherResourceWhatCameFromIt) {
    PoolAllocator pool(64, 4, 16);
    PoolMemoryResource resource(pool, std::pmr::new_delete_resource());
    const test::LoggedProblems problems;

    // By its size it would go in a block, but not by its alignment.
    void* const aligned = resource.allocate(8, 64);
    resource.deallocate(aligned, 8, 64);

    EXPECT_EQ(pool.stats().total_allocations, 0u);
    EXPECT_EQ(problems.count(), 0u);
}

TEST(PoolMemoryResource, SeveralThreadsCanUseIt) {
    PoolAllocator pool(64, 16);
    PoolMemoryResource resource(pool);
    std::vector<std::thread> threads;
    for (int id = 0; id < 4; ++id) {
        threads.emplace_back([&resource, id] {
            std::pmr::list<int> numbers(&resource);
            for (int i = 0; i < 2000; ++i) {
                numbers.push_back(id);
                if (i % 3 == 0) numbers.pop_front();
            }
            for (const int number : numbers) ASSERT_EQ(number, id);
        });
    }
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(pool.allocated_count(), 0u);
}

}  // namespace
