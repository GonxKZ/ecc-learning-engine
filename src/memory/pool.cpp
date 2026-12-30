#include <ecscope/memory/pool.hpp>

#include <ecscope/core/log.hpp>
#include <ecscope/core/time.hpp>

#include "detail/debug_fill.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace ecscope::memory {

namespace {

struct PoolList {
    std::mutex mutex;
    std::vector<PoolAllocator*> pools;
};

// Never destroyed: a pool owned by a global object, such as the one inside the
// global ECS registry, leaves the list while the program is exiting.
PoolList& existing_pools() {
    static PoolList* const list = new PoolList;
    return *list;
}

void add_to_list(PoolAllocator* pool) {
    auto& [mutex, pools] = existing_pools();
    const std::lock_guard lock(mutex);
    pools.push_back(pool);
}

void remove_from_list(PoolAllocator* pool) {
    auto& [mutex, pools] = existing_pools();
    const std::lock_guard lock(mutex);
    std::erase(pools, pool);
}

void add(PoolStats& sum, const PoolStats& stats) {
    sum.total_capacity += stats.total_capacity;
    sum.total_allocated += stats.total_allocated;
    sum.peak_allocated += stats.peak_allocated;
    sum.total_allocations += stats.total_allocations;
    sum.total_deallocations += stats.total_deallocations;
    sum.chunk_count += stats.chunk_count;
    sum.chunk_expansions += stats.chunk_expansions;
    sum.total_memory_used += stats.total_memory_used;
}

template <typename Chunk>
struct Position {
    Chunk* chunk = nullptr;
    usize index = 0;
};

// The block that starts at an address, with a null chunk if there is none.
template <typename Chunks>
auto find_block(Chunks& chunks, const void* ptr, usize block_size) noexcept
    -> Position<std::remove_reference_t<decltype((chunks.begin()->second))>> {
    auto next = chunks.upper_bound(static_cast<const byte*>(ptr));
    if (next == chunks.begin()) return {};
    auto& [memory, chunk] = *std::prev(next);
    // As numbers, because the address may not be of this memory.
    const usize offset = reinterpret_cast<std::uintptr_t>(ptr) - reinterpret_cast<std::uintptr_t>(memory);
    const usize index = offset / block_size;
    if (offset % block_size != 0 || index >= chunk.block_count) return {};
    return {&chunk, index};
}

usize longest_row_of_free(const std::vector<bool>& in_use) {
    usize longest = 0;
    usize row = 0;
    for (const bool used : in_use) {
        row = used ? 0 : row + 1;
        longest = std::max(longest, row);
    }
    return longest;
}

}  // namespace

PoolAllocator::PoolAllocator(usize block_size, usize initial_capacity, usize alignment, const std::string& name,
                             bool enable_tracking) {
    if (!std::has_single_bit(alignment)) {
        throw std::invalid_argument(std::format("Pool '{}': the alignment {} is not a power of two", name, alignment));
    }
    if (block_size > static_cast<usize>(std::numeric_limits<isize>::max())) throw std::bad_alloc();

    state_.name = name;
    state_.alignment = std::max(alignment, alignof(FreeBlock));
    state_.stats.block_size =
        (std::max(block_size, sizeof(FreeBlock)) + state_.alignment - 1) & ~(state_.alignment - 1);
    state_.growth = initial_capacity;
    state_.tracking = enable_tracking;
    state_.debug_fill = detail::fill_by_default;
    if (initial_capacity != 0) {
        add_chunk(initial_capacity);
        state_.chunks.begin()->second.initial = true;
    }

    // The list goes last. If the message found no memory, the pool would not
    // exist and the list would keep its address.
    LOG_DEBUG("Pool '{}' created with {} blocks of {} bytes", name, initial_capacity, state_.stats.block_size);
    add_to_list(this);
}

PoolAllocator::~PoolAllocator() { remove_from_list(this); }

PoolAllocator::PoolAllocator(PoolAllocator&& other) noexcept
    : state_(std::exchange(other.state_, {})) {
    add_to_list(this);
}

PoolAllocator& PoolAllocator::operator=(PoolAllocator&& other) noexcept {
    state_ = std::exchange(other.state_, {});
    return *this;
}

std::unique_lock<std::mutex> PoolAllocator::lock() const {
    return state_.thread_safe ? std::unique_lock(mutex_) : std::unique_lock(mutex_, std::defer_lock);
}

void* PoolAllocator::allocate(const char* category) { return allocate_debug(category, nullptr, 0, nullptr); }

void* PoolAllocator::allocate_debug(const char* category, const char* file, int line, const char* function) {
    const auto held = lock();
    if (state_.with_room.empty() && !(state_.can_grow && grow(state_.growth))) {
        LOG_WARN("Pool '{}' has no free block: its {} are in use", state_.name, state_.stats.total_capacity);
        return nullptr;
    }
    return take_block(category, file, line, function);
}

void* PoolAllocator::try_allocate(const char* category) {
    const auto held = lock();
    return state_.with_room.empty() ? nullptr : take_block(category, nullptr, 0, nullptr);
}

void* PoolAllocator::take_block(const char* category, const char* file, int line, const char* function) {
    Chunk& chunk = *state_.with_room.back();
    void* const block = chunk.free;
    chunk.free = chunk.free->next;
    if (++chunk.used == chunk.block_count) state_.with_room.pop_back();

    const usize block_size = state_.stats.block_size;
    const usize index = static_cast<usize>(static_cast<byte*>(block) - chunk.memory.get()) / block_size;
    chunk.in_use[index] = true;
    if (state_.tracking) {
        chunk.records[index] = {block, block_size, state_.alignment, category, core::get_time_seconds(),
                                file,  line,       function};
    }
    if (state_.debug_fill) std::fill_n(static_cast<byte*>(block), block_size, state_.alloc_pattern);

    PoolStats& stats = state_.stats;
    ++stats.total_allocations;
    ++stats.total_allocated;
    stats.peak_allocated = std::max(stats.peak_allocated, stats.total_allocated);
    return block;
}

void PoolAllocator::deallocate(void* ptr) {
    if (!ptr) return;

    const auto held = lock();
    const usize block_size = state_.stats.block_size;
    const auto [chunk, index] = find_block(state_.chunks, ptr, block_size);
    if (!chunk) {
        LOG_ERROR("Pool '{}': {} is not one of its blocks", state_.name, ptr);
        return;
    }
    if (!chunk->in_use[index]) {
        LOG_ERROR("Pool '{}': the block {} is already free", state_.name, ptr);
        return;
    }

    if (state_.debug_fill) std::fill_n(static_cast<byte*>(ptr), block_size, state_.free_pattern);
    chunk->in_use[index] = false;
    if (!chunk->records.empty()) chunk->records[index] = {};
    chunk->free = ::new (ptr) FreeBlock{chunk->free};
    if (chunk->used-- == chunk->block_count) state_.with_room.push_back(chunk);

    --state_.stats.total_allocated;
    ++state_.stats.total_deallocations;
}

bool PoolAllocator::can_hold(usize size, usize alignment) const {
    if (size == 0) return false;
    if (size <= block_size() && alignment <= this->alignment()) return true;
    LOG_ERROR("Pool '{}': {} bytes aligned to {} do not go in its blocks of {} aligned to {}", name(), size, alignment,
              block_size(), this->alignment());
    return false;
}

byte* PoolAllocator::block_at(const Chunk& chunk, usize index) const noexcept {
    return chunk.memory.get() + index * state_.stats.block_size;
}

void PoolAllocator::make_all_free(Chunk& chunk) const {
    if (state_.debug_fill) std::fill(block_at(chunk, 0), block_at(chunk, chunk.block_count), state_.free_pattern);
    chunk.used = 0;
    chunk.in_use.assign(chunk.block_count, false);
    std::ranges::fill(chunk.records, AllocationInfo{});
    // From the last to the first, so that they are given from the first to the
    // last.
    chunk.free = nullptr;
    for (usize index = chunk.block_count; index-- > 0;) {
        chunk.free = ::new (block_at(chunk, index)) FreeBlock{chunk.free};
    }
}

void PoolAllocator::add_chunk(usize block_count) {
    const usize size = detail::array_bytes(block_count, state_.stats.block_size);
    Chunk chunk;
    chunk.memory = detail::allocate_aligned(size, state_.alignment);
    chunk.block_count = block_count;
    chunk.creation_time = core::get_time_seconds();
    if (state_.tracking) chunk.records.resize(block_count);
    make_all_free(chunk);

    // With room for all the chunks, giving a block back never asks for memory.
    state_.with_room.reserve(state_.chunks.size() + 1);
    const byte* const address = chunk.memory.get();
    state_.with_room.push_back(&state_.chunks.emplace(address, std::move(chunk)).first->second);

    ++state_.stats.chunk_count;
    state_.stats.total_capacity += block_count;
    state_.stats.total_memory_used += size;
}

bool PoolAllocator::grow(usize block_count) {
    // A pool that was moved has no size for its blocks.
    if (block_count == 0 || state_.stats.block_size == 0) return false;
    if (state_.max_chunks != 0 && state_.chunks.size() >= state_.max_chunks) {
        LOG_WARN("Pool '{}' already has the {} chunks that it can have", state_.name, state_.max_chunks);
        return false;
    }
    try {
        add_chunk(block_count);
    } catch (const std::bad_alloc&) {
        LOG_ERROR("Pool '{}': there is no memory for {} more blocks", state_.name, block_count);
        return false;
    }
    ++state_.stats.chunk_expansions;
    return true;
}

bool PoolAllocator::expand_pool(usize capacity) {
    const auto held = lock();
    return grow(capacity == 0 ? state_.growth : capacity);
}

usize PoolAllocator::shrink_pool() {
    const auto held = lock();
    std::erase_if(state_.with_room, [](const Chunk* chunk) { return chunk->can_be_freed(); });

    const usize before = state_.chunks.size();
    for (auto entry = state_.chunks.begin(); entry != state_.chunks.end();) {
        const Chunk& chunk = entry->second;
        if (chunk.can_be_freed()) {
            state_.stats.total_capacity -= chunk.block_count;
            state_.stats.total_memory_used -= chunk.block_count * state_.stats.block_size;
            entry = state_.chunks.erase(entry);
        } else {
            ++entry;
        }
    }
    state_.stats.chunk_count = state_.chunks.size();
    return before - state_.chunks.size();
}

void PoolAllocator::take_all_back() {
    state_.with_room.clear();
    for (auto& [address, chunk] : state_.chunks) {
        make_all_free(chunk);
        state_.with_room.push_back(&chunk);
    }
    state_.stats.total_deallocations += state_.stats.total_allocated;
    state_.stats.total_allocated = 0;
}

void PoolAllocator::reset() {
    const auto held = lock();
    take_all_back();
}

void PoolAllocator::clear() {
    const auto held = lock();
    take_all_back();
    state_.stats.peak_allocated = 0;
    state_.stats.total_allocations = 0;
    state_.stats.total_deallocations = 0;
    state_.stats.chunk_expansions = 0;
}

void PoolAllocator::reset_stats() {
    const auto held = lock();
    state_.stats.peak_allocated = state_.stats.total_allocated;
    state_.stats.total_allocations = state_.stats.total_allocated;
    state_.stats.total_deallocations = 0;
    state_.stats.chunk_expansions = 0;
}

bool PoolAllocator::owns(const void* ptr) const noexcept {
    const auto held = lock();
    return find_block(state_.chunks, ptr, state_.stats.block_size).chunk != nullptr;
}

bool PoolAllocator::is_allocated(const void* ptr) const noexcept {
    const auto held = lock();
    const auto [chunk, index] = find_block(state_.chunks, ptr, state_.stats.block_size);
    return chunk && chunk->in_use[index];
}

PoolStats PoolAllocator::stats() const {
    const auto held = lock();
    return state_.stats;
}

usize PoolAllocator::free_count() const {
    const PoolStats now = stats();
    return now.total_capacity - now.total_allocated;
}

void PoolAllocator::set_expansion_enabled(bool allow_expansion) {
    const auto held = lock();
    state_.can_grow = allow_expansion;
}

void PoolAllocator::set_max_chunks(usize max_chunks) {
    const auto held = lock();
    state_.max_chunks = max_chunks;
}

void PoolAllocator::set_debug_fill_enabled(bool enabled) {
    const auto held = lock();
    state_.debug_fill = enabled;
}

void PoolAllocator::set_debug_patterns(byte alloc_pattern, byte free_pattern) {
    const auto held = lock();
    state_.alloc_pattern = alloc_pattern;
    state_.free_pattern = free_pattern;
}

void PoolAllocator::set_tracking_enabled(bool enabled) {
    const auto held = lock();
    if (enabled) {
        for (auto& [address, chunk] : state_.chunks) chunk.records.resize(chunk.block_count);
    }
    state_.tracking = enabled;
}

bool PoolAllocator::is_tracking_enabled() const {
    const auto held = lock();
    return state_.tracking;
}

std::vector<AllocationInfo> PoolAllocator::get_active_allocations() const {
    const auto held = lock();
    std::vector<AllocationInfo> active;
    for (const auto& [address, chunk] : state_.chunks) {
        std::ranges::copy_if(chunk.records, std::back_inserter(active),
                             [](const AllocationInfo& record) { return record.ptr != nullptr; });
    }
    return active;
}

std::optional<AllocationInfo> PoolAllocator::find_allocation_info(const void* ptr) const {
    const auto held = lock();
    const auto [chunk, index] = find_block(state_.chunks, ptr, state_.stats.block_size);
    if (!chunk || chunk->records.empty() || !chunk->records[index].ptr) return std::nullopt;
    return chunk->records[index];
}

std::vector<PoolAllocator::BlockInfo> PoolAllocator::get_memory_layout() const {
    const auto held = lock();
    const f64 now = core::get_time_seconds();
    std::vector<BlockInfo> blocks;
    blocks.reserve(state_.stats.total_capacity);
    usize chunk_index = 0;
    for (const auto& [address, chunk] : state_.chunks) {
        for (usize index = 0; index < chunk.block_count; ++index) {
            BlockInfo block{block_at(chunk, index), index, chunk_index, chunk.in_use[index], nullptr, 0.0, 0.0};
            if (!chunk.records.empty() && chunk.records[index].ptr) {
                block.category = chunk.records[index].category;
                block.allocation_time = chunk.records[index].timestamp;
                block.age = now - block.allocation_time;
            }
            blocks.push_back(block);
        }
        ++chunk_index;
    }
    return blocks;
}

PoolAllocator::FreeListInfo PoolAllocator::get_free_list_info() const {
    const auto held = lock();
    FreeListInfo info{};
    for (const auto& [address, chunk] : state_.chunks) {
        for (FreeBlock* block = chunk.free; block; block = block->next) info.free_blocks.push_back(block);
        info.free_chunks.push_back(chunk.block_count - chunk.used);
        info.max_contiguous_free = std::max(info.max_contiguous_free, longest_row_of_free(chunk.in_use));
    }
    info.total_free = info.free_blocks.size();
    if (info.total_free != 0) {
        info.fragmentation_score = 1.0 - static_cast<f64>(info.max_contiguous_free) / static_cast<f64>(info.total_free);
    }
    return info;
}

std::vector<PoolAllocator::ChunkInfo> PoolAllocator::get_chunk_info() const {
    const auto held = lock();
    const f64 now = core::get_time_seconds();
    std::vector<ChunkInfo> chunks;
    for (const auto& [address, chunk] : state_.chunks) {
        chunks.push_back({chunk.memory.get(), chunk.block_count, chunk.used,
                          static_cast<f64>(chunk.used) / static_cast<f64>(chunk.block_count), chunk.creation_time,
                          now - chunk.creation_time, chunk.can_be_freed()});
    }
    return chunks;
}

// What is wrong, or an empty text.
std::string PoolAllocator::find_damage() const {
    usize used = 0;
    for (const auto& [address, chunk] : state_.chunks) {
        usize free = 0;
        for (const FreeBlock* block = chunk.free; block; block = block->next) {
            // Before reading its pointer, because the one that led here may
            // have been written by someone else.
            const auto [owner, index] = find_block(state_.chunks, block, state_.stats.block_size);
            if (owner != &chunk) return "a list of free blocks leaves its chunk";
            if (chunk.in_use[index]) return "a block in use is in a list of free blocks";
            if (++free > chunk.block_count) return "a list of free blocks has no end";
        }
        if (free + chunk.used != chunk.block_count) return "a list of free blocks is not complete";
        used += chunk.used;
    }
    return used == state_.stats.total_allocated ? "" : "the number of blocks in use is not the sum of the chunks";
}

bool PoolAllocator::validate_integrity() const {
    const auto held = lock();
    const std::string damage = find_damage();
    if (!damage.empty()) LOG_ERROR("Pool '{}': {}", state_.name, damage);
    return damage.empty();
}

std::string PoolAllocator::generate_diagnostic_report() const {
    const auto held = lock();
    const PoolStats& stats = state_.stats;
    std::string report;
    const auto out = std::back_inserter(report);
    std::format_to(out, "Pool '{}'\n", state_.name);
    std::format_to(out, "  Blocks of {} bytes aligned to {}\n", stats.block_size, state_.alignment);
    std::format_to(out, "  In use: {} of {} ({:.1f} %), {} at most\n", stats.total_allocated, stats.total_capacity,
                   stats.efficiency_ratio() * 100.0, stats.peak_allocated);
    std::format_to(out, "  Given: {}, back: {}\n", stats.total_allocations, stats.total_deallocations);
    std::format_to(out, "  Memory: {} bytes in {} chunks\n", stats.total_memory_used, stats.chunk_count);
    for (const auto& [address, chunk] : state_.chunks) {
        std::format_to(out, "    {} of {} in use{}\n", chunk.used, chunk.block_count, chunk.initial ? ", initial" : "");
    }
    const std::string damage = find_damage();
    std::format_to(out, "  Integrity: {}\n", damage.empty() ? "correct" : damage);
    return report;
}

namespace pool_registry {

std::vector<PoolAllocator*> get_all_pools() {
    auto& [mutex, pools] = existing_pools();
    const std::lock_guard lock(mutex);
    return pools;
}

PoolStats get_combined_stats() {
    PoolStats sum;
    auto& [mutex, pools] = existing_pools();
    const std::lock_guard lock(mutex);
    for (const PoolAllocator* pool : pools) add(sum, pool->stats());
    return sum;
}

std::string generate_system_report() {
    PoolStats sum;
    std::string lines;
    auto& [mutex, pools] = existing_pools();
    const std::lock_guard lock(mutex);
    for (const PoolAllocator* pool : pools) {
        const PoolStats stats = pool->stats();
        add(sum, stats);
        std::format_to(std::back_inserter(lines), "  '{}': {} of {} blocks of {} bytes in use, in {} chunks\n",
                       pool->name(), stats.total_allocated, stats.total_capacity, stats.block_size, stats.chunk_count);
    }
    return std::format("Pools: {}\n  Together: {} of {} blocks in use ({:.1f} %), {} bytes\n{}", pools.size(),
                       sum.total_allocated, sum.total_capacity, sum.efficiency_ratio() * 100.0, sum.total_memory_used,
                       lines);
}

}  // namespace pool_registry

}  // namespace ecscope::memory
