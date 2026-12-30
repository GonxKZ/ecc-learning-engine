#pragma once

#include <ecscope/ecs/registry.hpp>
#include <ecscope/graphics/camera.hpp>
#include <ecscope/graphics/renderer2d.hpp>

#include <optional>

namespace ecscope::graphics {

// Of the entities that have an active Camera2D, the one with the lowest index.
std::optional<Camera2D> first_active_camera(const ecs::Registry& registry);

// Draws the entities that have a Transform and a Sprite. It goes between
// Renderer2D::begin_camera() and end_camera(), as any other drawing. Of two
// entities with the same z_order, the one with the higher index is in front.
void render_entities(Renderer2D& renderer, const ecs::Registry& registry);

}  // namespace ecscope::graphics
