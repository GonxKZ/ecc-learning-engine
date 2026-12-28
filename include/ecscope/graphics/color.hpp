#pragma once

#include <ecscope/core/types.hpp>

namespace ecscope::graphics {

// Red, green, blue and opacity, from 0 to 255. The pixels of an image are
// stored like this too, so this layout cannot change.
struct Color {
    u8 r{0};
    u8 g{0};
    u8 b{0};
    u8 a{255};

    static constexpr Color black() noexcept { return {0, 0, 0}; }
    static constexpr Color white() noexcept { return {255, 255, 255}; }
    static constexpr Color red() noexcept { return {255, 0, 0}; }
    static constexpr Color green() noexcept { return {0, 255, 0}; }
    static constexpr Color blue() noexcept { return {0, 0, 255}; }

    friend constexpr bool operator==(const Color&, const Color&) = default;
};
static_assert(sizeof(Color) == 4);

}  // namespace ecscope::graphics
