#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/color.hpp>
#include <ecscope/graphics/error.hpp>
#include <ecscope/graphics/size.hpp>

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

namespace ecscope::graphics {

struct Image {
    Size size;
    std::vector<Color> pixels;  // row by row, starting with the one at the top

    const Color& at(u32 x, u32 y) const { return pixels[usize{y} * size.width + x]; }
    Color& at(u32 x, u32 y) { return pixels[usize{y} * size.width + x]; }
};

// Any kind of PNG is read with 8 bits per channel. One that is cut short or
// damaged, or that declares a size that its content does not have, is an error.
GraphicsResult<Image> decode_png(std::span<const std::byte> file);
GraphicsResult<Image> load_png(const std::filesystem::path& path);

GraphicsResult<void> save_png(const Image& image, const std::filesystem::path& path);

}  // namespace ecscope::graphics
