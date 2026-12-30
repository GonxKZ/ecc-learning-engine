#include <ecscope/memory/memory_tracker.hpp>

#include <ecscope/core/log.hpp>
#include <ecscope/core/time.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <new>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if __has_include(<execinfo.h>) && __has_include(<dlfcn.h>)
#define ECSCOPE_HAS_CALL_STACKS
#include <cstdlib>
#include <cxxabi.h>
#include <dlfcn.h>
#include <execinfo.h>
#endif

namespace ecscope::memory {

namespace {

constexpr usize category_count = static_cast<usize>(AllocationCategory::COUNT);
constexpr usize largest_size = std::numeric_limits<usize>::max();

constexpr f64 slot_duration = 0.1;
constexpr usize max_slots = 1000;

constexpr f64 heat_of_an_access = 0.1;
constexpr f64 heat_after_a_second = 0.95;

constexpr usize max_frames = 16;

// How many of the allocations that are still alive are described in the log.
constexpr usize max_logged_leaks = 10;

constexpr usize add_up_to_the_largest(usize a, usize b) noexcept { return b > largest_size - a ? largest_size : a + b; }

// While one of these exists, this thread tracks nothing. A program can track
// everything by calling the tracker from its operator new, and the tracker
// allocates memory too: it would call itself and wait for its own lock.
class NotTracking {
public:
    NotTracking() noexcept
        : was_active_(std::exchange(active_, true)) {}
    ~NotTracking() { active_ = was_active_; }
    NotTracking(const NotTracking&) = delete;
    NotTracking& operator=(const NotTracking&) = delete;

    static bool is_active() noexcept { return active_; }

private:
    static thread_local bool active_;
    bool was_active_;
};
thread_local bool NotTracking::active_ = false;

struct CallStack {
    std::array<void*, max_frames> frames{};
    usize depth = 0;
};

#ifdef ECSCOPE_HAS_CALL_STACKS
// Who called the function that will return to `caller`. The frames of the
// tracker, which are the ones before it, are left out.
CallStack take_call_stack(void* caller, usize depth) noexcept {
    std::array<void*, max_frames + 8> all{};
    const auto count = static_cast<usize>(std::max(0, backtrace(all.data(), static_cast<int>(all.size()))));
    const std::span<void*> frames(all.data(), count);
    const auto first = std::ranges::find(frames, caller);

    CallStack stack;
    stack.depth = std::min(depth, static_cast<usize>(frames.end() - first));
    std::copy_n(first, stack.depth, stack.frames.begin());
    return stack;
}

struct Free {
    void operator()(char* text) const noexcept { std::free(text); }
};

std::string describe_frame(void* address) {
    Dl_info info{};
    if (dladdr(address, &info) == 0) return std::format("{}", address);
    const auto distance = [address](const void* from) {
        return reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(from);
    };
    if (!info.dli_sname) return std::format("{}+{:#x}", info.dli_fname, distance(info.dli_fbase));

    int status = 0;
    const std::unique_ptr<char, Free> readable(abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status));
    return std::format("{}+{:#x}", status == 0 ? readable.get() : info.dli_sname, distance(info.dli_saddr));
}
#endif

// Never zero, which means that there is no call stack.
u64 identify(const CallStack& stack) noexcept {
    u64 hash = 14695981039346656037u;  // FNV-1a
    for (usize i = 0; i < stack.depth; ++i) {
        hash ^= reinterpret_cast<std::uintptr_t>(stack.frames[i]);
        hash *= 1099511628211u;
    }
    return hash == 0 ? 1 : hash;
}

struct Record {
    TrackerAllocationInfo info;
    f64 heat = 0.0;  // At last_access_time

    f64 heat_at(f64 now) const noexcept { return heat * std::pow(heat_after_a_second, now - info.last_access_time); }
};

struct Place {
    CallStack stack;
    u64 allocations = 0;
    usize bytes = 0;
};

struct SizeCount {
    u64 allocations = 0;
    usize bytes = 0;
};

usize bucket_of(usize size) noexcept {
    return std::min(static_cast<usize>(std::bit_width(size)), SizeDistribution::BUCKET_COUNT - 1);
}

void count_in(CategoryStats& stats, const TrackerAllocationInfo& info) noexcept {
    stats.current_allocated += info.actual_size;
    stats.peak_allocated = std::max(stats.peak_allocated, stats.current_allocated);
    stats.total_allocated = add_up_to_the_largest(stats.total_allocated, info.actual_size);
    stats.total_requested = add_up_to_the_largest(stats.total_requested, info.size);
    stats.min_requested = stats.total_allocations == 0 ? info.size : std::min(stats.min_requested, info.size);
    stats.max_requested = std::max(stats.max_requested, info.size);
    ++stats.current_allocations;
    stats.peak_allocations = std::max(stats.peak_allocations, stats.current_allocations);
    ++stats.total_allocations;
    stats.alignment_waste += info.actual_size - info.size;
}

void count_out(CategoryStats& stats, const TrackerAllocationInfo& info) noexcept {
    stats.current_allocated -= info.actual_size;
    --stats.current_allocations;
    stats.alignment_waste -= info.actual_size - info.size;
}

GlobalStats empty_stats() noexcept {
    GlobalStats stats;
    for (usize i = 0; i < category_count; ++i) stats.by_category[i].category = static_cast<AllocationCategory>(i);
    return stats;
}

bool is_older(const TrackerAllocationInfo& a, const TrackerAllocationInfo& b) noexcept {
    if (a.allocation_time != b.allocation_time) return a.allocation_time < b.allocation_time;
    return std::less<const void*>{}(a.address, b.address);
}

bool write_file(const std::string& filename, const std::string& content) {
    std::ofstream file(filename, std::ios::binary);
    file << content;
    file.close();
    if (!file) LOG_ERROR("Memory tracker: could not write {}", filename);
    return static_cast<bool>(file);
}

}  // namespace

const char* category_name(AllocationCategory category) noexcept {
    static constexpr std::array<const char*, category_count> names = {
        "Unknown",           "ECS_Core",          "ECS_Components", "ECS_Systems",     "Renderer_Meshes",
        "Renderer_Textures", "Renderer_Shaders",  "Audio_Buffers",  "Audio_Streaming", "Physics_Bodies",
        "Physics_Collision", "UI_Widgets",        "UI_Rendering",   "IO_FileSystem",   "IO_Network",
        "Scripting_VM",      "Scripting_Objects", "Debug_Tools",    "Temporary",       "Custom_01",
        "Custom_02",         "Custom_03",         "Custom_04"};
    static_assert(names.back() != nullptr);
    const auto index = static_cast<usize>(category);
    return index < names.size() ? names[index] : "Invalid";
}

AllocationCategory category_from_string(const char* name) noexcept {
    if (!name) return AllocationCategory::Unknown;
    for (usize i = 0; i < category_count; ++i) {
        const auto category = static_cast<AllocationCategory>(i);
        if (std::string_view(category_name(category)) == name) return category;
    }
    return AllocationCategory::Unknown;
}

const char* allocator_type_name(AllocatorType type) noexcept {
    static constexpr std::array<const char*, 8> names = {"Unknown",   "System_Malloc", "Arena",         "Pool",
                                                         "PMR_Arena", "PMR_Pool",      "PMR_Monotonic", "Custom"};
    const auto index = static_cast<usize>(type);
    return index < names.size() ? names[index] : "Invalid";
}

struct MemoryTracker::State {
    // What is read before taking the lock, to leave soon if there is nothing to
    // do.
    std::atomic<bool> is_open{true};
    std::atomic<bool> follows_accesses{false};
    std::atomic<usize> stack_depth{0};
    std::atomic<bool> knows_something{false};

    std::mutex mutex;  // For everything below

    TrackerConfig config;
    bool is_shut_down = false;
    f64 sampling_credit = 0.0;

    std::unordered_map<const void*, Record> alive;
    // The same ones in order, to find the one that contains an address. Only
    // when the accesses are followed.
    std::map<const byte*, Record*, std::less<>> by_address;
    std::deque<TrackerAllocationInfo> freed;

    GlobalStats stats = empty_stats();
    std::array<SizeCount, SizeDistribution::BUCKET_COUNT> sizes{};
    std::deque<TimeSlot> timeline;
    std::unordered_map<u64, Place> places;

    struct TextHash {
        using is_transparent = void;
        usize operator()(std::string_view text) const noexcept { return std::hash<std::string_view>{}(text); }
    };
    std::unordered_set<std::string, TextHash, std::equal_to<>> texts;

    // These are called with the lock taken.

    void configure(TrackerConfig next) {
        // First what needs memory, because without it nothing changes.
        decltype(by_address) in_order;
        if (next.enable_access_tracking) {
            for (auto& [address, record] : alive) in_order.emplace(static_cast<const byte*>(address), &record);
        }

        config = std::move(next);
        by_address = std::move(in_order);
        while (freed.size() > config.max_freed_allocations) freed.pop_front();
        is_shut_down = false;
        update_flags();
    }

    void update_flags() noexcept {
        is_open = config.enable_tracking && !is_shut_down;
        follows_accesses = is_open && config.enable_access_tracking;
        stack_depth = is_open && config.enable_call_stacks ? std::min(config.call_stack_depth, max_frames) : 0;
    }

    const char* keep(const char* text) {
        if (!text) return nullptr;
        const auto known = texts.find(std::string_view(text));
        return (known != texts.end() ? known : texts.emplace(text).first)->c_str();
    }

    bool wants(usize size, AllocationCategory category) noexcept {
        if (size < config.min_tracked_size || size > config.max_tracked_size) return false;
        if (config.ignored_categories.contains(category)) return false;
        // Each allocation adds a part of one, and each whole one is followed. A
        // rate that is not a number adds nothing.
        sampling_credit += config.sampling_rate > 0.0 ? std::min(config.sampling_rate, 1.0) : 0.0;
        if (sampling_credit < 1.0) return false;
        sampling_credit -= 1.0;
        return true;
    }

    void add(TrackerAllocationInfo info, const CallStack& stack) {
        if (alive.size() >= config.max_tracked_allocations ||
            info.actual_size > largest_size - stats.total.current_allocated) {
            ++stats.untracked_allocations;
            return;
        }

        // First what needs memory, because without it nothing is counted.
        TimeSlot& slot = slot_at(info.allocation_time);
        Place* place = nullptr;
        if (stack.depth != 0) {
            info.call_stack = identify(stack);
            place = &places.try_emplace(info.call_stack, Place{stack}).first->second;
        }
        const auto record = alive.emplace(info.address, Record{info}).first;
        if (config.enable_access_tracking) {
            try {
                by_address.emplace(static_cast<const byte*>(info.address), &record->second);
            } catch (...) {
                alive.erase(record);
                throw;
            }
        }
        knows_something = true;

        count(info);
        if (place) {
            ++place->allocations;
            place->bytes = add_up_to_the_largest(place->bytes, info.actual_size);
        }
        ++slot.allocations;
        slot.bytes_allocated = add_up_to_the_largest(slot.bytes_allocated, info.actual_size);
        slot.peak_usage = std::max(slot.peak_usage, stats.total.current_allocated);
    }

    void remove(std::unordered_map<const void*, Record>::iterator record, f64 now) {
        TrackerAllocationInfo info = record->second.info;
        by_address.erase(static_cast<const byte*>(info.address));
        alive.erase(record);
        knows_something = !alive.empty();

        count_out(stats.total, info);
        count_out(stats.by_category[static_cast<usize>(info.category)], info);
        SizeCount& same_size = sizes[bucket_of(info.size)];
        --same_size.allocations;
        same_size.bytes -= info.size;

        TimeSlot& slot = slot_at(now);
        ++slot.deallocations;
        slot.bytes_deallocated = add_up_to_the_largest(slot.bytes_deallocated, info.actual_size);
        slot.peak_usage = std::max(slot.peak_usage, stats.total.current_allocated + info.actual_size);

        info.is_active = false;
        info.deallocation_time = now;
        if (config.max_freed_allocations == 0) return;
        if (freed.size() == config.max_freed_allocations) freed.pop_front();
        freed.push_back(info);
    }

    void count(const TrackerAllocationInfo& info) noexcept {
        count_in(stats.total, info);
        count_in(stats.by_category[static_cast<usize>(info.category)], info);
        SizeCount& same_size = sizes[bucket_of(info.size)];
        ++same_size.allocations;
        same_size.bytes += info.size;
    }

    TimeSlot& slot_at(f64 now) {
        const f64 start = std::floor(now / slot_duration) * slot_duration;
        if (timeline.empty() || timeline.back().start_time < start) {
            timeline.push_back({.start_time = start, .end_time = start + slot_duration});
            if (timeline.size() > max_slots) timeline.pop_front();
        }
        return timeline.back();
    }

    void forget_statistics() {
        stats = empty_stats();
        sizes = {};
        timeline.clear();
        places.clear();
        freed.clear();
    }

    SizeDistribution distribution() const {
        SizeDistribution result;
        result.total_allocations = stats.total.current_allocations;
        for (usize i = 0; i < SizeDistribution::BUCKET_COUNT; ++i) {
            SizeDistribution::Bucket& bucket = result.buckets[i];
            bucket.min_size = i == 0 ? 0 : usize{1} << (i - 1);
            bucket.max_size = i == SizeDistribution::BUCKET_COUNT - 1 ? largest_size : (usize{1} << i) - 1;
            bucket.allocation_count = sizes[i].allocations;
            bucket.total_bytes = sizes[i].bytes;
            if (result.total_allocations != 0) {
                bucket.percentage =
                    100.0 * static_cast<f64>(bucket.allocation_count) / static_cast<f64>(result.total_allocations);
            }
        }
        return result;
    }

    template <typename Condition>
    std::vector<TrackerAllocationInfo> find_alive(Condition condition) const {
        std::vector<TrackerAllocationInfo> found;
        for (const auto& [address, record] : alive) {
            if (condition(record.info)) found.push_back(record.info);
        }
        std::ranges::sort(found, is_older);
        return found;
    }
};

MemoryTracker::MemoryTracker()
    : state_(std::make_unique<State>()) {}

MemoryTracker::~MemoryTracker() = default;

MemoryTracker& MemoryTracker::instance() {
    // Never destroyed: global objects release memory while the program is
    // exiting.
    static MemoryTracker* const tracker = new MemoryTracker;
    return *tracker;
}

void MemoryTracker::initialize(const TrackerConfig& config) {
    State& state = *instance().state_;
    const NotTracking guard;
    const std::lock_guard lock(state.mutex);
    state.configure(config);
}

void MemoryTracker::shutdown() {
    State& state = *instance().state_;
    const NotTracking guard;
    std::vector<TrackerAllocationInfo> leaks;
    {
        const std::lock_guard lock(state.mutex);
        if (state.config.enable_leak_detection) {
            leaks = state.find_alive([](const TrackerAllocationInfo& info) { return !info.is_intentional_leak; });
        }
        state.is_shut_down = true;
        state.update_flags();
        state.by_address.clear();
        state.alive.clear();
        state.knows_something = false;
        state.forget_statistics();
    }

    // Without the lock, because a logger may use the tracker.
    if (leaks.empty()) return;
    LOG_WARN("Memory tracker: {} allocations are still alive", leaks.size());
    for (const TrackerAllocationInfo& leak : std::span(leaks).first(std::min(leaks.size(), max_logged_leaks))) {
        LOG_WARN("  {} bytes at {} from {} ({})", leak.size, static_cast<const void*>(leak.address),
                 leak.allocator_name ? leak.allocator_name : allocator_type_name(leak.allocator_type),
                 leak.tag ? leak.tag : category_name(leak.category));
    }
}

void MemoryTracker::track_allocation(void* address, usize size, usize actual_size, usize alignment,
                                     AllocationCategory category, AllocatorType allocator_type,
                                     const char* allocator_name, u32 allocator_id, const char* tag) noexcept {
    State& state = *state_;
    // While it is disabled, an address that it knows has still been released.
    if (!address || !(state.is_open || state.knows_something) || NotTracking::is_active()) return;

    const NotTracking guard;
    CallStack stack;
#ifdef ECSCOPE_HAS_CALL_STACKS
    if (const usize depth = state.stack_depth) stack = take_call_stack(__builtin_return_address(0), depth);
#endif

    const std::lock_guard lock(state.mutex);
    if (static_cast<usize>(category) >= category_count) category = AllocationCategory::Unknown;
    try {
        const f64 now = core::get_time_seconds();
        // Also when the new allocation is not going to be followed.
        if (const auto previous = state.alive.find(address); previous != state.alive.end()) state.remove(previous, now);
        if (!state.is_open || !state.wants(size, category)) return;

        TrackerAllocationInfo info;
        info.address = address;
        info.size = size;
        info.actual_size = std::max(size, actual_size);
        info.alignment = alignment;
        info.category = category;
        info.allocator_type = allocator_type;
        info.allocator_id = allocator_id;
        info.allocator_name = state.keep(allocator_name);
        info.tag = state.keep(tag);
        info.allocation_time = now;
        info.thread_id = std::this_thread::get_id();
        info.is_active = true;
        state.add(info, stack);
    } catch (const std::bad_alloc&) {
        ++state.stats.untracked_allocations;
    }
}

void MemoryTracker::track_deallocation(void* address, AllocatorType, const char*, u32) noexcept {
    State& state = *state_;
    if (!address || !state.knows_something || NotTracking::is_active()) return;

    const NotTracking guard;
    const std::lock_guard lock(state.mutex);
    const auto record = state.alive.find(address);
    if (record == state.alive.end()) return;
    try {
        state.remove(record, core::get_time_seconds());
    } catch (const std::bad_alloc&) {
        // It is already out of what is alive. Only its place in the timeline or
        // in the list of the last ones is lost.
        return;
    }
}

void MemoryTracker::track_memory_access(const void* address, usize size, bool is_write) noexcept {
    State& state = *state_;
    if (!state.follows_accesses || NotTracking::is_active()) return;

    const NotTracking guard;
    const std::lock_guard lock(state.mutex);
    // The first one that starts after the address, and so the one before it.
    const auto next = state.by_address.upper_bound(static_cast<const byte*>(address));
    if (next == state.by_address.begin()) return;
    Record& record = *std::prev(next)->second;
    TrackerAllocationInfo& info = record.info;
    const usize offset = reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(info.address);
    if (offset >= info.actual_size) return;

    const f64 now = core::get_time_seconds();
    if (state.config.enable_heat_mapping) record.heat = std::min(1.0, record.heat_at(now) + heat_of_an_access);
    info.last_access_time = now;
    info.accessed_bytes = add_up_to_the_largest(info.accessed_bytes, size);
    ++info.access_count;
    if (is_write) ++info.write_count;
}

void MemoryTracker::enable_tracking() {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    state_->config.enable_tracking = true;
    state_->update_flags();
}

void MemoryTracker::disable_tracking() {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    state_->config.enable_tracking = false;
    state_->update_flags();
}

bool MemoryTracker::is_tracking_enabled() const noexcept { return state_->is_open; }

TrackerConfig MemoryTracker::get_config() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->config;
}

GlobalStats MemoryTracker::get_global_stats() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->stats;
}

CategoryStats MemoryTracker::get_category_stats(AllocationCategory category) const {
    const auto index = static_cast<usize>(category);
    return index < category_count ? get_global_stats().by_category[index] : CategoryStats();
}

std::vector<CategoryStats> MemoryTracker::get_all_category_stats() const {
    const GlobalStats stats = get_global_stats();
    std::vector<CategoryStats> used;
    std::ranges::copy_if(stats.by_category, std::back_inserter(used),
                         [](const CategoryStats& category) { return category.total_allocations != 0; });
    return used;
}

void MemoryTracker::reset_all_stats() {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    State& state = *state_;
    // The call stacks of what is alive are still needed to describe it. They go
    // first because they need memory, and without it nothing changes.
    std::unordered_map<u64, Place> places;
    for (const auto& [address, record] : state.alive) {
        if (const auto place = state.places.find(record.info.call_stack); place != state.places.end()) {
            Place& kept = places.try_emplace(place->first, Place{place->second.stack}).first->second;
            ++kept.allocations;
            kept.bytes += record.info.actual_size;
        }
    }
    state.forget_statistics();
    state.places = std::move(places);
    for (const auto& [address, record] : state.alive) state.count(record.info);
}

std::vector<TrackerAllocationInfo> MemoryTracker::get_active_allocations() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->find_alive([](const TrackerAllocationInfo&) { return true; });
}

std::vector<TrackerAllocationInfo> MemoryTracker::get_allocations_by_category(AllocationCategory category) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->find_alive([category](const TrackerAllocationInfo& info) { return info.category == category; });
}

std::vector<TrackerAllocationInfo> MemoryTracker::get_allocations_by_size_range(usize min_size, usize max_size) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->find_alive([min_size, max_size](const TrackerAllocationInfo& info) {
        return info.size >= min_size && info.size <= max_size;
    });
}

std::vector<TrackerAllocationInfo> MemoryTracker::get_hot_allocations(u64 min_accesses) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    auto hot = state_->find_alive(
        [min_accesses](const TrackerAllocationInfo& info) { return info.access_count >= min_accesses; });
    std::ranges::stable_sort(hot, std::greater<>{}, &TrackerAllocationInfo::access_count);
    return hot;
}

std::vector<TrackerAllocationInfo> MemoryTracker::get_freed_allocations() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return {state_->freed.begin(), state_->freed.end()};
}

SizeDistribution MemoryTracker::get_size_distribution() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return state_->distribution();
}

std::vector<TimeSlot> MemoryTracker::get_allocation_timeline() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    return {state_->timeline.begin(), state_->timeline.end()};
}

std::vector<HeatRegion> MemoryTracker::get_memory_heat_map(f64 min_temperature) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    if (!state_->config.enable_heat_mapping) return {};
    const f64 now = core::get_time_seconds();
    std::vector<HeatRegion> regions;
    for (const auto& [address, record] : state_->by_address) {
        const f64 temperature = record->heat_at(now);
        if (record->info.access_count == 0 || temperature < min_temperature) continue;
        regions.push_back({record->info.address, record->info.actual_size, record->info.access_count,
                           record->info.last_access_time, temperature, record->info.category});
    }
    std::ranges::stable_sort(regions, std::greater<>{}, &HeatRegion::temperature);
    return regions;
}

std::vector<LeakInfo> MemoryTracker::detect_leaks(f64 min_age) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    if (!state_->config.enable_leak_detection) return {};
    const f64 now = core::get_time_seconds();
    std::vector<LeakInfo> leaks;
    for (const TrackerAllocationInfo& info : state_->find_alive([min_age, now](const TrackerAllocationInfo& one) {
             return !one.is_intentional_leak && now - one.allocation_time >= min_age;
         })) {
        leaks.push_back({info, now - info.allocation_time});
    }
    return leaks;
}

void MemoryTracker::mark_as_intentional_leak(void* address) {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    if (const auto record = state_->alive.find(address); record != state_->alive.end()) {
        record->second.info.is_intentional_leak = true;
    }
}

std::vector<AllocationHotspot> MemoryTracker::get_allocation_hotspots() const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    std::vector<AllocationHotspot> hotspots;
    for (const auto& [id, place] : state_->places) hotspots.push_back({id, place.allocations, place.bytes});
    std::ranges::sort(hotspots, [](const AllocationHotspot& a, const AllocationHotspot& b) {
        return a.total_bytes != b.total_bytes ? a.total_bytes > b.total_bytes : a.call_stack < b.call_stack;
    });
    return hotspots;
}

std::vector<std::string> MemoryTracker::get_call_stack(u64 call_stack) const {
    const NotTracking guard;
    std::vector<std::string> functions;
#ifdef ECSCOPE_HAS_CALL_STACKS
    CallStack stack;
    {
        const std::lock_guard lock(state_->mutex);
        const auto place = state_->places.find(call_stack);
        if (place != state_->places.end()) stack = place->second.stack;
    }
    for (void* address : std::span(stack.frames).first(stack.depth)) functions.push_back(describe_frame(address));
#endif
    return functions;
}

usize MemoryTracker::predict_future_usage(f64 seconds_ahead) const {
    const NotTracking guard;
    const std::lock_guard lock(state_->mutex);
    const usize usage = state_->stats.total.current_allocated;
    if (!state_->config.enable_predictive_analysis || state_->timeline.empty()) return usage;

    f64 change = 0.0;
    for (const TimeSlot& slot : state_->timeline) {
        change += static_cast<f64>(slot.bytes_allocated) - static_cast<f64>(slot.bytes_deallocated);
    }
    // At least one slot, because in a shorter time any change looks enormous.
    const f64 elapsed = std::max(slot_duration, core::get_time_seconds() - state_->timeline.front().start_time);
    const f64 predicted = static_cast<f64>(usage) + change / elapsed * seconds_ahead;
    if (!(predicted > 0.0)) return 0;
    return predicted >= static_cast<f64>(largest_size) ? largest_size : static_cast<usize>(predicted);
}

bool MemoryTracker::export_to_json(const std::string& filename) const {
    const NotTracking guard;
    const auto numbers = [](const CategoryStats& stats) {
        return std::format(
            R"("current_allocated": {}, "peak_allocated": {}, "total_allocated": {}, "alignment_waste": {}, )"
            R"("current_allocations": {}, "peak_allocations": {}, "total_allocations": {}, )"
            R"("min_requested": {}, "max_requested": {}, "average_requested": {:.1f})",
            stats.current_allocated, stats.peak_allocated, stats.total_allocated, stats.alignment_waste,
            stats.current_allocations, stats.peak_allocations, stats.total_allocations, stats.min_requested,
            stats.max_requested, stats.average_requested());
    };
    GlobalStats stats;
    SizeDistribution distribution;
    {
        const std::lock_guard lock(state_->mutex);
        stats = state_->stats;
        distribution = state_->distribution();
    }

    std::string text = std::format("{{\n  \"time\": {:.3f},\n  \"untracked_allocations\": {},\n  \"total\": {{{}}},\n",
                                   core::get_time_seconds(), stats.untracked_allocations, numbers(stats.total));
    text += "  \"categories\": [";
    std::string_view separator = "\n";
    for (const CategoryStats& category : stats.by_category) {
        if (category.total_allocations == 0) continue;
        text += std::format("{}    {{\"name\": \"{}\", {}}}", separator, category_name(category.category),
                            numbers(category));
        separator = ",\n";
    }
    text += "\n  ],\n  \"sizes\": [";
    separator = "\n";
    for (const SizeDistribution::Bucket& bucket : distribution.buckets) {
        if (bucket.allocation_count == 0) continue;
        text += std::format(
            "{}    {{\"min_size\": {}, \"max_size\": {}, \"allocations\": {}, \"bytes\": {}, \"percentage\": {:.2f}}}",
            separator, bucket.min_size, bucket.max_size, bucket.allocation_count, bucket.total_bytes,
            bucket.percentage);
        separator = ",\n";
    }
    text += "\n  ]\n}\n";
    return write_file(filename, text);
}

bool MemoryTracker::export_timeline_csv(const std::string& filename) const {
    const NotTracking guard;
    std::string text = "start_time,end_time,allocations,deallocations,bytes_allocated,bytes_deallocated,peak_usage\n";
    for (const TimeSlot& slot : get_allocation_timeline()) {
        text += std::format("{:.1f},{:.1f},{},{},{},{},{}\n", slot.start_time, slot.end_time, slot.allocations,
                            slot.deallocations, slot.bytes_allocated, slot.bytes_deallocated, slot.peak_usage);
    }
    return write_file(filename, text);
}

bool MemoryTracker::export_heat_map_data(const std::string& filename) const {
    const NotTracking guard;
    std::string text = "address,size,access_count,last_access_time,temperature,category\n";
    for (const HeatRegion& region : get_memory_heat_map()) {
        text += std::format("{},{},{},{:.3f},{:.3f},{}\n", region.address, region.size, region.access_count,
                            region.last_access_time, region.temperature, category_name(region.category));
    }
    return write_file(filename, text);
}

}  // namespace ecscope::memory
