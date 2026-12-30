#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/camera.hpp>
#include <ecscope/graphics/color.hpp>
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/error.hpp>
#include <ecscope/graphics/sprite.hpp>

#include <memory>

namespace ecscope::graphics {

// What there has been between begin_camera() and end_camera().
struct CameraStats {
    u32 submitted{0};   // rectangles, sprites, circles and lines that were asked for
    u32 drawn{0};       // those that reach the graphics card, because the camera sees them
    u32 draw_calls{0};  // one for each batch
};

// Draws rectangles, sprites, circles and lines, many in each call to OpenGL.
//
// What has a larger z_order is in front. With the same one, it is what was
// asked for later. In that order, those that follow one another with the same
// texture are a batch, which is drawn at once. What has no texture goes in the
// batch of its neighbors.
class Renderer2D {
public:
    static GraphicsResult<std::shared_ptr<Renderer2D>> create(std::shared_ptr<Device> device);
    ~Renderer2D();
    Renderer2D(const Renderer2D&) = delete;
    Renderer2D& operator=(const Renderer2D&) = delete;

    // Everything is asked for between these two, and nothing is drawn until the
    // second one. A frame can have several cameras, each one over the previous.
    void begin_camera(const Camera2D& camera);
    CameraStats end_camera();

    // The places and the sizes are those of the world, and the angles are in
    // radians, counter-clockwise.
    void draw_rectangle(Vec2 center, Vec2 size, Color color, f32 rotation = 0.0f, f32 z_order = 0.0f);
    void draw_sprite(const Transform& transform, const Sprite& sprite);
    void draw_circle(Vec2 center, f32 radius, Color color, f32 z_order = 0.0f);
    // It is never thinner than a pixel.
    void draw_line(Vec2 from, Vec2 to, Color color, f32 thickness = 0.0f, f32 z_order = 0.0f);

private:
    struct Impl;
    explicit Renderer2D(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace ecscope::graphics
