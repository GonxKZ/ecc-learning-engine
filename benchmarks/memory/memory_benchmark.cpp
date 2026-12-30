// What the memory module costs, next to what a program would use without it.
// Both sides of each comparison do the same work, so what counts is the
// proportion between two lines, and not the time of one of them.
//
//   ecscope_memory_benchmarks --benchmark_enable_random_interleaving=true

#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/lockfree.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>

#include <benchmark/benchmark.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <queue>
#include <random>
#include <vector>

namespace {

using namespace ecscope::memory;

// As large as a cache line.
struct Object {
    std::uint64_t values[8];
};

void several_times(benchmark::Benchmark* benchmark) { benchmark->Repetitions(10)->DisplayAggregatesOnly(); }

void with_threads(benchmark::Benchmark* benchmark) {
    benchmark->ThreadRange(1, 8)->UseRealTime()->Apply(several_times);
}

// Makes the compiler suppose that someone reads these pointers, so that it does
// not leave out what they are for. DoNotOptimize() receives where they are, and
// not each of them: with GCC, a variable that goes through it can end up with
// another value, and then nothing would be given back.
template <typename Pointers>
void look_at(Pointers& pointers) {
    benchmark::DoNotOptimize(pointers.data());
    benchmark::ClobberMemory();
}

// Objects that are created one by one and die all together, as those of a frame.
constexpr std::size_t objects_of_a_frame = 1000;

void frame_with_arena(benchmark::State& state) {
    ArenaAllocator arena(objects_of_a_frame * sizeof(Object), "frame", false);
    for ([[maybe_unused]] auto _ : state) {
        for (std::size_t i = 0; i < objects_of_a_frame; ++i) benchmark::DoNotOptimize(arena_allocate<Object>(arena));
        arena.reset();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(objects_of_a_frame));
}
BENCHMARK(frame_with_arena)->Apply(several_times);

void frame_with_new(benchmark::State& state) {
    std::vector<Object*> objects(objects_of_a_frame);
    for ([[maybe_unused]] auto _ : state) {
        for (Object*& object : objects) object = new Object;
        look_at(objects);
        for (const Object* object : objects) delete object;
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(objects_of_a_frame));
}
BENCHMARK(frame_with_new)->Apply(several_times);

// Reads the same objects of an arena, one after another or in any order.
void visit(benchmark::State& state, bool in_order) {
    const auto count = static_cast<std::size_t>(state.range(0));
    ArenaAllocator arena(count * sizeof(Object), "objects", false);
    std::vector<const Object*> objects(count);
    for (const Object*& object : objects) object = arena_construct<Object>(arena);
    if (!in_order) std::shuffle(objects.begin(), objects.end(), std::mt19937(1));

    for ([[maybe_unused]] auto _ : state) {
        std::uint64_t sum = 0;
        for (const Object* object : objects) sum += object->values[0];
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}
// The objects take 16 KB the first time and 64 MB the second one. The program
// writes how large the caches of the processor are, to know where they fit.
BENCHMARK_CAPTURE(visit, in_order, true)->Arg(256)->Arg(1'000'000)->Apply(several_times);
BENCHMARK_CAPTURE(visit, shuffled, false)->Arg(256)->Arg(1'000'000)->Apply(several_times);

// Each thread takes 64 objects and gives them back.
constexpr std::size_t objects_at_once = 64;

template <typename Pool>
void take_and_give_back(benchmark::State& state) {
    static Pool pool;
    std::array<Object*, objects_at_once> objects{};
    for ([[maybe_unused]] auto _ : state) {
        for (Object*& object : objects) object = pool.allocate();
        look_at(objects);
        for (Object* object : objects) pool.deallocate(object);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(objects_at_once));
}

struct New {
    static Object* allocate() { return new Object; }
    static void deallocate(Object* object) { delete object; }
};
struct Pool {
    PoolAllocator pool = PoolAllocator::create_for_type<Object>(1024, "pool", false);

    Object* allocate() { return pool.allocate<Object>(); }
    void deallocate(Object* object) { pool.deallocate(object); }
};
using LockFreePool = lockfree::LockFreeMemoryPool<Object>;

BENCHMARK(take_and_give_back<New>)->Apply(with_threads);
BENCHMARK(take_and_give_back<Pool>)->Apply(with_threads);
BENCHMARK(take_and_give_back<LockFreePool>)->Apply(with_threads);

// Each thread adds 64 values and takes out as many.
constexpr int values_at_once = 64;

template <typename Queue>
void add_and_take_out(benchmark::State& state) {
    static Queue queue;
    for ([[maybe_unused]] auto _ : state) {
        for (int i = 0; i < values_at_once; ++i) queue.enqueue(i);
        for (int i = 0; i < values_at_once; ++i) benchmark::DoNotOptimize(queue.try_dequeue());
    }
    state.SetItemsProcessed(state.iterations() * values_at_once);
}

class QueueWithLock {
public:
    void enqueue(int value) {
        const std::lock_guard lock(mutex_);
        values_.push(value);
    }
    std::optional<int> try_dequeue() {
        const std::lock_guard lock(mutex_);
        if (values_.empty()) return std::nullopt;
        const int value = values_.front();
        values_.pop();
        return value;
    }

private:
    std::mutex mutex_;
    std::queue<int> values_;
};
using LockFreeQueue = lockfree::LockFreeQueue<int>;

BENCHMARK(add_and_take_out<QueueWithLock>)->Apply(with_threads);
BENCHMARK(add_and_take_out<LockFreeQueue>)->Apply(with_threads);

// Tells the tracker about one allocation and its release, while others are alive.
// Each byte of the array stands for one of them.
void track(benchmark::State& state, bool with_call_stacks) {
    constexpr std::size_t come_and_go = 1024;
    const auto allocate = [](std::byte* address) {
        tracker::track_alloc(address, 1, 1, 1, AllocationCategory::Temporary, AllocatorType::Custom, "benchmark", 0);
    };
    TrackerConfig config;
    config.enable_call_stacks = with_call_stacks;
    config.enable_leak_detection = false;
    config.max_tracked_allocations = 200'000;
    MemoryTracker::initialize(config);
    std::vector<std::byte> bytes(come_and_go + static_cast<std::size_t>(state.range(0)));
    for (std::size_t i = come_and_go; i < bytes.size(); ++i) allocate(&bytes[i]);

    std::size_t i = 0;
    for ([[maybe_unused]] auto _ : state) {
        std::byte* const address = &bytes[i++ % come_and_go];
        allocate(address);
        tracker::track_dealloc(address, AllocatorType::Custom, "benchmark", 0);
    }
    state.SetItemsProcessed(state.iterations());
    MemoryTracker::shutdown();
}
BENCHMARK_CAPTURE(track, plain, false)->Arg(1'600)->Arg(16'000)->Arg(160'000)->Apply(several_times);
BENCHMARK_CAPTURE(track, with_call_stacks, true)->Arg(1'600)->Apply(several_times);

}  // namespace
