#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/memory/allocation.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

namespace ecscope::memory {

struct PoolStats {
    usize block_size = 0;
    usize total_capacity = 0;       // The blocks of all the chunks
    usize total_allocated = 0;      // The blocks in use
    usize peak_allocated = 0;       // The largest total_allocated until now
    usize total_allocations = 0;    // Blocks given until now
    usize total_deallocations = 0;  // Blocks that have come back, also with a reset()
    usize chunk_count = 0;
    usize chunk_expansions = 0;   // Chunks added after the first one
    usize total_memory_used = 0;  // The bytes of all the blocks

    // The part of the blocks that is in use, from 0 to 1.
    f64 efficiency_ratio() const noexcept {
        return total_capacity == 0 ? 0.0 : static_cast<f64>(total_allocated) / static_cast<f64>(total_capacity);
    }
};

// Gives blocks of one size, which come back one by one and are given again. The
// free blocks of each chunk of memory form a list, with each pointer written in
// the free block itself, so giving a block is taking the first of the list and
// receiving it is putting it there. It suits what is created and destroyed all
// the time and always has the same size.
//
// Threads: several threads can use a pool at once, because each function takes
// its lock. The exceptions are the functions that construct, move or destroy it
// and set_thread_safety_enabled(), which need that nobody else is using it.
//
// It writes in the log with the lock taken, so a Logger cannot use that pool,
// get_combined_stats() or generate_system_report(). A message also needs memory:
// if there is none, the function that writes it throws std::bad_alloc.
class PoolAllocator {
public:
    // Each block has room for a pointer at least, and its size is a multiple of
    // the alignment. It throws std::invalid_argument if the alignment is not a
    // power of two, and std::bad_alloc if there is no memory for the first
    // blocks. With tracking, it remembers when, where and what for each block in
    // use was asked for.
    explicit PoolAllocator(usize block_size, usize initial_capacity = 1024, usize alignment = alignof(std::max_align_t),
                           const std::string& name = "Pool", bool enable_tracking = true);
    ~PoolAllocator();

    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;

    // The blocks stay where they are and belong to the new pool. The old one is
    // left without any.
    PoolAllocator(PoolAllocator&& other) noexcept;
    PoolAllocator& operator=(PoolAllocator&& other) noexcept;

    // A pool with blocks for objects of one type.
    template <typename T>
    static PoolAllocator create_for_type(usize initial_capacity = 1024, const std::string& name = "",
                                         bool enable_tracking = true) {
        return PoolAllocator(sizeof(T), initial_capacity, alignof(T),
                             name.empty() ? std::string("Pool<") + typeid(T).name() + ">" : name, enable_tracking);
    }

    // Returns null if all the blocks are in use and the pool cannot grow.
    void* allocate(const char* category = nullptr);
    void* allocate_debug(const char* category, const char* file, int line, const char* function);

    // Like allocate(), without growing and without writing in the log.
    void* try_allocate(const char* category = nullptr);

    // Rejects, with an error in the log, what is not the start of a block in
    // use: the memory of others, or a block that has already come back.
    void deallocate(void* ptr);

    // A block for `count` elements, without building them. Returns null if they
    // do not fit in a block or need a larger alignment.
    template <typename T>
    T* allocate(usize count = 1, const char* category = nullptr) {
        if (!can_hold(detail::array_bytes<T>(count), alignof(T))) return nullptr;
        return static_cast<T*>(allocate(category));
    }

    // Builds an object in a block, or returns null if there is none for it.
    template <typename T, typename... Args>
    T* construct(Args&&... args) {
        T* const place = allocate<T>(1, typeid(T).name());
        if (!place) return nullptr;
        try {
            return std::construct_at(place, std::forward<Args>(args)...);
        } catch (...) {
            deallocate(place);
            throw;
        }
    }

    // Destroys an object and takes its block back. Like deallocate(), it does
    // nothing to what is not in use.
    template <typename T>
    void destroy(T* object) {
        if (!object) return;
        if (is_allocated(object)) std::destroy_at(object);
        deallocate(object);
    }

    // Adds a chunk with room for `capacity` blocks, or for as many as at the
    // beginning if it is zero. Returns false if it was not possible.
    bool expand_pool(usize capacity = 0);
    // Releases the chunks that have no block in use, except the first one, and
    // returns how many.
    usize shrink_pool();

    // Takes back every block, in use or not.
    void reset();
    // The same, and the statistics start again from zero.
    void clear();

    // Whether it is the start of one of its blocks, and whether that block is
    // in use.
    bool owns(const void* ptr) const noexcept;
    bool is_allocated(const void* ptr) const noexcept;

    PoolStats stats() const;
    // Counts from now on. What is in use is counted as just allocated.
    void reset_stats();

    const std::string& name() const noexcept { return state_.name; }
    usize block_size() const noexcept { return state_.stats.block_size; }
    usize alignment() const noexcept { return state_.alignment; }
    usize chunk_count() const { return stats().chunk_count; }
    usize total_capacity() const { return stats().total_capacity; }
    usize allocated_count() const { return stats().total_allocated; }
    usize free_count() const;
    f64 utilization_ratio() const { return stats().efficiency_ratio(); }
    bool is_full() const { return free_count() == 0; }
    bool is_empty() const { return allocated_count() == 0; }

    // Whether a full pool adds a chunk, which it does by default, and how many
    // it can have. Zero is no limit.
    void set_expansion_enabled(bool allow_expansion);
    void set_max_chunks(usize max_chunks);

    // Without it, the functions do not take the lock. It is for a pool that only
    // one thread uses, and then no other thread can ask for the reports of
    // pool_registry either.
    void set_thread_safety_enabled(bool enabled) noexcept { state_.thread_safe = enabled; }
    bool is_thread_safety_enabled() const noexcept { return state_.thread_safe; }

    // To see mistakes in a debugger, a block is filled with one value when it is
    // given and with another when it comes back. By default only where assert()
    // works.
    void set_debug_fill_enabled(bool enabled);
    void set_debug_patterns(byte alloc_pattern, byte free_pattern);

    void set_tracking_enabled(bool enabled);
    bool is_tracking_enabled() const;

    // The next two only know the blocks that were given with tracking.
    std::vector<AllocationInfo> get_active_allocations() const;
    std::optional<AllocationInfo> find_allocation_info(const void* ptr) const;

    struct BlockInfo {
        void* ptr;
        usize block_index;  // In its chunk
        usize chunk_index;
        bool allocated;
        const char* category;  // Null without tracking
        f64 allocation_time;
        f64 age;
    };
    // All the blocks, in the order of their addresses.
    std::vector<BlockInfo> get_memory_layout() const;

    struct FreeListInfo {
        std::vector<void*> free_blocks;  // In the order in which each chunk will give them
        usize total_free;
        usize max_contiguous_free;       // The longest row of free blocks
        f64 fragmentation_score;         // The part of the free blocks that is out of that row
        std::vector<usize> free_chunks;  // The free blocks of each chunk
    };
    FreeListInfo get_free_list_info() const;

    struct ChunkInfo {
        void* base_address;
        usize block_count;
        usize allocated_blocks;
        f64 utilization;  // From 0 to 1
        f64 creation_time;
        f64 age;
        bool can_be_freed;  // Whether shrink_pool() would release it
    };
    std::vector<ChunkInfo> get_chunk_info() const;

    // Whether the lists of free blocks are right. A program that writes in a
    // block after giving it back breaks them.
    bool validate_integrity() const;

    std::string generate_diagnostic_report() const;

private:
    struct FreeBlock {
        FreeBlock* next;
    };

    struct Chunk {
        detail::AlignedMemory memory;
        usize block_count = 0;
        usize used = 0;
        FreeBlock* free = nullptr;
        std::vector<bool> in_use;
        std::vector<AllocationInfo> records;  // Of each block, or none without tracking
        f64 creation_time = 0.0;
        bool initial = false;

        bool can_be_freed() const noexcept { return used == 0 && !initial; }
    };

    // What goes from one pool to another when it is moved.
    struct State {
        std::string name;
        usize alignment = 0;
        PoolStats stats;
        std::map<const byte*, Chunk> chunks;  // By address, to find the chunk of a block
        // The chunks with free blocks. The blocks come from the last one, so
        // that is the only one that can become full.
        std::vector<Chunk*> with_room;
        usize growth = 0;  // The blocks of a new chunk
        usize max_chunks = 0;
        bool can_grow = true;
        bool thread_safe = true;
        bool tracking = false;
        bool debug_fill = false;
        byte alloc_pattern{0xAB};
        byte free_pattern{0xFE};
    };

    std::unique_lock<std::mutex> lock() const;
    bool can_hold(usize size, usize alignment) const;

    // These are called with the lock taken.
    void add_chunk(usize block_count);
    bool grow(usize block_count);
    byte* block_at(const Chunk& chunk, usize index) const noexcept;
    void make_all_free(Chunk& chunk) const;
    void* take_block(const char* category, const char* file, int line, const char* function);
    void take_all_back();
    std::string find_damage() const;

    mutable std::mutex mutex_;
    State state_;
};

// Destroys an object of a pool, which has to live longer than the pointer.
//
// It is for one type. Seen as one of its bases, an object may not begin where
// its block does, and the pool would not find it.
template <typename T>
struct PoolDeleter {
    PoolAllocator* pool = nullptr;

    void operator()(T* object) const { pool->destroy(object); }
};

template <typename T>
using PoolPtr = std::unique_ptr<T, PoolDeleter<T>>;

// Builds an object in a pool. The pointer is null if there is no block for it.
template <typename T, typename... Args>
PoolPtr<T> make_pooled(PoolAllocator& pool, Args&&... args) {
    return PoolPtr<T>(pool.construct<T>(std::forward<Args>(args)...), PoolDeleter<T>{&pool});
}

// A pool for objects that die together. It destroys them, from the last to the
// first, when it ends.
//
// Threads: for one at a time.
template <typename T>
class ScopedPool {
public:
    explicit ScopedPool(usize initial_capacity = 256)
        : pool_(PoolAllocator::create_for_type<T>(initial_capacity)) {}
    ~ScopedPool() {
        for (auto object = objects_.rbegin(); object != objects_.rend(); ++object) pool_.destroy(*object);
    }

    ScopedPool(const ScopedPool&) = delete;
    ScopedPool& operator=(const ScopedPool&) = delete;

    template <typename... Args>
    T* construct(Args&&... args) {
        // It goes in the list when it is finished, and so after the ones that
        // its constructor may have built here. If there is no memory for the
        // list, the pointer destroys it.
        PoolPtr<T> object = make_pooled<T>(pool_, std::forward<Args>(args)...);
        if (object) objects_.push_back(object.get());
        return object.release();
    }

    const PoolAllocator& pool() const noexcept { return pool_; }

private:
    PoolAllocator pool_;
    std::vector<T*> objects_;
};

// Allocations that remember the line that asked for them.
#define POOL_ALLOC(pool) POOL_ALLOC_CATEGORY(pool, nullptr)

#define POOL_ALLOC_CATEGORY(pool, category) (pool).allocate_debug((category), __FILE__, __LINE__, __func__)

// The pools that exist, to show them. These functions can be called from any
// thread, as long as the pools keep their thread safety and none is being moved.
namespace pool_registry {

// The pointers are good while nobody destroys those pools.
std::vector<PoolAllocator*> get_all_pools();

// The sum of all of them. The peaks are added too, although they may not have
// happened at the same time, and there is no block size.
PoolStats get_combined_stats();

std::string generate_system_report();

}  // namespace pool_registry

}  // namespace ecscope::memory
