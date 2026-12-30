#include <ecscope/memory/lockfree.hpp>

#include <gtest/gtest.h>

#include "block.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace ecscope::memory::lockfree;
using test::Block;
using test::fill;
using test::is_aligned;
using test::keeps_its_content;
using test::LoggedProblems;

// Runs the same function in several threads at once, each with its number.
template <typename Function>
void run_in_threads(std::size_t count, Function function) {
    std::vector<std::thread> threads;
    std::atomic<std::size_t> ready = 0;
    for (std::size_t id = 0; id < count; ++id) {
        threads.emplace_back([&, id] {
            // They start together, or the first one ends before the last begins.
            ++ready;
            while (ready < count) std::this_thread::yield();
            function(id);
        });
    }
    for (std::thread& thread : threads) thread.join();
}

TEST(GenerationalPointer, KeepsAPointerAndItsGeneration) {
    int value = 0;
    GenerationalPointer<int> pointer(&value, 65'535);
    EXPECT_EQ(pointer.load(), (std::pair<int*, u16>(&value, 65'535)));

    pointer.store(nullptr, 7);
    EXPECT_EQ(pointer.load(), (std::pair<int*, u16>(nullptr, 7)));

    // NOLINTNEXTLINE(performance-no-int-to-ptr): nobody reads what is there.
    auto* const last_address = reinterpret_cast<int*>(static_cast<std::uintptr_t>(0x0000'FFFF'FFFF'FFFC));
    EXPECT_EQ(GenerationalPointer<int>::unpack(GenerationalPointer<int>::pack(last_address, 0)).first, last_address);
}

// A thread reads A. Before it goes on, others change it to B and back to A.
TEST(GenerationalPointer, NoticesThatItChangedAndCameBack) {
    int a = 0;
    int b = 0;
    std::atomic<int*> plain = &a;
    GenerationalPointer<int> with_generation(&a);
    int* seen = plain.load();
    auto [seen_with_generation, generation] = with_generation.load();

    plain = &b;
    plain = &a;
    with_generation.store(&b, 1);
    with_generation.store(&a, 2);

    EXPECT_TRUE(plain.compare_exchange_strong(seen, &b));
    EXPECT_FALSE(with_generation.compare_exchange_strong(seen_with_generation, generation, &b, 1));
    // As with std::atomic, now it has what was there, to try again.
    EXPECT_EQ(seen_with_generation, &a);
    EXPECT_EQ(generation, 2u);
    while (!with_generation.compare_exchange_weak(seen_with_generation, generation, &b, 3)) {
    }
    EXPECT_EQ(with_generation.load(), (std::pair<int*, u16>(&b, 3)));
}

struct Node {
    int* deleted;
    Node* next_retired = nullptr;
    bool is_in_use = false;

    explicit Node(int& counter)
        : deleted(&counter) {}
    ~Node() { ++*deleted; }
};

TEST(HazardPointers, KeepANodeWhileSomeoneReadsIt) {
    using Operation = detail::HazardPointers<Node>::Operation;
    detail::HazardPointers<Node> hazards;
    int deleted = 0;
    int others_deleted = 0;
    const auto retire_others = [&](Operation& operation) {
        for (int i = 0; i < 100; ++i) operation.retire(new Node(others_deleted));
    };
    std::atomic<Node*> place = new Node(deleted);

    {
        Operation reader(hazards);
        Node* const read = reader.protect(0, place);
        Operation writer(hazards);
        writer.retire(place.exchange(nullptr));
        retire_others(writer);

        EXPECT_EQ(deleted, 0);
        EXPECT_EQ(read->deleted, &deleted);
        EXPECT_GT(others_deleted, 50);
    }
    // With nobody reading it, the next ones that are taken out make it go.
    Operation first(hazards);
    Operation second(hazards);
    retire_others(first);
    retire_others(second);
    EXPECT_EQ(deleted, 1);
}

TEST(LockFreeQueue, WhatGoesInFirstComesOutFirst) {
    LockFreeQueue<int> queue;
    EXPECT_FALSE(queue.try_dequeue());

    queue.enqueue(1);
    queue.enqueue(2);
    EXPECT_EQ(queue.try_dequeue(), 1);
    queue.enqueue(3);
    EXPECT_EQ(queue.try_dequeue(), 2);
    EXPECT_EQ(queue.try_dequeue(), 3);
    EXPECT_FALSE(queue.try_dequeue());
}

TEST(LockFreeQueue, OwnsItsValues) {
    const auto counted = std::make_shared<int>(5);
    {
        LockFreeQueue<std::shared_ptr<int>> queue;
        for (int i = 0; i < 3; ++i) queue.enqueue(counted);
        EXPECT_EQ(counted.use_count(), 4);

        EXPECT_EQ(queue.try_dequeue(), counted);
        EXPECT_EQ(counted.use_count(), 3);
    }
    EXPECT_EQ(counted.use_count(), 1);
}

TEST(LockFreeQueue, DoesNotDeleteWhatItsPointersPointTo) {
    int one = 1;
    int two = 2;
    {
        LockFreeQueue<int*> queue;
        queue.enqueue(&one);
        queue.enqueue(&two);
        EXPECT_EQ(queue.try_dequeue(), &one);
    }
    EXPECT_EQ(two, 2);
}

TEST(LockFreeQueue, TakesValuesThatCannotBeCopied) {
    LockFreeQueue<std::unique_ptr<int>> queue;
    queue.enqueue(std::make_unique<int>(7));

    const std::unique_ptr<int> value = queue.try_dequeue().value_or(nullptr);
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(*value, 7);
}

TEST(LockFreeQueue, GivesEachValueToOneThread) {
    constexpr std::size_t producers = 3;
    constexpr std::size_t consumers = 3;
    constexpr std::size_t total = 200'000;
    LockFreeQueue<std::size_t> queue;
    std::array<std::vector<std::size_t>, consumers> received;
    std::atomic<std::size_t> received_by_all = 0;

    run_in_threads(producers + consumers, [&](std::size_t id) {
        if (id < producers) {
            for (std::size_t value = id; value < total; value += producers) queue.enqueue(value);
            return;
        }
        while (received_by_all < total) {
            if (const std::optional<std::size_t> value = queue.try_dequeue()) {
                received[id - producers].push_back(*value);
                ++received_by_all;
            } else {
                std::this_thread::yield();
            }
        }
    });

    EXPECT_FALSE(queue.try_dequeue());
    std::vector<int> times(total, 0);
    for (const std::vector<std::size_t>& values : received) {
        // What one thread puts in cannot overtake itself.
        std::array<std::size_t, producers> next{};
        std::size_t out_of_order = 0;
        for (const std::size_t value : values) {
            ++times[value];
            if (value < next[value % producers]) ++out_of_order;
            next[value % producers] = value + 1;
        }
        EXPECT_EQ(out_of_order, 0u);
    }
    EXPECT_EQ(std::ranges::count(times, 1), static_cast<std::ptrdiff_t>(total));
}

// Whoever takes a value out sees everything that was written in it before.
TEST(LockFreeQueue, TheValuesArriveComplete) {
    constexpr std::size_t count = 5'000;
    LockFreeQueue<std::vector<std::size_t>> queue;

    run_in_threads(2, [&](std::size_t id) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::vector<std::size_t> expected(8, i);
            if (id == 0) {
                queue.enqueue(expected);
                continue;
            }
            std::optional<std::vector<std::size_t>> value = queue.try_dequeue();
            while (!value) {
                std::this_thread::yield();
                value = queue.try_dequeue();
            }
            ASSERT_EQ(*value, expected);
        }
    });
}

template <std::size_t Size>
struct Bytes {
    unsigned char content[Size];
};

template <typename T>
class LockFreePoolOf : public testing::Test {};

struct alignas(128) Aligned {
    char content[128];
};
using Types = testing::Types<std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t, Bytes<32>, Bytes<3>, Aligned>;
TYPED_TEST_SUITE(LockFreePoolOf, Types, );

TYPED_TEST(LockFreePoolOf, KeepsTheContentOfEachPlace) {
    LockFreeMemoryPool<TypeParam> pool;
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < 1000; ++i) {
        TypeParam* const place = pool.allocate();
        ASSERT_NE(place, nullptr);
        ASSERT_TRUE(is_aligned(place, alignof(TypeParam)));
        blocks.push_back(fill(place, sizeof(TypeParam), i % 251));
    }

    // Some come back in the middle, and are given again.
    for (std::size_t i = 0; i < blocks.size(); i += 3) {
        ASSERT_TRUE(keeps_its_content(blocks[i]));
        pool.deallocate(reinterpret_cast<TypeParam*>(blocks[i].start));
    }
    const std::size_t capacity = pool.capacity();
    for (std::size_t i = 0; i < blocks.size(); i += 3) blocks[i] = fill(pool.allocate(), sizeof(TypeParam), i % 249);

    EXPECT_TRUE(std::ranges::all_of(blocks, keeps_its_content));
    EXPECT_EQ(pool.capacity(), capacity);
}

TEST(LockFreeMemoryPool, TakesMemoryWhenItHasNoFreePlace) {
    LockFreeMemoryPool<int, 1> pool;
    EXPECT_EQ(pool.capacity(), 0u);

    // Each chunk is twice as large as the previous one.
    std::set<int*> places;
    for (const std::size_t capacity : {1, 3, 7, 15, 31, 63, 127}) {
        while (places.size() < capacity) {
            ASSERT_TRUE(places.insert(pool.allocate()).second);
            ASSERT_EQ(pool.capacity(), capacity);
        }
    }
    EXPECT_FALSE(places.contains(nullptr));
}

TEST(LockFreeMemoryPool, RejectsWhatIsNotInUse) {
    LockFreeMemoryPool<std::uint64_t> pool;
    std::uint64_t* const first = pool.allocate();
    std::uint64_t* const second = pool.allocate();
    std::uint64_t foreign = 0;
    const LoggedProblems problems;

    pool.deallocate(nullptr);
    EXPECT_EQ(problems.count(), 0u);
    pool.deallocate(&foreign);
    pool.deallocate(reinterpret_cast<std::uint64_t*>(reinterpret_cast<std::byte*>(second) + 1));
    EXPECT_EQ(problems.count(), 2u);
    EXPECT_TRUE(problems.mention("is not one of its places"));

    pool.deallocate(first);
    pool.deallocate(first);
    EXPECT_EQ(problems.count(), 3u);
    EXPECT_TRUE(problems.mention("is already free"));
    // Its place has only one owner.
    EXPECT_EQ(pool.allocate(), first);
    EXPECT_NE(pool.allocate(), first);
}

struct Counted {
    int& alive;

    Counted(int& counter, bool fails)
        : alive(counter) {
        if (fails) throw std::runtime_error("it cannot be built");
        ++alive;
    }
    ~Counted() { --alive; }
};

TEST(LockFreeMemoryPool, DestroysEachObjectOnce) {
    int alive = 0;
    LockFreeMemoryPool<Counted, 1> pool;
    Counted* const object = pool.construct(alive, false);
    EXPECT_EQ(alive, 1);

    const LoggedProblems problems;
    pool.destroy(nullptr);
    EXPECT_EQ(problems.count(), 0u);
    pool.destroy(object);
    pool.destroy(object);
    EXPECT_EQ(alive, 0);
    EXPECT_EQ(problems.count(), 1u);

    // If the object cannot be built, its place is free again.
    EXPECT_THROW(pool.construct(alive, true), std::runtime_error);
    EXPECT_EQ(pool.construct(alive, false), object);
    pool.destroy(object);
    EXPECT_EQ(pool.capacity(), 1u);
}

// Each thread writes in what it has and looks at it again before giving it
// back. If a place had two owners, one would find what the other wrote.
template <std::size_t Size>
void use_in_threads(std::size_t threads, std::size_t rounds, std::size_t at_once) {
    LockFreeMemoryPool<Bytes<Size>> pool;
    std::atomic<std::size_t> broken = 0;
    run_in_threads(threads, [&](std::size_t id) {
        std::vector<Block> mine(at_once);
        for (std::size_t round = 0; round < rounds; ++round) {
            for (Block& block : mine) block = fill(pool.allocate(), Size, id * 31 + round);
            std::this_thread::yield();
            for (const Block& block : mine) {
                if (!keeps_its_content(block)) ++broken;
                pool.deallocate(reinterpret_cast<Bytes<Size>*>(block.start));
            }
        }
    });
    EXPECT_EQ(broken, 0u);
    // Each chunk is twice the previous one, and nobody asks for one while there
    // are free places.
    EXPECT_LE(pool.capacity(), std::max<std::size_t>(64, 4 * threads * at_once));
}

TEST(LockFreeMemoryPool, ThreadsThatReuseTheSamePlacesDoNotShareThem) { use_in_threads<32>(4, 2'000, 10); }

TEST(LockFreeMemoryPool, ManyThreadsCanAskForTheSameSizeAtOnce) {
    use_in_threads<64>(std::max(4u, std::thread::hardware_concurrency()), 200, 1);
}

TEST(LockFreeMemoryPool, ThreadsNeverGetTheSamePlace) {
    constexpr std::size_t threads = 8;
    LockFreeMemoryPool<std::uint64_t> pool;
    std::array<std::vector<std::uint64_t*>, threads> kept;

    run_in_threads(threads, [&](std::size_t id) {
        std::mt19937 random(static_cast<unsigned>(id));
        for (std::size_t i = 0; i < 500; ++i) {
            std::uint64_t* const place = pool.allocate();
            *place = id;
            kept[id].push_back(place);
            if (random() % 3 == 0) {
                std::swap(kept[id][random() % kept[id].size()], kept[id].back());
                pool.deallocate(kept[id].back());
                kept[id].pop_back();
            }
        }
    });

    std::set<std::uint64_t*> places;
    std::size_t count = 0;
    for (std::size_t id = 0; id < threads; ++id) {
        for (std::uint64_t* const place : kept[id]) {
            EXPECT_EQ(*place, id);
            places.insert(place);
            ++count;
        }
    }
    EXPECT_EQ(places.size(), count);
}

// Each thread gives back the first of two places while it uses the second one.
// For a thread that was about to take the first, the head of the list is again
// the same and the next place is in use.
TEST(LockFreeMemoryPool, NoticesThatAPlaceWasTakenAndCameBack) {
    constexpr std::size_t rounds = 100'000;
    LockFreeMemoryPool<std::size_t> pool;
    const LoggedProblems problems;
    std::atomic<std::size_t> broken = 0;

    run_in_threads(4, [&](std::size_t id) {
        for (std::size_t round = 0; round < rounds; ++round) {
            const std::size_t number = id * rounds + round;
            std::size_t* const first = pool.allocate();
            std::size_t* const second = pool.construct(number);
            pool.deallocate(first);
            if (*second != number) ++broken;
            pool.deallocate(second);
        }
    });

    EXPECT_EQ(broken, 0u);
    EXPECT_EQ(problems.count(), 0u);
}

// One thread allocates and another one gives back, through a queue.
TEST(LockFreeMemoryPool, TakesBackWhatAnotherThreadAllocated) {
    constexpr std::size_t count = 20'000;
    LockFreeMemoryPool<std::size_t> pool;
    LockFreeQueue<std::size_t*> queue;
    const LoggedProblems problems;

    run_in_threads(2, [&](std::size_t id) {
        for (std::size_t i = 0; i < count; ++i) {
            if (id == 0) {
                queue.enqueue(pool.construct(i));
                continue;
            }
            std::optional<std::size_t*> object = queue.try_dequeue();
            while (!object) {
                std::this_thread::yield();
                object = queue.try_dequeue();
            }
            ASSERT_EQ(**object, i);
            pool.destroy(*object);
        }
    });
    EXPECT_EQ(problems.count(), 0u);
}

}  // namespace
