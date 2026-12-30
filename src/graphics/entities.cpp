#include <ecscope/graphics/entities.hpp>

#include <algorithm>
#include <vector>

namespace ecscope::graphics {

std::optional<Camera2D> first_active_camera(const ecs::Registry& registry) {
    ecs::Entity first;
    std::optional<Camera2D> found;
    registry.for_each<Camera2D>([&](ecs::Entity entity, const Camera2D& camera) {
        if (!camera.active || (found && first < entity)) return;
        first = entity;
        found = camera;
    });
    return found;
}

void render_entities(Renderer2D& renderer, const ecs::Registry& registry) {
    struct Visible {
        ecs::Entity entity;
        const Transform* transform;
        const Sprite* sprite;
    };
    std::vector<Visible> entities;
    registry.for_each<Transform, Sprite>([&](ecs::Entity entity, const Transform& transform, const Sprite& sprite) {
        entities.push_back({.entity = entity, .transform = &transform, .sprite = &sprite});
    });
    // The registry moves them when others are created or destroyed. Without
    // this, two that overlap would sometimes change places.
    std::ranges::sort(entities, [](const Visible& a, const Visible& b) { return a.entity < b.entity; });
    for (const Visible& each : entities) renderer.draw_sprite(*each.transform, *each.sprite);
}

}  // namespace ecscope::graphics
