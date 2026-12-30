#include <ecscope/graphics/camera.hpp>

#include "detail/rotation.hpp"

namespace ecscope::graphics {

namespace {

Vec2 center_of(Size window) { return {static_cast<f32>(window.width) / 2.0f, static_cast<f32>(window.height) / 2.0f}; }

}  // namespace

Vec2 Camera2D::world_to_screen(Vec2 place, Size window) const {
    const Vec2 from_center = detail::Rotation(rotation).undo(place - position) * zoom;
    const Vec2 center = center_of(window);
    return {center.x + from_center.x, center.y - from_center.y};
}

Vec2 Camera2D::screen_to_world(Vec2 place, Size window) const {
    const Vec2 center = center_of(window);
    const Vec2 from_center{place.x - center.x, center.y - place.y};
    return position + detail::Rotation(rotation).apply(from_center / zoom);
}

}  // namespace ecscope::graphics
