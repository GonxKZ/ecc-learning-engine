# 3. A few allocators that the program chooses, and no central manager

Accepted on 30 December 2026.

## Context

There were two ways of managing memory in the repository. One was a group of small pieces: an arena, a pool of blocks of one size, a queue and a pool without locks, adapters for `std::pmr` and a tracker that says what is alive. The other one was a central manager that received every request and chose an allocator for it, with memory for each NUMA node, garbage collection, a cache for each thread and a simulation of the cache of the processor.

The small pieces were the ones that the rest of the engine used, and they were broken. Shrinking a pool wrote over blocks that were in use, and a block that came back twice had two owners. An enormous size passed the checks of the arena. Two threads that used the tracker at once broke its tables. The queue deleted objects that were not its own, and the adapters closed an arena that somebody had lent them.

The manager did not compile. [Another change](https://github.com/GonxKZ/ecc-learning-engine/pull/6) removes it and tells what it did when it was made to run: among other things, when memory was short it emptied arenas that were in use. Those errors could be repaired too. The question was whether the engine needs it.

## Decision

**The program chooses the allocator.** It is the one that knows how long the data live and who uses them. An arena is for what dies at once, a pool for objects of one size that come and go, and `new` for the rest.

**Each piece says which threads can use it.** The arena is for one thread at a time, and a lock would not change that: a `reset()` takes away the memory of everyone who is using it. The pool takes a lock unless it is told that only one thread uses it. The tracker, the queue and the lock-free pool are for any number of threads.

**An allocator without room returns null and writes it in the log.** The adapters for `std::pmr` throw `std::bad_alloc`, because that is what the containers understand.

**Nobody owns what is borrowed.** The adapters use an arena or a pool that lives somewhere else and leave it as it is when they end. The queue owns its values, and if they are pointers it does not touch what they point to.

**Without locks there are only a queue and a pool.** Each one shows one of the two problems of working without a lock: when a node can be deleted, which the queue solves with hazard pointers, and how to notice that something changed and came back to what it was, which the pool solves with a counter next to the head of its list.

**The tracker knows what the program tells it.** The allocators do not call it. So nobody pays for it without asking, and it can also follow memory that comes from other places.

**It shows what it has counted, and nothing else.** The previous one gave misses of the cache and bandwidth that came from fixed numbers.

## What was discarded

- **Repairing the central manager.** To choose well it needs to know how long the data will live and who will use them. If the program has to say that with each request, it has already chosen.
- **Memory for each NUMA node.** Most desktop computers have one node. There it changes nothing, and no test of this project could tell if it works.
- **Garbage collection.** C++ does not say where the pointers are, so the program would have to register them all. When it is known what dies at once, an arena does the same without looking for anything.
- **A cache for each thread.** `malloc()` in glibc already has one.
- **Estimating what the cache does** from addresses and sizes. The processor counts its misses, and tools such as `perf stat` read them.
- **Epochs instead of hazard pointers**, to know when a node can be deleted. They cost less for each read, but a thread that stops in the middle of an operation keeps all the memory of the others from being released. With hazard pointers it keeps two nodes of the others and the ones that it had taken out, at most four for each thread that uses the queue.
- **An arena that several threads share**, moving its position with an atomic addition. It works for allocating, but not for going back to a checkpoint while others allocate. Each thread can have its own arena.
- **Calling the tracker from the allocators.** A vector on a pool would be counted twice if the vector was tracked too, and the tracker could not be left out of a program that does not use it.

## Consequences

- Nothing stops a program from using the data of an arena after `reset()`. In debug builds the memory is filled with another value at that moment, so the error shows sooner.
- The tracker does not know the memory that nobody has told it about. To look for leaks in the whole program there is AddressSanitizer, with the preset `asan`.
- Neither the pool nor the queue without locks saves time. In [the measurements](../guides/MEMORY_MANAGEMENT.md#how-to-measure-it), `new` gives more blocks than the pool, and a `std::queue` with a lock moves more values than the queue. What the pool gives is the objects together and the mistakes noticed, and what the queue gives is that a thread that the system stops in the middle of an operation does not stop the others.
- The lock-free pool keeps its memory until it is destroyed.
- `GenerationalPointer` needs addresses of 48 bits, which is what x86-64 and ARM64 give unless the program asks for more.
- An allocator of another kind has to be written when something needs it, with the measurement that shows it.
