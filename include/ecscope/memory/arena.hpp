#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/memory/allocation.hpp>

#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace ecscope::memory {

struct ArenaStats {
    usize total_size = 0;
    usize used_size = 0;           // What is alive, with its padding
    usize peak_usage = 0;          // The largest used_size until now
    usize wasted_bytes = 0;        // The padding in used_size
    usize allocation_count = 0;    // All of them, also the released ones
    usize active_allocations = 0;  // The ones that are alive
};

// Gives consecutive pieces of one block of memory. Allocating costs one
// addition, and nothing is released on its own: reset() releases everything,
// and a checkpoint what came after it. It suits what is born and dies together,
// such as the data of one frame.
//
// Threads: an arena is for one thread at a time, and none of its functions
// takes a lock. Several threads can use an arena each.
class ArenaAllocator {
public:
    // Takes all its memory now, and throws std::bad_alloc if there is not so
    // much. With tracking, it remembers what is alive, for the functions that
    // describe it.
    explicit ArenaAllocator(usize size, const std::string& name = "Arena", bool enable_tracking = true);
    ~ArenaAllocator();

    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    // What was allocated stays where it is and belongs to the new arena. The
    // old one is left without memory.
    ArenaAllocator(ArenaAllocator&& other) noexcept;
    ArenaAllocator& operator=(ArenaAllocator&& other) noexcept;

    // Returns null, and uses nothing, if there is no room, if the size is zero
    // or if the alignment is not a power of two. Remembering the allocation, with
    // tracking, and writing in the log need memory too. If there is none, it
    // throws std::bad_alloc and uses nothing either.
    void* allocate(usize size, usize alignment = alignof(std::max_align_t), const char* category = nullptr);
    void* allocate_debug(usize size, usize alignment, const char* category, const char* file, int line,
                         const char* function);

    // Like allocate(), for whoever expects that there may be no room: it writes
    // nothing in the log.
    void* try_allocate(usize size, usize alignment = alignof(std::max_align_t));
    bool can_allocate(usize size, usize alignment = alignof(std::max_align_t)) const noexcept;

    // Releases everything. The memory is given again from the beginning.
    void reset();
    // The same, and allocation_count starts again from zero.
    void clear();

    // A moment to go back to, given by create_checkpoint().
    struct Checkpoint {
        usize offset;
        usize active_allocations;
        usize wasted_bytes;
        usize resets;
    };

    Checkpoint create_checkpoint() const noexcept;
    // Releases what was allocated after the checkpoint. It does nothing if
    // everything has been released since then. Of several checkpoints, the last
    // one goes first, as with scopes.
    void restore_checkpoint(const Checkpoint& checkpoint);

    bool owns(const void* ptr) const noexcept;

    const ArenaStats& stats() const noexcept { return state_.stats; }
    const std::string& name() const noexcept { return state_.name; }
    usize total_size() const noexcept { return state_.stats.total_size; }
    usize used_size() const noexcept { return state_.stats.used_size; }
    usize available_size() const noexcept { return total_size() - used_size(); }
    // From 0 to 1.
    f64 usage_ratio() const noexcept;

    // The rest of the descriptions need tracking, and only know what was
    // allocated while it was on.
    void set_tracking_enabled(bool enabled) noexcept { state_.tracking = enabled; }
    bool is_tracking_enabled() const noexcept { return state_.tracking; }

    // Zero for a pointer that is not the start of something alive.
    usize get_allocation_size(const void* ptr) const noexcept;
    std::vector<AllocationInfo> get_active_allocations() const { return state_.records; }

    struct MemoryRegion {
        usize offset;
        usize size;
        bool allocated;
        const char* category;
        f64 age;  // Seconds since it was allocated
    };
    // All the memory in order: what is alive, the gaps and what is free.
    std::vector<MemoryRegion> get_memory_layout() const;

    // To see mistakes in a debugger, the memory is filled with one value when
    // it is allocated and with another when it is released. By default only
    // where assert() works, because it writes on all the memory.
    void set_debug_fill_enabled(bool enabled) noexcept { state_.debug_fill = enabled; }
    void set_debug_patterns(byte alloc_pattern, byte free_pattern) noexcept;

private:
    // What goes from one arena to another when it is moved.
    struct State {
        detail::AlignedMemory memory;
        ArenaStats stats;
        usize resets = 0;
        std::vector<AllocationInfo> records;  // In the order of their addresses
        std::string name;
        bool tracking = false;
        bool debug_fill = false;
        byte alloc_pattern{0xCD};
        byte free_pattern{0xDD};
    };

    void release_from(usize offset);

    State state_;
};

// Releases at the end of a scope what was allocated in it.
class ScopedArena {
public:
    explicit ScopedArena(ArenaAllocator& arena)
        : arena_(arena)
        , checkpoint_(arena.create_checkpoint()) {}
    ~ScopedArena() { arena_.restore_checkpoint(checkpoint_); }

    ScopedArena(const ScopedArena&) = delete;
    ScopedArena& operator=(const ScopedArena&) = delete;

    void* allocate(usize size, usize alignment = alignof(std::max_align_t), const char* category = nullptr) {
        return arena_.allocate(size, alignment, category);
    }

    template <typename T>
    T* allocate(usize count = 1, const char* category = nullptr) {
        return static_cast<T*>(allocate(detail::array_bytes<T>(count), alignof(T), category));
    }

private:
    ArenaAllocator& arena_;
    ArenaAllocator::Checkpoint checkpoint_;
};

// Memory for `count` elements, without building them.
template <typename T>
T* arena_allocate(ArenaAllocator& arena, usize count = 1, const char* category = nullptr) {
    return static_cast<T*>(arena.allocate(detail::array_bytes<T>(count), alignof(T), category));
}

// Builds an object, or returns null if there is no room. An arena never calls
// destructors, so it only admits the types that do not need theirs.
template <typename T, typename... Args>
    requires std::is_trivially_destructible_v<T>
T* arena_construct(ArenaAllocator& arena, Args&&... args) {
    T* place = arena_allocate<T>(arena, 1, typeid(T).name());
    return place ? std::construct_at(place, std::forward<Args>(args)...) : nullptr;
}

// Allocations that remember the line that asked for them.
#define ARENA_ALLOC(arena, size) ARENA_ALLOC_CATEGORY(arena, size, nullptr)

#define ARENA_ALLOC_CATEGORY(arena, size, category) \
    (arena).allocate_debug((size), alignof(std::max_align_t), (category), __FILE__, __LINE__, __func__)

#define ARENA_ALLOC_T(arena, type, count)                                                                         \
    static_cast<type*>((arena).allocate_debug(::ecscope::memory::detail::array_bytes<type>(count), alignof(type), \
                                              #type, __FILE__, __LINE__, __func__))

// The arenas that exist, to show them.
namespace arena_registry {

// From any thread. The pointers are good while nobody destroys those arenas.
std::vector<ArenaAllocator*> get_all_arenas();

// The sum of all of them. It reads their counts, so no other thread can be
// using an arena.
ArenaStats get_combined_stats();

}  // namespace arena_registry

}  // namespace ecscope::memory
