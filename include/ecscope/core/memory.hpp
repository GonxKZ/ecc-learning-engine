#pragma once

#include "types.hpp"
#include "platform.hpp"
#include <memory>
#include <vector>
#include <span>
#include <type_traits>
#include <new>
#include <cassert>
#include <bit>
#include <utility>
#include <unordered_map>
#include <mutex>
#include <chrono>

/**
 * @file memory.hpp
 * @brief Advanced memory management utilities for ECS
 * 
 * This file provides high-performance memory utilities including:
 * - Custom allocators optimized for ECS patterns
 * - SIMD-optimized memory operations
 * - Memory tracking and debugging
 * - Pool and arena allocators
 * - Cache-friendly memory layouts
 * 
 * Educational Notes:
 * - Memory alignment is crucial for SIMD and cache performance
 * - Pool allocators eliminate fragmentation for same-size objects
 * - Arena allocators provide fast bulk allocation/deallocation
 * - Structure-of-Arrays (SoA) layout improves vectorization
 * - Memory prefetching can hide latency in predictable access patterns
 */

namespace ecscope::core {

// Constants namespace for backward compatibility
namespace constants {
    using namespace ecscope::core;
    constexpr usize DEFAULT_CHUNK_SIZE = 1 * MB; // 1MB default chunk size
    constexpr u32 INITIAL_VERSION = 1;           // Initial version for version tracking
}

namespace memory {

/// @brief Aligned memory deleter for unique_ptr
template<std::size_t Alignment = constants::SIMD_ALIGNMENT>
struct AlignedDeleter {
    void operator()(void* ptr) const noexcept {
        platform::memory::aligned_free(ptr);
    }
};

/// @brief Aligned unique pointer type
template<typename T, std::size_t Alignment = constants::SIMD_ALIGNMENT>
using aligned_unique_ptr = std::unique_ptr<T, AlignedDeleter<Alignment>>;

/// @brief Create aligned unique pointer
template<typename T, std::size_t Alignment = constants::SIMD_ALIGNMENT, typename... Args>
aligned_unique_ptr<T, Alignment> make_aligned_unique(Args&&... args) {
    static_assert(Alignment >= alignof(T), "Alignment must be at least alignof(T)");
    static_assert(std::has_single_bit(Alignment), "Alignment must be power of 2");
    
    void* ptr = platform::memory::aligned_alloc(sizeof(T), Alignment);
    if (!ptr) {
        throw std::bad_alloc();
    }
    
    try {
        return aligned_unique_ptr<T, Alignment>(new(ptr) T(std::forward<Args>(args)...));
    } catch (...) {
        platform::memory::aligned_free(ptr);
        throw;
    }
}

/// @brief SIMD-optimized memory operations
namespace simd {

/// @brief Fast memory copy using SIMD instructions when beneficial
void copy(void* dst, const void* src, std::size_t size) noexcept;

/// @brief Fast memory set using SIMD instructions when beneficial
void set(void* dst, std::uint8_t value, std::size_t size) noexcept;

/// @brief Fast memory compare using SIMD instructions when beneficial
int compare(const void* ptr1, const void* ptr2, std::size_t size) noexcept;

/// @brief Vectorized copy for aligned data
template<typename T>
void copy_aligned(T* dst, const T* src, std::size_t count) noexcept {
    static_assert(std::is_trivially_copyable_v<T>, "Type must be trivially copyable");
    
    if constexpr (sizeof(T) >= 32 && alignof(T) >= 32) {
        // Use SIMD for large, well-aligned types
        copy(dst, src, count * sizeof(T));
    } else {
        // Fall back to standard copy
        std::copy_n(src, count, dst);
    }
}

/// @brief Prefetch memory for read access
ECSCOPE_FORCE_INLINE void prefetch_read(const void* ptr, std::size_t size) noexcept {
    const auto* byte_ptr = static_cast<const std::uint8_t*>(ptr);
    for (std::size_t i = 0; i < size; i += constants::CACHE_LINE_SIZE) {
        platform::prefetch_read(byte_ptr + i);
    }
}

}  // namespace simd

/// @brief Memory pool for fixed-size allocations
template<std::size_t BlockSize, std::size_t Alignment = alignof(std::max_align_t)>
class MemoryPool {
public:
    static_assert(BlockSize >= sizeof(void*), "Block size must be at least pointer size");
    static_assert(std::has_single_bit(Alignment), "Alignment must be power of 2");
    
    explicit MemoryPool(std::size_t initial_blocks = 1024) {
        grow(initial_blocks);
    }
    
    ~MemoryPool() {
        for (auto* chunk : chunks_) {
            platform::memory::aligned_free(chunk);
        }
    }
    
    // Non-copyable, movable
    MemoryPool(const MemoryPool&) = delete;
    MemoryPool& operator=(const MemoryPool&) = delete;
    MemoryPool(MemoryPool&&) = default;
    MemoryPool& operator=(MemoryPool&&) = default;
    
    void* allocate() {
        if (ECSCOPE_UNLIKELY(!free_head_)) {
            grow(chunks_.empty() ? 1024 : chunks_.size() * 2);
        }
        
        void* ptr = free_head_;
        free_head_ = *static_cast<void**>(free_head_);
        ++allocated_blocks_;
        
        return ptr;
    }
    
    void deallocate(void* ptr) noexcept {
        if (!ptr) return;
        
        *static_cast<void**>(ptr) = free_head_;
        free_head_ = ptr;
        --allocated_blocks_;
    }
    
    std::size_t allocated_count() const noexcept { return allocated_blocks_; }
    std::size_t total_blocks() const noexcept { return total_blocks_; }
    std::size_t available_count() const noexcept { return total_blocks_ - allocated_blocks_; }
    
    constexpr std::size_t block_size() const noexcept { return BlockSize; }
    constexpr std::size_t alignment() const noexcept { return Alignment; }

private:
    static constexpr std::size_t AlignedBlockSize = platform::memory::align_up(BlockSize, Alignment);
    
    void grow(std::size_t new_blocks) {
        const std::size_t chunk_size = new_blocks * AlignedBlockSize;
        void* chunk = platform::memory::aligned_alloc(chunk_size, Alignment);
        if (!chunk) {
            throw std::bad_alloc();
        }
        
        chunks_.push_back(chunk);
        
        // Link free blocks
        auto* current = static_cast<std::uint8_t*>(chunk);
        for (std::size_t i = 0; i < new_blocks - 1; ++i) {
            *reinterpret_cast<void**>(current) = current + AlignedBlockSize;
            current += AlignedBlockSize;
        }
        
        // Last block points to previous free head
        *reinterpret_cast<void**>(current) = free_head_;
        free_head_ = chunk;
        
        total_blocks_ += new_blocks;
    }
    
    std::vector<void*> chunks_;
    void* free_head_{nullptr};
    std::size_t allocated_blocks_{0};
    std::size_t total_blocks_{0};
};

/// @brief Linear arena allocator for temporary allocations
class LinearArena {
public:
    explicit LinearArena(std::size_t size = constants::DEFAULT_CHUNK_SIZE) 
        : size_(size) {
        buffer_ = static_cast<std::uint8_t*>(
            platform::memory::aligned_alloc(size_, constants::CACHE_LINE_SIZE));
        if (!buffer_) {
            throw std::bad_alloc();
        }
        current_ = buffer_;
        end_ = buffer_ + size_;
    }
    
    ~LinearArena() {
        platform::memory::aligned_free(buffer_);
    }
    
    // Non-copyable, movable
    LinearArena(const LinearArena&) = delete;
    LinearArena& operator=(const LinearArena&) = delete;
    LinearArena(LinearArena&& other) noexcept 
        : buffer_(std::exchange(other.buffer_, nullptr))
        , current_(std::exchange(other.current_, nullptr))
        , end_(std::exchange(other.end_, nullptr))
        , size_(std::exchange(other.size_, 0)) {}
    
    LinearArena& operator=(LinearArena&& other) noexcept {
        if (this != &other) {
            platform::memory::aligned_free(buffer_);
            buffer_ = std::exchange(other.buffer_, nullptr);
            current_ = std::exchange(other.current_, nullptr);
            end_ = std::exchange(other.end_, nullptr);
            size_ = std::exchange(other.size_, 0);
        }
        return *this;
    }
    
    template<typename T>
    T* allocate(std::size_t count = 1) {
        static_assert(std::is_trivially_destructible_v<T>, 
                     "LinearArena only supports trivially destructible types");
        
        const std::size_t size = sizeof(T) * count;
        const std::size_t aligned_size = platform::memory::align_up(size, alignof(T));
        
        if (ECSCOPE_UNLIKELY(current_ + aligned_size > end_)) {
            throw std::bad_alloc();
        }
        
        T* result = reinterpret_cast<T*>(current_);
        current_ += aligned_size;
        
        return result;
    }
    
    void reset() noexcept {
        current_ = buffer_;
    }
    
    std::size_t used() const noexcept {
        return current_ - buffer_;
    }
    
    std::size_t available() const noexcept {
        return end_ - current_;
    }
    
    std::size_t capacity() const noexcept {
        return size_;
    }
    
    double utilization() const noexcept {
        return static_cast<double>(used()) / capacity();
    }

private:
    std::uint8_t* buffer_{nullptr};
    std::uint8_t* current_{nullptr};
    std::uint8_t* end_{nullptr};
    std::size_t size_{0};
};

/// @brief Stack allocator with marker-based unwinding
class StackAllocator {
public:
    using Marker = std::size_t;
    
    explicit StackAllocator(std::size_t size = constants::DEFAULT_CHUNK_SIZE)
        : size_(size) {
        buffer_ = static_cast<std::uint8_t*>(
            platform::memory::aligned_alloc(size_, constants::CACHE_LINE_SIZE));
        if (!buffer_) {
            throw std::bad_alloc();
        }
        current_ = buffer_;
        end_ = buffer_ + size_;
    }
    
    ~StackAllocator() {
        platform::memory::aligned_free(buffer_);
    }
    
    // Non-copyable, movable
    StackAllocator(const StackAllocator&) = delete;
    StackAllocator& operator=(const StackAllocator&) = delete;
    StackAllocator(StackAllocator&&) = default;
    StackAllocator& operator=(StackAllocator&&) = default;
    
    template<typename T>
    T* allocate(std::size_t count = 1) {
        const std::size_t size = sizeof(T) * count;
        const std::size_t aligned_size = platform::memory::align_up(size, alignof(T));
        
        if (ECSCOPE_UNLIKELY(current_ + aligned_size > end_)) {
            throw std::bad_alloc();
        }
        
        T* result = reinterpret_cast<T*>(current_);
        current_ += aligned_size;
        
        return result;
    }
    
    Marker get_marker() const noexcept {
        return current_ - buffer_;
    }
    
    void rewind_to_marker(Marker marker) noexcept {
        assert(marker <= used());
        current_ = buffer_ + marker;
    }
    
    void reset() noexcept {
        current_ = buffer_;
    }
    
    std::size_t used() const noexcept {
        return current_ - buffer_;
    }
    
    std::size_t available() const noexcept {
        return end_ - current_;
    }
    
    std::size_t capacity() const noexcept {
        return size_;
    }

private:
    std::uint8_t* buffer_{nullptr};
    std::uint8_t* current_{nullptr};
    std::uint8_t* end_{nullptr};
    std::size_t size_{0};
};

/// @brief Memory statistics structure
struct MemoryStats {
    std::size_t total_allocated{0};
    std::size_t current_allocated{0};
    std::size_t peak_allocated{0};
    std::size_t allocation_count{0};
    std::size_t deallocation_count{0};

    void reset() {
        total_allocated = 0;
        current_allocated = 0;
        peak_allocated = 0;
        allocation_count = 0;
        deallocation_count = 0;
    }
};

/// @brief Memory tracker for debugging and profiling
class MemoryTracker {
public:
    struct AllocationInfo {
        std::size_t size;
        std::size_t alignment;
        const char* tag;
        std::chrono::steady_clock::time_point timestamp;
    };

    static MemoryTracker& instance() {
        static MemoryTracker tracker;
        return tracker;
    }
    
    void track_allocation(void* ptr, std::size_t size, std::size_t alignment, const char* tag = "unknown") {
        std::lock_guard lock(mutex_);
        
        allocations_[ptr] = AllocationInfo{
            .size = size,
            .alignment = alignment,
            .tag = tag,
            .timestamp = std::chrono::steady_clock::now()
        };
        
        stats_.total_allocated += size;
        stats_.current_allocated += size;
        stats_.peak_allocated = std::max(stats_.peak_allocated, stats_.current_allocated);
        ++stats_.allocation_count;
    }
    
    void track_deallocation(void* ptr) {
        if (!ptr) return;
        
        std::lock_guard lock(mutex_);
        
        auto it = allocations_.find(ptr);
        if (it != allocations_.end()) {
            stats_.current_allocated -= it->second.size;
            ++stats_.deallocation_count;
            allocations_.erase(it);
        }
    }
    
    MemoryStats get_stats() const {
        std::lock_guard lock(mutex_);
        return stats_;
    }
    
    void reset_stats() {
        std::lock_guard lock(mutex_);
        stats_.reset();
    }
    
    std::vector<std::pair<void*, AllocationInfo>> get_active_allocations() const {
        std::lock_guard lock(mutex_);
        return std::vector<std::pair<void*, AllocationInfo>>(allocations_.begin(), allocations_.end());
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<void*, AllocationInfo> allocations_;
    MemoryStats stats_;
};

/// @brief Tracked allocator wrapper
template<typename Allocator>
class TrackedAllocator {
public:
    using allocator_type = Allocator;
    
    explicit TrackedAllocator(const char* tag = "tracked", Allocator alloc = {})
        : tag_(tag), allocator_(std::move(alloc)) {}
    
    template<typename T>
    T* allocate(std::size_t count = 1) {
        T* ptr = allocator_.template allocate<T>(count);
        MemoryTracker::instance().track_allocation(ptr, sizeof(T) * count, alignof(T), tag_);
        return ptr;
    }
    
    template<typename T>
    void deallocate(T* ptr) {
        MemoryTracker::instance().track_deallocation(ptr);
        allocator_.template deallocate<T>(ptr);
    }
    
    const Allocator& get_allocator() const noexcept { return allocator_; }
    Allocator& get_allocator() noexcept { return allocator_; }

private:
    const char* tag_;
    Allocator allocator_;
};

/// @brief RAII scope for stack allocator
class StackScope {
public:
    explicit StackScope(StackAllocator& allocator)
        : allocator_(allocator), marker_(allocator.get_marker()) {}
    
    ~StackScope() {
        allocator_.rewind_to_marker(marker_);
    }
    
    // Non-copyable, non-movable
    StackScope(const StackScope&) = delete;
    StackScope& operator=(const StackScope&) = delete;
    StackScope(StackScope&&) = delete;
    StackScope& operator=(StackScope&&) = delete;

private:
    StackAllocator& allocator_;
    StackAllocator::Marker marker_;
};

}  // namespace memory
}  // namespace ecscope::core