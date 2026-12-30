# Memory in ECScope

A program can ask for all its memory with `new`, and most of the time that is the right choice. But `new` has to serve any size, for any time and from any thread, without knowing what the memory is for. This guide explains what changes when the program does know it, and the parts of ECScope for each case.

All its code is in [a test file](../../tests/memory/memory_guide_test.cpp) and in [an example](../../examples/intermediate/memory-tracking.cpp), which are compiled and run with every change.

## What works today

| Part | State |
|---|---|
| An arena and a pool of blocks: `ArenaAllocator` and `PoolAllocator` | They work |
| Standard containers on an arena or on a pool | They work, with the containers of `std::pmr` |
| A queue and a pool that several threads use without a lock: `LockFreeQueue` and `LockFreeMemoryPool` | They work |
| `MemoryTracker`, which says what is alive and what was forgotten | It works, for the memory that the program tells it about |
| Memory for each NUMA node, garbage collection, a simulation of the cache | The engine has nothing for them, and [this decision](../decisions/0003-memory-tools.md) says why |

## Which one to use

| What the program knows | What to use |
|---|---|
| Everything dies at the same time: the data of a frame, of a level or of a function | An arena |
| The objects have the same size, and come and go in any order: bullets, contacts, particles | A pool |
| The data are in a standard container | One of the two above, through `std::pmr` |
| None of that | `new`, `std::vector`, `std::unique_ptr` |

Start with the last row. An arena is worth it when a measurement says that allocating takes time, or when it makes the program simpler because everything goes away at once. A pool keeps the objects of one type together, can have a limit and notices when one comes back twice, but [do not expect it to be faster](#how-to-measure-it) than `new`.

## An arena

An arena is a block of memory and a position in it. To give memory it moves the position forward. It cannot take back one allocation, only everything at once, by going back to the beginning.

The data of a frame live like that: they are created in any order, and none of them is needed when the frame ends.

<!-- snippet: tests/memory/memory_guide_test.cpp#arena -->
```cpp
// One command for each object, in memory that lasts as long as the frame.
std::span<DrawCommand> make_commands(ArenaAllocator& frame, std::span<const Position> positions) {
    DrawCommand* const commands = arena_allocate<DrawCommand>(frame, positions.size());
    if (commands == nullptr) return {};  // There is no room
    for (std::size_t i = 0; i < positions.size(); ++i) {
        std::construct_at(&commands[i], DrawCommand{.texture = 1, .x = positions[i].x, .y = positions[i].y});
    }
    return {commands, positions.size()};
}
```

<!-- snippet: tests/memory/memory_guide_test.cpp#frames -->
```cpp
ArenaAllocator frame(16 * KB, "frame");
for (int i = 0; i < 3; ++i) {
    draw(make_commands(frame, positions));
    frame.reset();  // Everything that this frame has allocated, at once
}
```

It follows from the idea that:

- **After `reset()`, the previous pointers are not good.** The next frame gets the same addresses, so an old pointer reads the data of another frame. In debug builds, `reset()` fills the memory with another value and the error shows sooner.
- **Nobody calls destructors.** `arena_construct()` builds an object, and only compiles with the types that do not need theirs.
- **It does not grow.** Without room it returns null and writes it in the log. To choose its size, look at `stats().peak_usage` after using the program for a while.
- **It is for one thread at a time.** Each thread can have its own.

If some of the data have to live longer than the rest, use one arena for each lifetime: the frame, the level, the whole program. In a single arena, what has to survive stops the rest from going away.

When a function needs memory only while it runs, it can use what is left of an arena that has other data:

<!-- snippet: tests/memory/memory_guide_test.cpp#scope -->
```cpp
float median(ArenaAllocator& arena, std::span<const float> values) {
    ScopedArena scratch(arena);  // When it ends, the arena goes back to this point
    float* const copy = scratch.allocate<float>(values.size());
    if (copy == nullptr) throw std::bad_alloc();
    const std::span<float> sorted(copy, values.size());
    std::uninitialized_copy(values.begin(), values.end(), copy);
    std::ranges::sort(sorted);
    return sorted[sorted.size() / 2];
}
```

## A pool

A pool has blocks of one size and a list of the ones that are free. The list takes no more memory, because each free block has inside the address of the next one. To give a block, the pool takes the first of the list, and when it comes back it puts it there again. So the blocks can come back in any order.

<!-- snippet: tests/memory/memory_guide_test.cpp#pool -->
```cpp
PoolAllocator pool = PoolAllocator::create_for_type<Bullet>(256, "bullets");
Bullet* const bullet = pool.construct<Bullet>(10.0f, 20.0f, 300.0f);
pool.destroy(bullet);

// Or with a pointer that gives the block back on its own.
const PoolPtr<Bullet> other = make_pooled<Bullet>(pool, 10.0f, 20.0f, 300.0f);
```

- **A block comes back once.** If it came back twice it would be twice in the list, and two objects would be in the same place. The pool knows which ones are in use, so it rejects the second time, and also any address that is not one of its blocks. It writes both in the log.
- **It grows.** Without free blocks it asks for another chunk of them, and the ones that it had stay where they were. After `set_expansion_enabled(false)` it returns null instead. `shrink_pool()` releases the chunks that nobody uses.
- **Several threads can use it.** Its functions take a lock. If only one thread uses the pool, `set_thread_safety_enabled(false)` saves it.

## Standard containers

The containers of `std::pmr` are the same as the ones of `std`, but they ask an object for their memory. `ArenaMemoryResource` and `PoolMemoryResource` are objects of that kind for an arena and for a pool:

<!-- snippet: tests/memory/memory_guide_test.cpp#containers -->
```cpp
ArenaAllocator level(64 * KB, "level");
ArenaMemoryResource resource(level);
std::pmr::vector<std::pmr::string> names(&resource);
names.reserve(100);
names.emplace_back("the door at the end of the corridor");
```

Here the vector and the text are in the arena. The three variables are destroyed from the last to the first, so the container goes before the arena. For the same reason, `reset()` has to wait until there is no container left.

The call to `reserve()` is there because a vector that grows asks for a larger block and leaves the previous one, and an arena does not use it again.

A pool is for the containers that ask for one node at a time, such as `std::pmr::list` and `std::pmr::map`. A `std::pmr::unordered_map` also has a table, which does not fit in a block, and it can come from somewhere else:

<!-- snippet: tests/memory/memory_guide_test.cpp#nodes -->
```cpp
PoolAllocator pool(64, 1024, alignof(std::max_align_t), "nodes");
PoolMemoryResource resource(pool, std::pmr::new_delete_resource());
std::pmr::unordered_map<int, float> health(&resource);
health[1] = 100.0f;
```

Without that second place, what does not fit in a block throws `std::bad_alloc`. An arena without room and a pool that cannot grow do the same.

## Several threads

| Part | From several threads at once |
|---|---|
| `ArenaAllocator` | No |
| `PoolAllocator`, `MemoryTracker` | Yes. Their functions take a lock |
| `ArenaMemoryResource`, `PoolMemoryResource` | As the arena and the pool that they use |
| `LockFreeQueue`, `LockFreeMemoryPool` | Yes, without a lock, except the one that asking for more memory may take |

Nobody can be using any of them while it is destroyed.

When a thread has a lock and the system stops it, the others that want the lock wait for it to go on. In a structure without locks, a thread that is stopped in the middle of an operation does not stop the others. The two that ECScope has are in `<ecscope/memory/lockfree.hpp>`:

<!-- snippet: tests/memory/memory_guide_test.cpp#queue -->
```cpp
LockFreeQueue<std::string> loaded;
std::thread loader([&loaded] {
    for (int i = 0; i < 3; ++i) loaded.enqueue("level " + std::to_string(i));
});

std::vector<std::string> shown;
while (shown.size() < 3) {
    if (std::optional<std::string> name = loaded.try_dequeue()) {
        shown.push_back(std::move(*name));
    } else {
        std::this_thread::yield();  // There is nothing yet. A game would draw a frame
    }
}
loader.join();
```

That does not make them faster. In [our measurements](#how-to-measure-it), the queue moves fewer values than one with a lock.

Without a lock there are two new problems.

### Something changed and came back

These structures change with one instruction that says "if the first node is still this one, put that one in its place". But it can be the same node after others have changed the list and put it back:

<!-- snippet: tests/memory/memory_guide_test.cpp#aba -->
```cpp
struct Node {
    Node* next;
};
Node c{nullptr}, b{&c}, a{&b};
std::atomic<Node*> head = &a;  // a -> b -> c

// A thread is going to take out the first one. It looks at who comes next...
Node* first = head.load();
Node* const next = first->next;

// ...and stops here. Another one takes out a and b, and gives a back.
a.next = &c;
head = &a;  // a -> c, and b is in use

// The first thread goes on. The head is still a, so for it nothing changed.
const bool changed = head.compare_exchange_strong(first, next);
```

Now the list starts at `b`, which another thread is using. This is known as the ABA problem. One way to notice it is to change a number together with the pointer:

<!-- snippet: tests/memory/memory_guide_test.cpp#generation -->
```cpp
GenerationalPointer<Node> safe_head(&a, 0);
auto [seen, generation] = safe_head.load();
safe_head.store(&a, 2);  // Two changes later, a is again the first one
const bool changed_too = safe_head.compare_exchange_strong(seen, generation, next, 1);
```

`GenerationalPointer` keeps both in 64 bits, because an address only uses 48. With 16 bits for the number, it misses the change if there are exactly 65,536 while a thread is stopped. `LockFreeMemoryPool` needs no address, only the number of a place, and has 32 bits for its counter.

### When to delete a node

A thread reads the address of a node, and before it reads the node the system stops it. If another one takes the node out and deletes it, the first one reads memory that is no longer there.

`LockFreeQueue` solves it with *hazard pointers*. Before reading a node, a thread writes its address in a place that everyone can see, and checks that the node has not left in the meantime. The one that takes a node out does not delete it: it keeps it, and from time to time it looks at what the others have written and deletes the nodes that nobody mentions.

## What is alive

`MemoryTracker` keeps a list of the allocations that are alive. The allocators do not call it, so the program first turns it on and then tells it what it wants to see:

<!-- snippet: examples/intermediate/memory-tracking.cpp#start -->
```cpp
TrackerConfig config;
config.enable_access_tracking = true;
MemoryTracker::initialize(config);
```

A small class around the pool is enough for all its objects:

<!-- snippet: examples/intermediate/memory-tracking.cpp#tracked-pool -->
```cpp
// The allocators do not call the tracker: the program tells it what it wants to
// see. This pool tells it everything.
template <typename T>
class TrackedPool {
public:
    TrackedPool(const std::string& name, AllocationCategory category)
        : pool_(PoolAllocator::create_for_type<T>(256, name))
        , category_(category) {}

    T* create() {
        T* const object = pool_.construct<T>();
        tracker::track_alloc(object, sizeof(T), pool_.block_size(), pool_.alignment(), category_, AllocatorType::Pool,
                             pool_.name().c_str(), 0);
        return object;
    }

    void destroy(T* object) {
        // First the tracker: once the pool has the block, another thread can get
        // it and say so.
        tracker::track_dealloc(object, AllocatorType::Pool, pool_.name().c_str(), 0);
        pool_.destroy(object);
    }

private:
    PoolAllocator pool_;
    AllocationCategory category_;
};
```

Then the tracker can say how much there is of each kind:

<!-- snippet: examples/intermediate/memory-tracking.cpp#what-is-alive -->
```cpp
void describe_what_is_alive() {
    const MemoryTracker& tracker = MemoryTracker::instance();
    const CategoryStats total = tracker.get_global_stats().total;
    print("{} allocations are alive and take {} bytes, {} of them of padding:", total.current_allocations,
          total.current_allocated, total.alignment_waste);
    for (const CategoryStats& stats : tracker.get_all_category_stats()) {
        print("  {:<18} {:>4} {:>9} bytes, at most {} at once", category_name(stats.category),
              stats.current_allocations, stats.current_allocated, stats.peak_allocated);
    }
}
```

And, at a moment when nothing should be alive, what was forgotten:

<!-- snippet: examples/intermediate/memory-tracking.cpp#leaks -->
```cpp
// When nothing should be alive, everything that is alive has been forgotten.
void find_leaks() {
    const std::vector<LeakInfo> leaks = MemoryTracker::instance().detect_leaks(0.0);
    print("\nThe level is over and {} allocations are still alive:", leaks.size());
    for (const LeakInfo& leak : leaks) {
        print("  {} bytes of {}, from {:.1f} seconds ago", leak.allocation.size, leak.allocation.allocator_name,
              leak.age);
    }
}
```

If the program also tells it what it uses, `get_hot_allocations()` returns what is used most:

<!-- snippet: examples/intermediate/memory-tracking.cpp#frame -->
```cpp
// One call for each array that is used, and not for each element.
void move(std::span<Transform> transforms, std::span<const Velocity> velocities, float seconds) {
    tracker::track_access(transforms.data(), transforms.size_bytes(), true);
    tracker::track_access(velocities.data(), velocities.size_bytes());
    for (std::size_t i = 0; i < velocities.size(); ++i) {
        transforms[i].x += velocities[i].x * seconds;
        transforms[i].y += velocities[i].y * seconds;
        transforms[i].z += velocities[i].z * seconds;
    }
}
```

All this can be written in files, to look at it with other tools:

<!-- snippet: examples/intermediate/memory-tracking.cpp#files -->
```cpp
const MemoryTracker& tracker = MemoryTracker::instance();
if (!tracker.export_to_json((folder / "memory.json").string()) ||
    !tracker.export_timeline_csv((folder / "memory_timeline.csv").string()) ||
    !tracker.export_heat_map_data((folder / "memory_heat_map.csv").string())) {
    throw std::runtime_error("the files could not be written in " + folder.string());
}
```

The example is a small game that forgets some of its bullets, and the tracker finds them:

```sh
cmake --preset release -DECSCOPE_BUILD_EXAMPLES=ON
cmake --build --preset release --target ecscope_example_memory-tracking
./build/release/bin/ecscope_example_memory-tracking
```

It also says how many times longer it takes to create a bullet when the tracker is on. That time does not grow with the number of allocations that are alive. With `enable_call_stacks` it takes much longer, because for each allocation it finds out which functions were running.

## What is next to what

The processor does not read from memory the four bytes of a number, but a whole line, which usually has 64 bytes, and it keeps it in its cache. Until other lines take its place, using that number again, or the ones next to it, does not have to wait for the memory. When a program reads one line after another, the processor also brings the next ones before they are asked for. So, apart from what it takes to allocate an object, it matters where it is:

- Objects that come from an arena one after another are together in memory, and a loop that goes through them in that order takes advantage of it.
- If a loop only uses the position of each object, a name in the same structure fills most of each line with something that is not used. That is one reason for the arrays of an ECS, which [another guide](ECS_CONCEPTS_GUIDE.md) explains.
- If two threads write in the same line, each one has to wait for the line to come from the other, even if they do not share any variable. It is known as false sharing. The two ends of `LockFreeQueue` are in different lines for that reason.

## How to measure it

```sh
cmake --preset release -DECSCOPE_BUILD_BENCHMARKS=ON
cmake --build --preset release --target ecscope_memory_benchmarks
./build/release/bin/ecscope_memory_benchmarks --benchmark_enable_random_interleaving=true
```

| Measurement | What it compares |
|---|---|
| `frame_with_arena`, `frame_with_new` | A thousand objects that die together |
| `visit/in_order`, `visit/shuffled` | Reading 16 KB of objects of an arena, and also 64 MB, in two orders |
| `take_and_give_back` | The pool with a lock, the one without it and `new`, with 1 to 8 threads |
| `add_and_take_out` | The queue without locks and a `std::queue` with one, with 1 to 8 threads |
| `track` | The tracker with more and more allocations alive |

Look at `items_per_second`. The times depend on the machine, so this guide has none. In two of GitHub's, with 4 processors each, this is what came out:

- The arena gives objects more than twice as fast as `new`.
- The pool gives fewer blocks than `new`, above all when several threads share it. They all wait for the same lock, while the `malloc()` of glibc keeps some blocks for each thread.
- The pool without locks gives more blocks than the other one when several threads use it at once, but also fewer than `new`.
- The queue without locks moves fewer values than a `std::queue` with a lock, with 1 to 8 threads. Each value needs a node of its own, and each operation has to write its hazard pointers.
- Reading 16 KB in another order takes the same, because they fit in the first cache of the processor. With 64 MB it takes about twice as long.
- The tracker takes the same with 160,000 allocations alive as with 1,600.

## Exercises

**Two arenas that take turns.** Sometimes a frame needs what the previous one wrote. With two arenas, each frame writes in one of them and can read the other, and only the oldest data go away. Make `make_commands()` work like that.

**A resource that tells the tracker.** Write a `std::pmr::memory_resource` that gets its memory from another one and tells `MemoryTracker` about each request. With it, the memory of any container of `std::pmr` can be followed without changing the code that uses it.

**The size of an arena.** In the example, make the arena of the frame smaller until it has no room, and read what the log says. Then find the smallest size that works with `peak_usage`.
