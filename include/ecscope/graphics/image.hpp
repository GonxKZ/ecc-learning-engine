#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/color.hpp>
#include <ecscope/graphics/size.hpp>

#include <vector>

namespace ecscope::graphics {

struct Image {
    Size size;
    std::vector<Color> pixels;  // row by row, starting with the one at the top

    const Color& at(u32 x, u32 y) const { return pixels[usize{y} * size.width + x]; }
    Color& at(u32 x, u32 y) { return pixels[usize{y} * size.width + x]; }
};

}  // namespace ecscope::graphics
