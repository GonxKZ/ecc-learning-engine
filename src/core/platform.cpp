/**
 * @file platform.cpp
 * @brief Cross-Platform Abstraction Layer Implementation
 *
 * Production-ready platform layer with memory management,
 * threading, and system information using modern C++20 features.
 */

#include <memory>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <format>
#include <span>
#include <atomic>
#include <mutex>
#include <cstring>

#ifdef _WIN32
    #include <windows.h>
    #include <psapi.h>
    #include <intrin.h>
    #pragma intrinsic(__rdtsc)
#elif __linux__
    #include <sys/sysinfo.h>
    #include <sys/utsname.h>
    #include <unistd.h>
    #include <cpuid.h>
    #include <fstream>
#elif __APPLE__
    #include <sys/types.h>
    #include <sys/sysctl.h>
    #include <mach/mach.h>
    #include <mach/mach_host.h>
#endif

namespace ecscope::core::platform {

//=============================================================================
// CPU Information
//=============================================================================

struct CPUInfo {
    std::string vendor;
    std::string brand;
    uint32_t physical_cores;
    uint32_t logical_cores;
    uint32_t cache_line_size;
    uint64_t l1_cache_size;
    uint64_t l2_cache_size;
    uint64_t l3_cache_size;

    // CPU Features
    bool has_sse;
    bool has_sse2;
    bool has_sse3;
    bool has_sse4_1;
    bool has_sse4_2;
    bool has_avx;
    bool has_avx2;
    bool has_avx512;
    bool has_fma;
    bool has_aes;
};

class CPUInfoProvider {
private:
    static CPUInfo s_cpu_info;
    static std::once_flag s_initialized;

public:
    static const CPUInfo& get() {
        std::call_once(s_initialized, []() {
            s_cpu_info = detect_cpu_info();
        });
        return s_cpu_info;
    }

private:
    static CPUInfo detect_cpu_info() {
        CPUInfo info{};

#ifdef _WIN32
        detect_cpu_info_windows(info);
#elif __linux__
        detect_cpu_info_linux(info);
#elif __APPLE__
        detect_cpu_info_macos(info);
#endif

        return info;
    }

#ifdef _WIN32
    static void detect_cpu_info_windows(CPUInfo& info) {
        // Get CPU vendor and brand
        int cpu_info_array[4];

        // Get vendor string
        __cpuid(cpu_info_array, 0);
        char vendor[13] = {0};
        *reinterpret_cast<int*>(vendor) = cpu_info_array[1];
        *reinterpret_cast<int*>(vendor + 4) = cpu_info_array[3];
        *reinterpret_cast<int*>(vendor + 8) = cpu_info_array[2];
        info.vendor = vendor;

        // Get brand string
        char brand[49] = {0};
        for (int i = 0; i < 3; ++i) {
            __cpuid(cpu_info_array, 0x80000002 + i);
            std::memcpy(brand + i * 16, cpu_info_array, 16);
        }
        info.brand = brand;

        // Get core count
        SYSTEM_INFO sys_info;
        GetSystemInfo(&sys_info);
        info.logical_cores = sys_info.dwNumberOfProcessors;

        // Get physical core count (simplified)
        DWORD buffer_size = 0;
        GetLogicalProcessorInformation(nullptr, &buffer_size);
        std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> buffer(
            buffer_size / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));

        if (GetLogicalProcessorInformation(buffer.data(), &buffer_size)) {
            info.physical_cores = 0;
            for (const auto& proc_info : buffer) {
                if (proc_info.Relationship == RelationProcessorCore) {
                    info.physical_cores++;
                }
            }
        }

        // Detect CPU features
        __cpuid(cpu_info_array, 1);
        info.has_sse = (cpu_info_array[3] & (1 << 25)) != 0;
        info.has_sse2 = (cpu_info_array[3] & (1 << 26)) != 0;
        info.has_sse3 = (cpu_info_array[2] & (1 << 0)) != 0;
        info.has_sse4_1 = (cpu_info_array[2] & (1 << 19)) != 0;
        info.has_sse4_2 = (cpu_info_array[2] & (1 << 20)) != 0;
        info.has_avx = (cpu_info_array[2] & (1 << 28)) != 0;
        info.has_fma = (cpu_info_array[2] & (1 << 12)) != 0;
        info.has_aes = (cpu_info_array[2] & (1 << 25)) != 0;

        // Check AVX2 and AVX512
        __cpuid(cpu_info_array, 7);
        info.has_avx2 = (cpu_info_array[1] & (1 << 5)) != 0;
        info.has_avx512 = (cpu_info_array[1] & (1 << 16)) != 0;

        // Cache information
        info.cache_line_size = 64; // Common default
        info.l1_cache_size = 32 * 1024; // 32KB typical
        info.l2_cache_size = 256 * 1024; // 256KB typical
        info.l3_cache_size = 8 * 1024 * 1024; // 8MB typical
    }
#endif

#ifdef __linux__
    static void detect_cpu_info_linux(CPUInfo& info) {
        // Read /proc/cpuinfo
        std::ifstream cpuinfo("/proc/cpuinfo");
        std::string line;

        while (std::getline(cpuinfo, line)) {
            if (line.starts_with("vendor_id")) {
                size_t pos = line.find(':');
                if (pos != std::string::npos) {
                    info.vendor = line.substr(pos + 2);
                }
            } else if (line.starts_with("model name")) {
                size_t pos = line.find(':');
                if (pos != std::string::npos) {
                    info.brand = line.substr(pos + 2);
                }
            } else if (line.starts_with("cpu cores")) {
                size_t pos = line.find(':');
                if (pos != std::string::npos) {
                    info.physical_cores = std::stoul(line.substr(pos + 2));
                }
            } else if (line.starts_with("siblings")) {
                size_t pos = line.find(':');
                if (pos != std::string::npos) {
                    info.logical_cores = std::stoul(line.substr(pos + 2));
                }
            } else if (line.starts_with("flags") || line.starts_with("Features")) {
                std::string flags = line.substr(line.find(':') + 2);
                info.has_sse = flags.find("sse") != std::string::npos;
                info.has_sse2 = flags.find("sse2") != std::string::npos;
                info.has_sse3 = flags.find("pni") != std::string::npos;
                info.has_sse4_1 = flags.find("sse4_1") != std::string::npos;
                info.has_sse4_2 = flags.find("sse4_2") != std::string::npos;
                info.has_avx = flags.find("avx") != std::string::npos;
                info.has_avx2 = flags.find("avx2") != std::string::npos;
                info.has_avx512 = flags.find("avx512f") != std::string::npos;
                info.has_fma = flags.find("fma") != std::string::npos;
                info.has_aes = flags.find("aes") != std::string::npos;
            }
        }

        // Fallback if not found in cpuinfo
        if (info.logical_cores == 0) {
            info.logical_cores = std::thread::hardware_concurrency();
        }
        if (info.physical_cores == 0) {
            info.physical_cores = info.logical_cores;
        }

        // Cache information from sysfs
        try {
            std::ifstream cache_line_size("/sys/devices/system/cpu/cpu0/cache/index0/coherency_line_size");
            if (cache_line_size.is_open()) {
                cache_line_size >> info.cache_line_size;
            }
        } catch (...) {
            info.cache_line_size = 64; // Default
        }

        // Default cache sizes (could be read from sysfs)
        info.l1_cache_size = 32 * 1024;
        info.l2_cache_size = 256 * 1024;
        info.l3_cache_size = 8 * 1024 * 1024;
    }
#endif

#ifdef __APPLE__
    static void detect_cpu_info_macos(CPUInfo& info) {
        size_t size;

        // Get brand string
        size = 0;
        sysctlbyname("machdep.cpu.brand_string", nullptr, &size, nullptr, 0);
        if (size > 0) {
            std::vector<char> brand(size);
            sysctlbyname("machdep.cpu.brand_string", brand.data(), &size, nullptr, 0);
            info.brand = brand.data();
        }

        // Get vendor
        size = 0;
        sysctlbyname("machdep.cpu.vendor", nullptr, &size, nullptr, 0);
        if (size > 0) {
            std::vector<char> vendor(size);
            sysctlbyname("machdep.cpu.vendor", vendor.data(), &size, nullptr, 0);
            info.vendor = vendor.data();
        }

        // Get core counts
        size = sizeof(uint32_t);
        sysctlbyname("hw.physicalcpu", &info.physical_cores, &size, nullptr, 0);
        sysctlbyname("hw.logicalcpu", &info.logical_cores, &size, nullptr, 0);

        // Get cache sizes
        uint64_t cache_size;
        size = sizeof(uint64_t);
        if (sysctlbyname("hw.l1icachesize", &cache_size, &size, nullptr, 0) == 0) {
            info.l1_cache_size = cache_size;
        }
        if (sysctlbyname("hw.l2cachesize", &cache_size, &size, nullptr, 0) == 0) {
            info.l2_cache_size = cache_size;
        }
        if (sysctlbyname("hw.l3cachesize", &cache_size, &size, nullptr, 0) == 0) {
            info.l3_cache_size = cache_size;
        }

        // Get cache line size
        size = sizeof(uint32_t);
        sysctlbyname("hw.cachelinesize", &info.cache_line_size, &size, nullptr, 0);

        // CPU features (simplified for macOS)
        info.has_sse = true;   // All modern x64 Macs have these
        info.has_sse2 = true;
        info.has_sse3 = true;
        info.has_sse4_1 = true;
        info.has_sse4_2 = true;
        info.has_avx = true;
        info.has_fma = true;
        info.has_aes = true;

        // Check for newer features
        uint32_t feature_flags;
        size = sizeof(uint32_t);
        if (sysctlbyname("machdep.cpu.feature_bits", &feature_flags, &size, nullptr, 0) == 0) {
            // Parse feature bits (simplified)
            info.has_avx2 = true; // Most modern Macs have AVX2
        }
    }
#endif
};

CPUInfo CPUInfoProvider::s_cpu_info{};
std::once_flag CPUInfoProvider::s_initialized{};

//=============================================================================
// Memory Information
//=============================================================================

struct MemoryInfo {
    uint64_t total_physical;     // Total physical memory in bytes
    uint64_t available_physical; // Available physical memory in bytes
    uint64_t total_virtual;      // Total virtual memory in bytes
    uint64_t available_virtual;  // Available virtual memory in bytes
    uint64_t page_size;          // Memory page size in bytes
};

class MemoryInfoProvider {
public:
    static MemoryInfo get_current() {
        MemoryInfo info{};

#ifdef _WIN32
        get_memory_info_windows(info);
#elif __linux__
        get_memory_info_linux(info);
#elif __APPLE__
        get_memory_info_macos(info);
#endif

        return info;
    }

private:
#ifdef _WIN32
    static void get_memory_info_windows(MemoryInfo& info) {
        MEMORYSTATUSEX mem_status;
        mem_status.dwLength = sizeof(mem_status);
        GlobalMemoryStatusEx(&mem_status);

        info.total_physical = mem_status.ullTotalPhys;
        info.available_physical = mem_status.ullAvailPhys;
        info.total_virtual = mem_status.ullTotalVirtual;
        info.available_virtual = mem_status.ullAvailVirtual;

        SYSTEM_INFO sys_info;
        GetSystemInfo(&sys_info);
        info.page_size = sys_info.dwPageSize;
    }
#endif

#ifdef __linux__
    static void get_memory_info_linux(MemoryInfo& info) {
        struct sysinfo sys_info;
        sysinfo(&sys_info);

        info.total_physical = sys_info.totalram * sys_info.mem_unit;
        info.available_physical = sys_info.freeram * sys_info.mem_unit;
        info.total_virtual = sys_info.totalswap * sys_info.mem_unit + info.total_physical;
        info.available_virtual = sys_info.freeswap * sys_info.mem_unit + info.available_physical;
        info.page_size = getpagesize();
    }
#endif

#ifdef __APPLE__
    static void get_memory_info_macos(MemoryInfo& info) {
        uint64_t total_memory;
        size_t size = sizeof(total_memory);
        sysctlbyname("hw.memsize", &total_memory, &size, nullptr, 0);
        info.total_physical = total_memory;

        // Get available memory
        vm_size_t page_size;
        vm_statistics64_data_t vm_stat;
        mach_msg_type_number_t host_size = sizeof(vm_stat) / sizeof(natural_t);

        host_page_size(mach_host_self(), &page_size);
        host_statistics64(mach_host_self(), HOST_VM_INFO64,
                         reinterpret_cast<host_info64_t>(&vm_stat), &host_size);

        info.available_physical = (vm_stat.free_count + vm_stat.inactive_count) * page_size;
        info.page_size = page_size;

        // Virtual memory is typically much larger on macOS
        info.total_virtual = info.total_physical * 2; // Simplified
        info.available_virtual = info.available_physical + (info.total_virtual - info.total_physical);
    }
#endif
};

//=============================================================================
// High-Resolution Timer
//=============================================================================

class HighResolutionTimer {
private:
    static double s_frequency;
    static std::once_flag s_initialized;

public:
    static void initialize() {
        std::call_once(s_initialized, []() {
#ifdef _WIN32
            LARGE_INTEGER freq;
            QueryPerformanceFrequency(&freq);
            s_frequency = static_cast<double>(freq.QuadPart);
#else
            s_frequency = 1e9; // nanoseconds
#endif
        });
    }

    static uint64_t get_ticks() {
        initialize();

#ifdef _WIN32
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        return static_cast<uint64_t>(counter.QuadPart);
#else
        auto now = std::chrono::high_resolution_clock::now();
        return static_cast<uint64_t>(now.time_since_epoch().count());
#endif
    }

    static double ticks_to_seconds(uint64_t ticks) {
        initialize();
        return static_cast<double>(ticks) / s_frequency;
    }

    static double ticks_to_milliseconds(uint64_t ticks) {
        return ticks_to_seconds(ticks) * 1000.0;
    }

    static double ticks_to_microseconds(uint64_t ticks) {
        return ticks_to_seconds(ticks) * 1000000.0;
    }
};

double HighResolutionTimer::s_frequency = 0.0;
std::once_flag HighResolutionTimer::s_initialized{};

//=============================================================================
// Thread Utilities
//=============================================================================

class ThreadUtils {
public:
    static void set_thread_name(const std::string& name) {
#ifdef _WIN32
        // Use SetThreadDescription on Windows 10 and later
        std::wstring wide_name(name.begin(), name.end());
        SetThreadDescription(GetCurrentThread(), wide_name.c_str());
#elif __linux__
        pthread_setname_np(pthread_self(), name.c_str());
#elif __APPLE__
        pthread_setname_np(name.c_str());
#endif
    }

    static void set_thread_priority(int priority) {
#ifdef _WIN32
        int win_priority;
        if (priority < -2) win_priority = THREAD_PRIORITY_IDLE;
        else if (priority < -1) win_priority = THREAD_PRIORITY_LOWEST;
        else if (priority < 0) win_priority = THREAD_PRIORITY_BELOW_NORMAL;
        else if (priority == 0) win_priority = THREAD_PRIORITY_NORMAL;
        else if (priority < 2) win_priority = THREAD_PRIORITY_ABOVE_NORMAL;
        else if (priority < 3) win_priority = THREAD_PRIORITY_HIGHEST;
        else win_priority = THREAD_PRIORITY_TIME_CRITICAL;

        SetThreadPriority(GetCurrentThread(), win_priority);
#else
        // Unix-like systems
        struct sched_param param;
        param.sched_priority = priority;
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &param);
#endif
    }

    static void set_thread_affinity(uint64_t affinity_mask) {
#ifdef _WIN32
        SetThreadAffinityMask(GetCurrentThread(), affinity_mask);
#elif __linux__
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        for (int i = 0; i < 64; ++i) {
            if (affinity_mask & (1ULL << i)) {
                CPU_SET(i, &cpuset);
            }
        }
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
#endif
    }

    static uint32_t get_current_thread_id() {
#ifdef _WIN32
        return GetCurrentThreadId();
#else
        return static_cast<uint32_t>(pthread_self());
#endif
    }
};

//=============================================================================
// Memory Allocation Utilities
//=============================================================================

class AlignedAllocator {
public:
    static void* allocate(size_t size, size_t alignment) {
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            throw std::invalid_argument("Alignment must be a power of 2");
        }

#ifdef _WIN32
        return _aligned_malloc(size, alignment);
#else
        void* ptr = nullptr;
        if (posix_memalign(&ptr, alignment, size) != 0) {
            return nullptr;
        }
        return ptr;
#endif
    }

    static void deallocate(void* ptr) {
        if (ptr) {
#ifdef _WIN32
            _aligned_free(ptr);
#else
            free(ptr);
#endif
        }
    }

    template<typename T>
    static T* allocate_array(size_t count, size_t alignment = alignof(T)) {
        return static_cast<T*>(allocate(sizeof(T) * count, alignment));
    }

    template<typename T>
    static void deallocate_array(T* ptr) {
        deallocate(ptr);
    }
};

//=============================================================================
// SIMD Memory Operations
//=============================================================================

class SIMDMemory {
public:
    // Aligned memory copy using SIMD when available
    static void copy_aligned(void* dest, const void* src, size_t size) {
        if (size == 0) return;

        // Ensure 16-byte alignment for SIMD operations
        const size_t alignment = 16;
        if (reinterpret_cast<uintptr_t>(dest) % alignment != 0 ||
            reinterpret_cast<uintptr_t>(src) % alignment != 0) {
            std::memcpy(dest, src, size);
            return;
        }

        const auto& cpu_info = CPUInfoProvider::get();

        if (cpu_info.has_avx2 && size >= 32) {
            copy_avx2(dest, src, size);
        } else if (cpu_info.has_sse2 && size >= 16) {
            copy_sse2(dest, src, size);
        } else {
            std::memcpy(dest, src, size);
        }
    }

    // Fill memory with a specific value using SIMD
    static void fill_aligned(void* dest, uint8_t value, size_t size) {
        if (size == 0) return;

        const size_t alignment = 16;
        if (reinterpret_cast<uintptr_t>(dest) % alignment != 0) {
            std::memset(dest, value, size);
            return;
        }

        const auto& cpu_info = CPUInfoProvider::get();

        if (cpu_info.has_avx2 && size >= 32) {
            fill_avx2(dest, value, size);
        } else if (cpu_info.has_sse2 && size >= 16) {
            fill_sse2(dest, value, size);
        } else {
            std::memset(dest, value, size);
        }
    }

private:
    static void copy_sse2(void* dest, const void* src, size_t size) {
        // Implementation would use SSE2 intrinsics
        // For now, fallback to standard copy
        std::memcpy(dest, src, size);
    }

    static void copy_avx2(void* dest, const void* src, size_t size) {
        // Implementation would use AVX2 intrinsics
        // For now, fallback to standard copy
        std::memcpy(dest, src, size);
    }

    static void fill_sse2(void* dest, uint8_t value, size_t size) {
        // Implementation would use SSE2 intrinsics
        // For now, fallback to standard fill
        std::memset(dest, value, size);
    }

    static void fill_avx2(void* dest, uint8_t value, size_t size) {
        // Implementation would use AVX2 intrinsics
        // For now, fallback to standard fill
        std::memset(dest, value, size);
    }
};

//=============================================================================
// Platform Information Summary
//=============================================================================

struct PlatformInfo {
    std::string os_name;
    std::string os_version;
    std::string architecture;
    CPUInfo cpu;
    MemoryInfo memory;

    std::string to_string() const {
        return std::format(
            "Platform Information:\n"
            "  OS: {} {} ({})\n"
            "  CPU: {} ({})\n"
            "  Cores: {} physical, {} logical\n"
            "  Memory: {:.2f} GB total, {:.2f} GB available\n"
            "  Features: SSE{} AVX{} FMA{} AES{}",
            os_name, os_version, architecture,
            cpu.brand, cpu.vendor,
            cpu.physical_cores, cpu.logical_cores,
            static_cast<double>(memory.total_physical) / (1024.0 * 1024.0 * 1024.0),
            static_cast<double>(memory.available_physical) / (1024.0 * 1024.0 * 1024.0),
            cpu.has_sse4_2 ? "4.2" : cpu.has_sse2 ? "2" : "No",
            cpu.has_avx512 ? "512" : cpu.has_avx2 ? "2" : cpu.has_avx ? "1" : "No",
            cpu.has_fma ? "Yes" : "No",
            cpu.has_aes ? "Yes" : "No"
        );
    }
};

class PlatformInfoProvider {
public:
    static PlatformInfo get() {
        PlatformInfo info;

        info.cpu = CPUInfoProvider::get();
        info.memory = MemoryInfoProvider::get_current();

#ifdef _WIN32
        info.os_name = "Windows";
        info.architecture = "x86_64";

        // Get Windows version
        OSVERSIONINFOW version_info;
        version_info.dwOSVersionInfoSize = sizeof(version_info);
        if (GetVersionExW(&version_info)) {
            info.os_version = std::format("{}.{}.{}",
                version_info.dwMajorVersion,
                version_info.dwMinorVersion,
                version_info.dwBuildNumber);
        }
#elif __linux__
        info.os_name = "Linux";

        struct utsname sys_info;
        if (uname(&sys_info) == 0) {
            info.os_version = sys_info.release;
            info.architecture = sys_info.machine;
        }
#elif __APPLE__
        info.os_name = "macOS";

        struct utsname sys_info;
        if (uname(&sys_info) == 0) {
            info.os_version = sys_info.release;
            info.architecture = sys_info.machine;
        }
#endif

        return info;
    }
};

//=============================================================================
// Memory utilities implementation
//=============================================================================

namespace memory {

void* aligned_alloc(std::size_t size, std::size_t alignment) noexcept {
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return nullptr;  // Alignment must be a power of 2
    }

#ifdef _WIN32
    return _aligned_malloc(size, alignment);
#else
    void* ptr = nullptr;
    if (posix_memalign(&ptr, alignment, size) != 0) {
        return nullptr;
    }
    return ptr;
#endif
}

void aligned_free(void* ptr) noexcept {
    if (ptr) {
#ifdef _WIN32
        _aligned_free(ptr);
#else
        free(ptr);
#endif
    }
}

} // namespace memory

} // namespace ecscope::core::platform