#pragma once

#include <cstdint>
#include <memory>
#include <thread>
#include <chrono>

/**
 * @file platform.hpp
 * @brief Platform-specific abstractions and utilities
 * 
 * This file provides cross-platform abstractions for:
 * - CPU feature detection
 * - Memory alignment
 * - Thread utilities
 * - Performance counters
 * - Compiler-specific optimizations
 * 
 * Educational Notes:
 * - Platform detection using preprocessor macros
 * - SIMD instruction set detection
 * - Branch prediction hints
 * - Cache prefetching
 * - Thread affinity and priority
 */

// Platform detection
#ifdef _WIN32
    #define ECSCOPE_PLATFORM_WINDOWS
    #ifdef _WIN64
        #define ECSCOPE_PLATFORM_WIN64
    #endif
#elif defined(__linux__)
    #define ECSCOPE_PLATFORM_LINUX
#elif defined(__APPLE__)
    #define ECSCOPE_PLATFORM_APPLE
    #ifdef TARGET_OS_MAC
        #define ECSCOPE_PLATFORM_MACOS
    #endif
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    #define ECSCOPE_PLATFORM_BSD
#endif

// Architecture detection
#if defined(_M_X64) || defined(__x86_64__) || defined(__amd64__)
    #define ECSCOPE_ARCH_X64
#elif defined(_M_IX86) || defined(__i386__)
    #define ECSCOPE_ARCH_X86
#elif defined(_M_ARM64) || defined(__aarch64__)
    #define ECSCOPE_ARCH_ARM64
#elif defined(_M_ARM) || defined(__arm__)
    #define ECSCOPE_ARCH_ARM
#endif

// Compiler detection
#if defined(_MSC_VER)
    #define ECSCOPE_COMPILER_MSVC
    #define ECSCOPE_COMPILER_VERSION _MSC_VER
#elif defined(__clang__)
    #define ECSCOPE_COMPILER_CLANG
    #define ECSCOPE_COMPILER_VERSION (__clang_major__ * 10000 + __clang_minor__ * 100 + __clang_patchlevel__)
#elif defined(__GNUC__)
    #define ECSCOPE_COMPILER_GCC
    #define ECSCOPE_COMPILER_VERSION (__GNUC__ * 10000 + __GNUC_MINOR__ * 100 + __GNUC_PATCHLEVEL__)
#endif

// Branch prediction hints
#if defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    #define ECSCOPE_LIKELY(x)   __builtin_expect(!!(x), 1)
    #define ECSCOPE_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
    #define ECSCOPE_LIKELY(x)   (x)
    #define ECSCOPE_UNLIKELY(x) (x)
#endif

// Force inline
#if defined(ECSCOPE_COMPILER_MSVC)
    #define ECSCOPE_FORCE_INLINE __forceinline
#elif defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    #define ECSCOPE_FORCE_INLINE __attribute__((always_inline)) inline
#else
    #define ECSCOPE_FORCE_INLINE inline
#endif

// No inline
#if defined(ECSCOPE_COMPILER_MSVC)
    #define ECSCOPE_NO_INLINE __declspec(noinline)
#elif defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    #define ECSCOPE_NO_INLINE __attribute__((noinline))
#else
    #define ECSCOPE_NO_INLINE
#endif

// Alignment
#if defined(ECSCOPE_COMPILER_MSVC)
    #define ECSCOPE_ALIGN(n) __declspec(align(n))
#elif defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    #define ECSCOPE_ALIGN(n) __attribute__((aligned(n)))
#else
    #define ECSCOPE_ALIGN(n)
#endif

// Cache line alignment
#define ECSCOPE_CACHE_ALIGNED ECSCOPE_ALIGN(64)

// SIMD alignment
#define ECSCOPE_SIMD_ALIGNED ECSCOPE_ALIGN(32)

namespace ecscope::core::platform {

/// @brief CPU feature flags
struct CpuFeatures {
    bool sse{false};
    bool sse2{false};
    bool sse3{false};
    bool ssse3{false};
    bool sse4_1{false};
    bool sse4_2{false};
    bool avx{false};
    bool avx2{false};
    bool avx512{false};
    bool neon{false};  // ARM NEON
    bool fma{false};
    
    std::uint32_t cache_line_size{64};
    std::uint32_t logical_cores{1};
    std::uint32_t physical_cores{1};
};

/// @brief Detect CPU features at runtime
CpuFeatures detect_cpu_features() noexcept;

/// @brief Get the global CPU features (cached)
const CpuFeatures& get_cpu_features() noexcept;

/// @brief High-resolution timer
class HighResolutionTimer {
public:
    using clock = std::chrono::high_resolution_clock;
    using time_point = clock::time_point;
    using duration = clock::duration;
    
    HighResolutionTimer() noexcept : start_time_(clock::now()) {}
    
    void reset() noexcept { start_time_ = clock::now(); }
    
    std::uint64_t elapsed_nanoseconds() const noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            clock::now() - start_time_).count();
    }
    
    std::uint64_t elapsed_microseconds() const noexcept {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            clock::now() - start_time_).count();
    }
    
    std::uint64_t elapsed_milliseconds() const noexcept {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            clock::now() - start_time_).count();
    }
    
    double elapsed_seconds() const noexcept {
        return std::chrono::duration<double>(clock::now() - start_time_).count();
    }

private:
    time_point start_time_;
};

/// @brief Memory prefetch hints
ECSCOPE_FORCE_INLINE void prefetch_read(const void* ptr) noexcept {
#if defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    __builtin_prefetch(ptr, 0, 3);  // Read, high temporal locality
#elif defined(ECSCOPE_COMPILER_MSVC)
    _mm_prefetch(static_cast<const char*>(ptr), _MM_HINT_T0);
#else
    (void)ptr;  // No-op
#endif
}

ECSCOPE_FORCE_INLINE void prefetch_write(const void* ptr) noexcept {
#if defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    __builtin_prefetch(ptr, 1, 3);  // Write, high temporal locality
#elif defined(ECSCOPE_COMPILER_MSVC)
    _mm_prefetch(static_cast<const char*>(ptr), _MM_HINT_T0);
#else
    (void)ptr;  // No-op
#endif
}

/// @brief Memory barriers
ECSCOPE_FORCE_INLINE void memory_barrier() noexcept {
#if defined(ECSCOPE_COMPILER_MSVC)
    _ReadWriteBarrier();
#elif defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
    __asm__ __volatile__ ("" ::: "memory");
#endif
}

/// @brief CPU pause/yield instruction
ECSCOPE_FORCE_INLINE void cpu_pause() noexcept {
#if defined(ECSCOPE_ARCH_X64) || defined(ECSCOPE_ARCH_X86)
    #if defined(ECSCOPE_COMPILER_MSVC)
        _mm_pause();
    #elif defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
        __asm__ __volatile__ ("pause" ::: "memory");
    #endif
#elif defined(ECSCOPE_ARCH_ARM64) || defined(ECSCOPE_ARCH_ARM)
    #if defined(ECSCOPE_COMPILER_GCC) || defined(ECSCOPE_COMPILER_CLANG)
        __asm__ __volatile__ ("yield" ::: "memory");
    #endif
#else
    std::this_thread::yield();
#endif
}

/// @brief Thread utilities
namespace thread {

/// @brief Get hardware thread count
inline std::uint32_t hardware_concurrency() noexcept {
    const auto count = std::thread::hardware_concurrency();
    return count > 0 ? count : 1;
}

/// @brief Thread priority levels
enum class Priority : std::uint8_t {
    Lowest = 0,
    Low = 1,
    Normal = 2,
    High = 3,
    Highest = 4,
    Critical = 5  // Real-time priority (use with caution)
};

/// @brief Set thread priority (platform-specific implementation)
void set_priority(std::thread& thread, Priority priority) noexcept;

/// @brief Set current thread priority
void set_current_priority(Priority priority) noexcept;

/// @brief Set thread name for debugging
void set_name(std::thread& thread, const char* name) noexcept;

/// @brief Set current thread name
void set_current_name(const char* name) noexcept;

/// @brief Bind thread to specific CPU core (0-based)
void set_affinity(std::thread& thread, std::uint32_t core_id) noexcept;

/// @brief Bind current thread to specific CPU core
void set_current_affinity(std::uint32_t core_id) noexcept;

}  // namespace thread

/// @brief Memory utilities
namespace memory {

/// @brief Aligned allocation
void* aligned_alloc(std::size_t size, std::size_t alignment) noexcept;

/// @brief Aligned deallocation
void aligned_free(void* ptr) noexcept;

/// @brief Check if pointer is aligned
constexpr bool is_aligned(const void* ptr, std::size_t alignment) noexcept {
    return (reinterpret_cast<std::uintptr_t>(ptr) & (alignment - 1)) == 0;
}

/// @brief Align up to next boundary
constexpr std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return (value + alignment - 1) & ~(alignment - 1);
}

/// @brief Align down to previous boundary
constexpr std::size_t align_down(std::size_t value, std::size_t alignment) noexcept {
    return value & ~(alignment - 1);
}

/// @brief Get page size
std::size_t get_page_size() noexcept;

/// @brief Get virtual memory granularity
std::size_t get_allocation_granularity() noexcept;

}  // namespace memory

/// @brief Performance counters
namespace perf {

/// @brief CPU cycle counter (if available)
std::uint64_t get_cpu_cycles() noexcept;

/// @brief CPU timestamp counter
std::uint64_t get_timestamp_counter() noexcept;

/// @brief Memory usage information
struct MemoryInfo {
    std::size_t virtual_used{};
    std::size_t physical_used{};
    std::size_t virtual_peak{};
    std::size_t physical_peak{};
};

/// @brief Get current process memory usage
MemoryInfo get_memory_info() noexcept;

}  // namespace perf

}  // namespace ecscope::core::platform

// Include platform-specific implementations
#ifdef ECSCOPE_PLATFORM_WINDOWS
    #include "platform_windows.hpp"
#elif defined(ECSCOPE_PLATFORM_LINUX)
    #include "platform_linux.hpp"
#elif defined(ECSCOPE_PLATFORM_APPLE)
    #include "platform_apple.hpp"
#endif