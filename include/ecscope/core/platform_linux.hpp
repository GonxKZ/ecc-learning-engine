#pragma once

/**
 * @file platform_linux.hpp
 * @brief Linux-specific platform implementations
 *
 * @author ECScope Educational ECS Framework
 * @date 2024
 */

namespace ecscope::core::platform {

// Linux-specific implementations
inline void linux_init() {
    // Linux-specific initialization
}

inline u64 get_cpu_frequency() {
    // Simplified implementation - return a default value
    return 2400000000ULL; // 2.4 GHz default
}

inline void set_thread_affinity(u32 core_id) {
    // Linux-specific thread affinity setting
    // Implementation would use pthread_setaffinity_np
}

inline void enable_high_precision_timing() {
    // Linux-specific high precision timing setup
}

} // namespace ecscope::core::platform