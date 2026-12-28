#include <ecscope/core/time.hpp>

namespace ecscope::core {

DeltaTime& delta_time() noexcept {
    static DeltaTime instance;
    return instance;
}

f64 get_time_seconds() noexcept {
    static const auto start = std::chrono::steady_clock::now();
    return Time::to_seconds(std::chrono::steady_clock::now() - start);
}

}  // namespace ecscope::core
