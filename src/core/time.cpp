#include "time.hpp"

namespace ecscope::core {

DeltaTime& delta_time() noexcept {
    static DeltaTime instance;
    return instance;
}

} // namespace ecscope::core