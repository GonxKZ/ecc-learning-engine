#include <ecscope/memory/arena.hpp>

#include <ecscope/core/log.hpp>
#include <ecscope/core/time.hpp>

#include "detail/debug_fill.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

namespace ecscope::memory {

namespace {

// With the memory at the start of a page, the padding of an allocation is the
// same in every run.
constexpr usize memory_alignment = 4096;

struct ArenaList {
    std::mutex mutex;
    std::vector<ArenaAllocator*> arenas;
};

// Never destroyed: an arena owned by a global object, such as the one inside
// the global ECS registry, leaves the list while the program is exiting.
ArenaList& existing_arenas() {
    static ArenaList* const list = new ArenaList;
    return *list;
}

void add_to_list(ArenaAllocator* arena) {
    auto& [mutex, arenas] = existing_arenas();
    const std::lock_guard lock(mutex);
    arenas.push_back(arena);
}

void remove_from_list(ArenaAllocator* arena) {
    auto& [mutex, arenas] = existing_arenas();
    const std::lock_guard lock(mutex);
    std::erase(arenas, arena);
}

// The bytes to skip until an aligned address, or nothing if the allocation is
// not possible.
std::optional<usize> padding_before(const byte* next, usize available, usize size, usize alignment) noexcept {
    if (size == 0 || !std::has_single_bit(alignment)) return std::nullopt;
    const usize past_aligned = reinterpret_cast<std::uintptr_t>(next) & (alignment - 1);
    const usize padding = past_aligned == 0 ? 0 : alignment - past_aligned;
    // Without adding the sizes: with a huge one, the sum would start again from
    // zero and seem to fit.
    if (padding > available || size > available - padding) return std::nullopt;
    return padding;
}

}  // namespace

ArenaAllocator::ArenaAllocator(usize size, const std::string& name, bool enable_tracking) {
    state_.memory = detail::allocate_aligned(size, memory_alignment);
    state_.stats.total_size = size;
    state_.name = name;
    state_.tracking = enable_tracking;
    state_.debug_fill = detail::fill_by_default;
    if (state_.debug_fill) std::fill_n(state_.memory.get(), size, state_.free_pattern);

    add_to_list(this);
    LOG_DEBUG("Arena '{}' created with {} bytes", name, size);
}

ArenaAllocator::~ArenaAllocator() { remove_from_list(this); }

ArenaAllocator::ArenaAllocator(ArenaAllocator&& other) noexcept
    : state_(std::exchange(other.state_, {})) {
    add_to_list(this);
}

ArenaAllocator& ArenaAllocator::operator=(ArenaAllocator&& other) noexcept {
    state_ = std::exchange(other.state_, {});
    return *this;
}

void* ArenaAllocator::allocate(usize size, usize alignment, const char* category) {
    return allocate_debug(size, alignment, category, nullptr, 0, nullptr);
}

void* ArenaAllocator::allocate_debug(usize size, usize alignment, const char* category, const char* file, int line,
                                     const char* function) {
    ArenaStats& stats = state_.stats;
    byte* const next = state_.memory.get() + stats.used_size;
    const std::optional<usize> padding = padding_before(next, available_size(), size, alignment);
    if (!padding) {
        if (!std::has_single_bit(alignment)) {
            LOG_ERROR("Arena '{}': the alignment {} is not a power of two", name(), alignment);
        } else if (size != 0) {
            LOG_WARN("Arena '{}' has no room for {} bytes aligned to {}: {} of {} are in use", name(), size, alignment,
                     used_size(), total_size());
        }
        return nullptr;
    }

    byte* const start = next + *padding;
    if (state_.tracking) {
        state_.records.push_back({start, size, alignment, category, core::get_time_seconds(), file, line, function});
    }
    if (state_.debug_fill) std::fill_n(start, size, state_.alloc_pattern);

    stats.used_size += *padding + size;
    stats.peak_usage = std::max(stats.peak_usage, stats.used_size);
    stats.wasted_bytes += *padding;
    ++stats.allocation_count;
    ++stats.active_allocations;
    return start;
}

void* ArenaAllocator::try_allocate(usize size, usize alignment) {
    return can_allocate(size, alignment) ? allocate(size, alignment) : nullptr;
}

bool ArenaAllocator::can_allocate(usize size, usize alignment) const noexcept {
    return padding_before(state_.memory.get() + used_size(), available_size(), size, alignment).has_value();
}

void ArenaAllocator::reset() {
    release_from(0);
    state_.stats.active_allocations = 0;
    state_.stats.wasted_bytes = 0;
    ++state_.resets;
}

void ArenaAllocator::clear() {
    reset();
    state_.stats.allocation_count = 0;
}

ArenaAllocator::Checkpoint ArenaAllocator::create_checkpoint() const noexcept {
    return {used_size(), state_.stats.active_allocations, state_.stats.wasted_bytes, state_.resets};
}

void ArenaAllocator::restore_checkpoint(const Checkpoint& checkpoint) {
    if (checkpoint.resets != state_.resets || checkpoint.offset > used_size()) return;

    release_from(checkpoint.offset);
    state_.stats.active_allocations = checkpoint.active_allocations;
    state_.stats.wasted_bytes = checkpoint.wasted_bytes;
}

void ArenaAllocator::release_from(usize offset) {
    byte* const first = state_.memory.get() + offset;
    if (state_.debug_fill) std::fill_n(first, used_size() - offset, state_.free_pattern);
    while (!state_.records.empty() && state_.records.back().ptr >= first) state_.records.pop_back();
    state_.stats.used_size = offset;
}

bool ArenaAllocator::owns(const void* ptr) const noexcept {
    // std::less orders any two pointers. Between those of different objects,
    // the operator does not promise it.
    constexpr std::less<const void*> before{};
    const byte* const memory = state_.memory.get();
    return ptr != nullptr && !before(ptr, memory) && before(ptr, memory + total_size());
}

f64 ArenaAllocator::usage_ratio() const noexcept {
    return total_size() == 0 ? 0.0 : static_cast<f64>(used_size()) / static_cast<f64>(total_size());
}

usize ArenaAllocator::get_allocation_size(const void* ptr) const noexcept {
    const auto record =
        std::ranges::lower_bound(state_.records, ptr, std::less<const void*>{},
                                 [](const AllocationInfo& info) { return static_cast<const void*>(info.ptr); });
    return record != state_.records.end() && record->ptr == ptr ? record->size : 0;
}

std::vector<ArenaAllocator::MemoryRegion> ArenaAllocator::get_memory_layout() const {
    std::vector<MemoryRegion> regions;
    usize covered = 0;
    const auto add_unused_until = [&regions, &covered](usize end, const char* category) {
        if (end > covered) regions.push_back({covered, end - covered, false, category, 0.0});
    };

    const f64 now = core::get_time_seconds();
    for (const AllocationInfo& record : state_.records) {
        const auto offset = static_cast<usize>(static_cast<const byte*>(record.ptr) - state_.memory.get());
        add_unused_until(offset, "Gap");
        regions.push_back(
            {offset, record.size, true, record.category ? record.category : "Unknown", now - record.timestamp});
        covered = offset + record.size;
    }
    if (used_size() > covered) {
        // Allocated without tracking.
        regions.push_back({covered, used_size() - covered, true, "Unknown", 0.0});
        covered = used_size();
    }
    add_unused_until(total_size(), "Free");
    return regions;
}

void ArenaAllocator::set_debug_patterns(byte alloc_pattern, byte free_pattern) noexcept {
    state_.alloc_pattern = alloc_pattern;
    state_.free_pattern = free_pattern;
}

namespace arena_registry {

std::vector<ArenaAllocator*> get_all_arenas() {
    auto& [mutex, arenas] = existing_arenas();
    const std::lock_guard lock(mutex);
    return arenas;
}

ArenaStats get_combined_stats() {
    ArenaStats sum;
    auto& [mutex, arenas] = existing_arenas();
    const std::lock_guard lock(mutex);
    for (const ArenaAllocator* arena : arenas) {
        const ArenaStats& stats = arena->stats();
        sum.total_size += stats.total_size;
        sum.used_size += stats.used_size;
        sum.peak_usage += stats.peak_usage;
        sum.wasted_bytes += stats.wasted_bytes;
        sum.allocation_count += stats.allocation_count;
        sum.active_allocations += stats.active_allocations;
    }
    return sum;
}

}  // namespace arena_registry

}  // namespace ecscope::memory
