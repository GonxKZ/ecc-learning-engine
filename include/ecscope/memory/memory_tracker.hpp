#pragma once

#include <ecscope/core/types.hpp>

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ecscope::memory {

// What the memory is for.
enum class AllocationCategory : u32 {
    Unknown = 0,
    ECS_Core,
    ECS_Components,
    ECS_Systems,
    Renderer_Meshes,
    Renderer_Textures,
    Renderer_Shaders,
    Audio_Buffers,
    Audio_Streaming,
    Physics_Bodies,
    Physics_Collision,
    UI_Widgets,
    UI_Rendering,
    IO_FileSystem,
    IO_Network,
    Scripting_VM,
    Scripting_Objects,
    Debug_Tools,
    Temporary,
    Custom_01,
    Custom_02,
    Custom_03,
    Custom_04,
    COUNT  // Always the last one
};

// Who gave the memory.
enum class AllocatorType : u8 { Unknown = 0, System_Malloc, Arena, Pool, PMR_Arena, PMR_Pool, PMR_Monotonic, Custom };

const char* category_name(AllocationCategory category) noexcept;
// Unknown if there is no category with that name.
AllocationCategory category_from_string(const char* name) noexcept;
const char* allocator_type_name(AllocatorType type) noexcept;

struct TrackerConfig {
    bool enable_tracking = true;
    bool enable_call_stacks = false;         // Who asks for each allocation. By far the slowest part
    bool enable_access_tracking = false;     // Without it, track_access() does nothing
    bool enable_heat_mapping = true;         // Only with enable_access_tracking
    bool enable_leak_detection = true;       // Without it, detect_leaks() finds none and shutdown() says nothing
    bool enable_predictive_analysis = true;  // Without it, predict_future_usage() is the current usage

    // More than these are not followed, only counted in untracked_allocations.
    usize max_tracked_allocations = 100'000;
    // How many of the released ones are remembered.
    usize max_freed_allocations = 1'000;
    // The part of the allocations that is followed, from 0 to 1. The statistics
    // only count that part.
    f64 sampling_rate = 1.0;
    usize call_stack_depth = 8;  // Up to 16

    // What is out of these limits, or in these categories, is ignored.
    usize min_tracked_size = 0;
    usize max_tracked_size = std::numeric_limits<usize>::max();
    std::unordered_set<AllocationCategory> ignored_categories;
};

struct TrackerAllocationInfo {
    void* address = nullptr;
    usize size = 0;         // What was asked for
    usize actual_size = 0;  // What it takes, with the padding
    usize alignment = 0;

    AllocationCategory category = AllocationCategory::Unknown;
    AllocatorType allocator_type = AllocatorType::Unknown;
    u32 allocator_id = 0;
    // Copies that last until the program ends.
    const char* allocator_name = nullptr;
    const char* tag = nullptr;

    f64 allocation_time = 0.0;    // In seconds, from core::get_time_seconds()
    f64 deallocation_time = 0.0;  // Zero while it is alive
    std::thread::id thread_id;
    u64 call_stack = 0;  // For get_call_stack(), or zero without call stacks

    u64 access_count = 0;
    u64 write_count = 0;       // The accesses that wrote
    usize accessed_bytes = 0;  // Read or written, all the times together
    f64 last_access_time = 0.0;

    bool is_active = false;
    bool is_intentional_leak = false;
};

// The sizes are in bytes, and count the padding unless they say "requested".
struct CategoryStats {
    AllocationCategory category = AllocationCategory::Unknown;

    usize current_allocated = 0;  // What is alive
    usize peak_allocated = 0;
    usize total_allocated = 0;  // All of it, also what has been released
    usize total_requested = 0;
    usize min_requested = 0;
    usize max_requested = 0;

    u64 current_allocations = 0;
    u64 peak_allocations = 0;
    u64 total_allocations = 0;

    usize alignment_waste = 0;  // The padding of what is alive

    f64 average_requested() const noexcept {
        return total_allocations == 0 ? 0.0 : static_cast<f64>(total_requested) / static_cast<f64>(total_allocations);
    }
    // The part of current_allocated that is padding, from 0 to 1.
    f64 waste_ratio() const noexcept {
        return current_allocated == 0 ? 0.0 : static_cast<f64>(alignment_waste) / static_cast<f64>(current_allocated);
    }
};

struct GlobalStats {
    CategoryStats total;
    std::array<CategoryStats, static_cast<usize>(AllocationCategory::COUNT)> by_category;
    // The ones that did not fit in max_tracked_allocations, or whose size does
    // not fit in a usize together with the rest.
    u64 untracked_allocations = 0;
};

// How many of the allocations that are alive have each size.
struct SizeDistribution {
    // Each bucket holds twice the sizes of the previous one: 0, 1, 2 to 3, 4 to
    // 7... The last one has no end.
    static constexpr usize BUCKET_COUNT = 32;

    struct Bucket {
        usize min_size = 0;
        usize max_size = 0;
        u64 allocation_count = 0;
        usize total_bytes = 0;
        f64 percentage = 0.0;  // Of the number of allocations
    };

    std::array<Bucket, BUCKET_COUNT> buckets;
    u64 total_allocations = 0;
};

// What happened in a tenth of a second.
struct TimeSlot {
    f64 start_time = 0.0;
    f64 end_time = 0.0;
    u64 allocations = 0;
    u64 deallocations = 0;
    usize bytes_allocated = 0;
    usize bytes_deallocated = 0;
    usize peak_usage = 0;
};

struct HeatRegion {
    void* address = nullptr;
    usize size = 0;
    u64 access_count = 0;
    f64 last_access_time = 0.0;
    // Each access adds 0.1, up to 1, and each second without accesses takes away
    // 5 %.
    f64 temperature = 0.0;
    AllocationCategory category = AllocationCategory::Unknown;
};

struct LeakInfo {
    TrackerAllocationInfo allocation;
    f64 age = 0.0;
};

// A place of the program that asks for memory.
struct AllocationHotspot {
    u64 call_stack = 0;
    u64 total_allocations = 0;
    usize total_bytes = 0;
};

// Knows what is allocated, by whom and what for, if the allocators tell it. None
// of the allocators of this library does it on its own: the program calls
// track_alloc() with what it wants to see.
//
// There is one for the whole program, and it works from the first use. Sizes and
// addresses are only numbers for it, so it never reads the memory.
//
// Threads: all its functions can be called from several threads at once. A
// program can also call them from its own operator new, from initialize() on:
// what the tracker allocates for itself is not tracked.
class MemoryTracker {
public:
    static MemoryTracker& instance();

    // Changes what is tracked. What was known stays, also after a second call. If
    // there is no memory for it, it throws std::bad_alloc and changes nothing.
    static void initialize(const TrackerConfig& config = TrackerConfig());

    // Writes in the log what is still alive, forgets everything and stops
    // tracking. From then on, using the tracker does nothing until the next
    // initialize().
    static void shutdown();

    // If the address was already in use, the previous allocation is considered
    // released, also when the new one is not going to be followed.
    void track_allocation(void* address, usize size, usize actual_size, usize alignment, AllocationCategory category,
                          AllocatorType allocator_type, const char* allocator_name, u32 allocator_id,
                          const char* tag = nullptr) noexcept;

    // Does nothing with an address that is not known. The address is enough to
    // find the allocation, so the rest is not read.
    void track_deallocation(void* address, AllocatorType allocator_type, const char* allocator_name,
                            u32 allocator_id) noexcept;

    // The address can be in the middle of an allocation. If one is inside another,
    // only the last one that starts before the address is looked at.
    void track_memory_access(const void* address, usize size, bool is_write) noexcept;

    // While it is disabled, the releases of what was known are still followed.
    void enable_tracking();
    void disable_tracking();
    bool is_tracking_enabled() const noexcept;
    TrackerConfig get_config() const;

    GlobalStats get_global_stats() const;
    CategoryStats get_category_stats(AllocationCategory category) const;
    // The categories that have been used.
    std::vector<CategoryStats> get_all_category_stats() const;
    // Counts from now on. What is alive is counted as just allocated. If there is
    // no memory for it, it throws std::bad_alloc and changes nothing.
    void reset_all_stats();

    // What is alive, from the oldest one.
    std::vector<TrackerAllocationInfo> get_active_allocations() const;
    std::vector<TrackerAllocationInfo> get_allocations_by_category(AllocationCategory category) const;
    // By the size that was asked for, with both limits included.
    std::vector<TrackerAllocationInfo> get_allocations_by_size_range(usize min_size, usize max_size) const;
    // From the one with most accesses.
    std::vector<TrackerAllocationInfo> get_hot_allocations(u64 min_accesses = 100) const;
    // The last ones that were released, from the oldest one.
    std::vector<TrackerAllocationInfo> get_freed_allocations() const;

    SizeDistribution get_size_distribution() const;
    // The last thousand slots in which something happened, in order.
    std::vector<TimeSlot> get_allocation_timeline() const;
    // What has been used, from the hottest one.
    std::vector<HeatRegion> get_memory_heat_map(f64 min_temperature = 0.0) const;

    // What has been alive for that long, from the oldest one. Only the program
    // knows if it should be: what is going to live until the end can be marked.
    std::vector<LeakInfo> detect_leaks(f64 min_age = 10.0) const;
    void mark_as_intentional_leak(void* address);

    // From the place that has asked for most bytes. Only with call stacks.
    std::vector<AllocationHotspot> get_allocation_hotspots() const;
    // The functions of a call stack, from the innermost one, as "name+0x12". A
    // function whose name the program does not export (-rdynamic) appears as
    // "file+0x1234", which addr2line understands. Call stacks are only taken on
    // Linux and macOS.
    std::vector<std::string> get_call_stack(u64 call_stack) const;

    // The bytes that will be alive if they go on changing as they have done in
    // the timeline.
    usize predict_future_usage(f64 seconds_ahead) const;

    // Each one writes a file, and returns whether it could.
    bool export_to_json(const std::string& filename) const;
    bool export_timeline_csv(const std::string& filename) const;
    bool export_heat_map_data(const std::string& filename) const;

    MemoryTracker(const MemoryTracker&) = delete;
    MemoryTracker& operator=(const MemoryTracker&) = delete;

private:
    struct State;

    MemoryTracker();
    ~MemoryTracker();

    std::unique_ptr<State> state_;
};

namespace tracker {

inline void track_alloc(void* address, usize size, usize actual_size, usize alignment, AllocationCategory category,
                        AllocatorType allocator_type, const char* allocator_name, u32 allocator_id,
                        const char* tag = nullptr) noexcept {
    MemoryTracker::instance().track_allocation(address, size, actual_size, alignment, category, allocator_type,
                                               allocator_name, allocator_id, tag);
}

inline void track_dealloc(void* address, AllocatorType allocator_type, const char* allocator_name,
                          u32 allocator_id) noexcept {
    MemoryTracker::instance().track_deallocation(address, allocator_type, allocator_name, allocator_id);
}

inline void track_access(const void* address, usize size, bool is_write = false) noexcept {
    MemoryTracker::instance().track_memory_access(address, size, is_write);
}

inline bool is_enabled() noexcept { return MemoryTracker::instance().is_tracking_enabled(); }

}  // namespace tracker

// Tracks an allocation until the end of a scope.
class ScopedAllocationTracker {
public:
    ScopedAllocationTracker(void* address, usize size, usize actual_size, usize alignment, AllocationCategory category,
                            AllocatorType allocator_type, const char* allocator_name, u32 allocator_id,
                            const char* tag = nullptr) noexcept
        : address_(address) {
        tracker::track_alloc(address, size, actual_size, alignment, category, allocator_type, allocator_name,
                             allocator_id, tag);
    }
    ~ScopedAllocationTracker() { finish(); }

    ScopedAllocationTracker(const ScopedAllocationTracker&) = delete;
    ScopedAllocationTracker& operator=(const ScopedAllocationTracker&) = delete;
    ScopedAllocationTracker(ScopedAllocationTracker&& other) noexcept
        : address_(std::exchange(other.address_, nullptr)) {}
    ScopedAllocationTracker& operator=(ScopedAllocationTracker&& other) noexcept {
        if (this != &other) {
            finish();
            address_ = std::exchange(other.address_, nullptr);
        }
        return *this;
    }

    void* address() const noexcept { return address_; }
    // The allocation goes on after the scope.
    void release() noexcept { address_ = nullptr; }

private:
    void finish() noexcept {
        if (address_) tracker::track_dealloc(address_, AllocatorType::Unknown, nullptr, 0);
    }

    void* address_;
};

}  // namespace ecscope::memory
