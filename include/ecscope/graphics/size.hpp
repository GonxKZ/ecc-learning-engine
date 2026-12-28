#pragma once

#include <ecscope/core/types.hpp>

namespace ecscope::graphics {

// In pixels.
struct Size {
    u32 width{0};
    u32 height{0};

    friend constexpr bool operator==(const Size&, const Size&) = default;
};

}  // namespace ecscope::graphics
