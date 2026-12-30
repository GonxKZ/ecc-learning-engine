#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/graphics/camera.hpp>
#include <ecscope/graphics/color.hpp>
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/size.hpp>

namespace ecscope::graphics {

// A part of a texture, which goes from 0, 0 in its upper left corner to 1, 1.
struct UVRect {
    f32 u{0.0f};
    f32 v{0.0f};
    f32 width{1.0f};
    f32 height{1.0f};

    // The same, in pixels of the image that the texture was created with.
    static constexpr UVRect from_pixels(u32 x, u32 y, u32 width, u32 height, Size texture) {
        const auto texture_width = static_cast<f32>(texture.width);
        const auto texture_height = static_cast<f32>(texture.height);
        return {.u = static_cast<f32>(x) / texture_width,
                .v = static_cast<f32>(y) / texture_height,
                .width = static_cast<f32>(width) / texture_width,
                .height = static_cast<f32>(height) / texture_height};
    }
};

// What an entity looks like. It is seen where its Transform says.
struct Sprite {
    TextureHandle texture{};  // without one it is a rectangle of a single color
    Vec2 size{1.0f, 1.0f};    // in units of the world, before the scale of the Transform
    UVRect uv_rect{};
    Color color_modulation{Color::white()};  // multiplies the colors of the texture
    f32 z_order{0.0f};                       // the largest is in front
    // What part of it is at the position of the Transform, and does not move
    // when it turns: 0, 0 is its lower left corner and 1, 1 the upper right one.
    Vec2 pivot{0.5f, 0.5f};
    bool flip_horizontal{false};
    bool flip_vertical{false};
    bool visible{true};
};
static_assert(ecs::Component<Sprite>);

}  // namespace ecscope::graphics
