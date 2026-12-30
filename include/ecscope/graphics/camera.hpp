#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/ecs/components/transform.hpp>
#include <ecscope/graphics/size.hpp>

namespace ecscope::graphics {

using ecs::components::Transform;
using ecs::components::Vec2;

// From where the world is seen. In the world, x grows to the right and y
// upwards. In the window, places are pixels from its upper left corner, and y
// grows downwards.
//
// It can be a component of an entity.
struct Camera2D {
    Vec2 position{};     // what is in the middle of the window
    f32 zoom{1.0f};      // pixels for each unit of the world
    f32 rotation{0.0f};  // in radians, counter-clockwise
    bool active{true};   // see first_active_camera()

    // The size is that of Window::framebuffer_size().
    Vec2 world_to_screen(Vec2 place, Size window) const;
    Vec2 screen_to_world(Vec2 place, Size window) const;
};
static_assert(ecs::Component<Camera2D>);

}  // namespace ecscope::graphics
