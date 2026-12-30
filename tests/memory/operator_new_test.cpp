// What the module does in a program that has its own operator new: it can call
// the tracker from there, and it can run out of memory. The tests go in a program
// of their own because the change affects all of it.

#include <ecscope/core/log.hpp>
#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/lockfree.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace ecscope::memory;

std::atomic<bool> tells_the_tracker = false;

// While one of these exists, this thread can only allocate that many times.
class Limit {
public:
    explicit Limit(int allocations) { left_ = allocations; }
    ~Limit() { left_ = no_limit; }
    Limit(const Limit&) = delete;
    Limit& operator=(const Limit&) = delete;

    static bool takes_one() {
        if (left_ == 0) return false;
        if (left_ != no_limit) --left_;
        return true;
    }

private:
    static constexpr int no_limit = -1;
    static thread_local int left_;
};
thread_local int Limit::left_ = Limit::no_limit;

void* allocate(std::size_t size, std::size_t alignment) {
    // aligned_alloc() wants a multiple of the alignment.
    const std::size_t pieces = (std::max(size, std::size_t{1}) + alignment - 1) / alignment;
    void* const memory = Limit::takes_one() ? std::aligned_alloc(alignment, pieces * alignment) : nullptr;
    if (memory == nullptr) throw std::bad_alloc();
    if (tells_the_tracker) {
        tracker::track_alloc(memory, size, size, alignment, AllocationCategory::Unknown, AllocatorType::System_Malloc,
                             "new", 0);
    }
    return memory;
}

void deallocate(void* memory) noexcept {
    if (tells_the_tracker) tracker::track_dealloc(memory, AllocatorType::System_Malloc, "new", 0);
    std::free(memory);
}

}  // namespace

void* operator new(std::size_t size) { return allocate(size, alignof(std::max_align_t)); }
void* operator new(std::size_t size, std::align_val_t alignment) {
    return allocate(size, static_cast<std::size_t>(alignment));
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
void operator delete(void* memory) noexcept { deallocate(memory); }
void operator delete(void* memory, std::size_t) noexcept { deallocate(memory); }
void operator delete(void* memory, std::align_val_t) noexcept { deallocate(memory); }
void operator delete(void* memory, std::size_t, std::align_val_t) noexcept { deallocate(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { deallocate(memory); }

namespace {

std::uint64_t alive() { return MemoryTracker::instance().get_global_stats().total.current_allocations; }

// The tracker also needs memory. If it told itself about it, it would wait for
// its own lock.
TEST(OperatorNew, CanTellTheTrackerAboutEverything) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    config.enable_call_stacks = true;
    MemoryTracker::initialize(config);
    tells_the_tracker = true;
    const std::uint64_t before = alive();

    {
        std::vector<std::thread> threads;
        for (int id = 0; id < 4; ++id) {
            threads.emplace_back([] {
                std::map<int, std::string> texts;
                for (int i = 0; i < 500; ++i) texts[i % 50] = std::string(100, 'x');
            });
        }
        const MemoryTracker& tracker = MemoryTracker::instance();
        for (int i = 0; i < 20; ++i) {
            for (const AllocationHotspot& place : tracker.get_allocation_hotspots()) {
                static_cast<void>(tracker.get_call_stack(place.call_stack));
            }
            EXPECT_GE(tracker.get_active_allocations().size(), 1u);
        }
        for (std::thread& thread : threads) thread.join();
        EXPECT_GT(alive(), before);
    }
    EXPECT_EQ(alive(), before);

    tells_the_tracker = false;
    MemoryTracker::shutdown();
    MemoryTracker::initialize();
}

// Calls the function with no memory, with memory for one allocation, for two...
// until it has enough, and looks each time at what is left.
template <typename Function, typename Check>
void with_too_little_memory(Function function, Check check) {
    int failures = 0;
    for (bool is_enough = false; !is_enough;) {
        SCOPED_TRACE("with memory for " + std::to_string(failures) + " allocations");
        try {
            const Limit limit(failures);
            function();
            is_enough = true;
        } catch (const std::bad_alloc&) {
            ASSERT_LT(++failures, 1000);
        }
        check();
    }
    EXPECT_GT(failures, 0) << "it does not need memory";
}

// So that the messages of the constructors also need memory.
class DebugLogger final : public ecscope::core::Logger {
public:
    void log(ecscope::core::LogLevel, std::string_view, std::string_view, int, std::string_view) override {}
    void set_level(ecscope::core::LogLevel) override {}
    ecscope::core::LogLevel level() const override { return ecscope::core::LogLevel::Debug; }
    void flush() override {}
};

TEST(WithoutMemory, WhatCannotBeBuiltIsNotInTheListOfTheOnesThatExist) {
    ecscope::core::set_logger(std::make_unique<DebugLogger>());
    const std::string name(100, 'x');

    const std::size_t arenas = arena_registry::get_all_arenas().size();
    with_too_little_memory([&name] { const ArenaAllocator arena(1024, name); },
                           [arenas] { EXPECT_EQ(arena_registry::get_all_arenas().size(), arenas); });
    const std::size_t pools = pool_registry::get_all_pools().size();
    with_too_little_memory([&name] { const PoolAllocator pool(32, 4, 16, name); },
                           [pools] { EXPECT_EQ(pool_registry::get_all_pools().size(), pools); });

    ecscope::core::set_logger(nullptr);
}

TEST(WithoutMemory, AnArenaUsesNothingIfItCannotRememberTheAllocation) {
    ArenaAllocator arena(1024, "test");
    {
        const Limit nothing(0);
        EXPECT_THROW(arena.allocate(16), std::bad_alloc);
    }
    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(arena.stats().allocation_count, 0u);
}

// They return null when they have nothing to give, but first they say it in the
// log.
TEST(WithoutMemory, TheOnesThatCannotWriteTheirMessageThrow) {
    ArenaAllocator arena(16, "test");
    PoolAllocator pool(32, 1, 16, "test");
    void* const block = pool.allocate();
    {
        const Limit nothing(0);
        EXPECT_THROW(arena.allocate(100), std::bad_alloc);
        EXPECT_THROW(pool.allocate(), std::bad_alloc);
    }
    EXPECT_EQ(arena.used_size(), 0u);
    EXPECT_EQ(pool.allocated_count(), 1u);
    pool.deallocate(block);
    EXPECT_EQ(pool.allocate(), block);
}

TEST(WithoutMemory, ThePoolTakesItsBlocksBack) {
    PoolAllocator pool(32, 1, 16, "test");
    std::vector<void*> blocks(20);
    for (void*& block : blocks) block = pool.allocate();

    std::size_t released = 0;
    {
        const Limit nothing(0);
        for (void* const block : blocks) pool.deallocate(block);
        released = pool.shrink_pool();
    }

    EXPECT_TRUE(pool.is_empty());
    EXPECT_EQ(released, 19u);
}

TEST(WithoutMemory, TheTrackerDoesNotLoseCountOfWhatIsAlive) {
#if !__has_include(<execinfo.h>)
    GTEST_SKIP() << "without backtrace()";
#endif
    MemoryTracker& tracker = MemoryTracker::instance();
    TrackerConfig config;
    config.enable_call_stacks = true;
    MemoryTracker::initialize(config);
    std::byte memory[40];
    for (std::byte& byte : memory) {
        tracker::track_alloc(&byte, 1, 1, 1, AllocationCategory::Temporary, AllocatorType::Custom, "test", 0);
    }

    with_too_little_memory([&tracker] { tracker.reset_all_stats(); }, [] { EXPECT_EQ(alive(), 40u); });

    for (std::byte& byte : memory) tracker::track_dealloc(&byte, AllocatorType::Custom, "test", 0);
    EXPECT_EQ(alive(), 0u);
    MemoryTracker::initialize();
}

// With only a part of the change, it would say that it follows the accesses, and
// lose those of the allocations that it did not reach.
TEST(WithoutMemory, TheTrackerChangesAllItsSettingsOrNone) {
    MemoryTracker& tracker = MemoryTracker::instance();
    MemoryTracker::initialize();
    std::byte memory[40];
    for (std::byte& byte : memory) {
        tracker::track_alloc(&byte, 1, 1, 1, AllocationCategory::Temporary, AllocatorType::Custom, "test", 0);
    }
    TrackerConfig config;
    config.enable_access_tracking = true;

    with_too_little_memory([&config] { MemoryTracker::initialize(config); },
                           [&tracker, &memory] {
                               for (const std::byte& byte : memory) tracker::track_access(&byte, 1);
                               const bool has_changed = tracker.get_config().enable_access_tracking;
                               EXPECT_EQ(tracker.get_hot_allocations(1).size(), has_changed ? 40u : 0u);
                           });

    for (std::byte& byte : memory) tracker::track_dealloc(&byte, AllocatorType::Custom, "test", 0);
    MemoryTracker::initialize();
}

TEST(WithoutMemory, TheQueueThrowsAndStaysAsItWas) {
    lockfree::LockFreeQueue<std::string> queue;
    const std::string text(100, 'x');

    // The first thread that uses it needs hazard pointers.
    with_too_little_memory([&queue] { static_cast<void>(queue.try_dequeue()); }, [] {});
    with_too_little_memory([&queue, &text] { queue.enqueue(text); }, [] {});

    EXPECT_EQ(queue.try_dequeue(), text);
    EXPECT_EQ(queue.try_dequeue(), std::nullopt);
}

}  // namespace
