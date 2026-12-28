// A tour of what the engine does today: entity IDs, errors, time, messages and
// the registry. It uses the global registry, which is destroyed when the
// program ends.

#include <ecscope/core/log.hpp>
#include <ecscope/core/result.hpp>
#include <ecscope/core/time.hpp>
#include <ecscope/core/types.hpp>
#include <ecscope/ecs/components/transform.hpp>
#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <chrono>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using namespace ecscope::core;
using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;
using ecscope::ecs::components::Transform;
using ecscope::ecs::components::Vec2;
namespace filters = ecscope::ecs::filters;

struct Velocity {
    Vec2 per_second;
};

void show_ids() {
    LOG_INFO("=== Entity IDs ===");
    Registry registry;
    const Entity first = registry.create_entity();
    const Entity second = registry.create_entity();
    LOG_INFO("Two entities: {} and {}", first, second);
    registry.destroy_entity(first);
    LOG_INFO("The first one is destroyed and a new one uses its index: {}", registry.create_entity());
    LOG_INFO("The old ID is {}", registry.is_valid(first) ? "still valid" : "not valid any more");
}

CoreResult<f64> divide(f64 dividend, f64 divisor) {
    if (divisor == 0.0) return CoreResult<f64>::Err(CoreError::InvalidArgument);
    return CoreResult<f64>::Ok(dividend / divisor);
}

void show_errors() {
    LOG_INFO("=== Errors ===");
    for (const f64 divisor : {2.0, 0.0}) {
        const CoreResult<f64> result = divide(10.0, divisor);
        if (result.is_ok()) {
            LOG_INFO("10 / {} = {}", divisor, result.unwrap());
        } else {
            LOG_WARN("10 / {} is an error: {}", divisor, to_string(result.unwrap_err()));
        }
    }
}

void show_time() {
    LOG_INFO("=== Time between frames ===");
    DeltaTime frame;
    for (int i = 1; i <= 3; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        frame.update();
        LOG_INFO("Frame {}: {:.2f} ms", i, frame.raw_delta_milliseconds());
    }
}

void show_messages() {
    LOG_INFO("=== Messages ===");
    LOG_DEBUG("Below the level of the logger, so it is not written");
    LOG_INFO("Information");
    LOG_WARN("Warning");
    LOG_ERROR("Error");
}

void show_registry() {
    constexpr usize entity_count = 10'000;
    LOG_INFO("=== Registry ===");
    Registry& registry = ecscope::ecs::get_registry();

    // Always the same numbers, so that two runs can be compared.
    std::mt19937 random(1);
    std::uniform_real_distribution<f32> coordinate(-1000.0f, 1000.0f);

    Timer timer;
    std::vector<Entity> entities;
    entities.reserve(entity_count);
    for (usize i = 0; i < entity_count; ++i) {
        entities.push_back(registry.create_entity(Transform(Vec2(coordinate(random), coordinate(random)))));
    }
    LOG_INFO("{} entities created in {:.2f} ms", registry.active_entities(), timer.elapsed_milliseconds());
    LOG_INFO("{} entities have a Transform", registry.get_entities_with<Transform>().size());

    constexpr usize lookups = 1000;
    usize found = 0;
    std::uniform_int_distribution<usize> index(0, entity_count - 1);
    timer.restart();
    for (usize i = 0; i < lookups; ++i) {
        if (Transform* transform = registry.get_component<Transform>(entities[index(random)])) {
            transform->translate(Vec2(0.01f, 0.01f));
            ++found;
        }
    }
    LOG_INFO("{} of {} components found in {:.2f} ms", found, lookups, timer.elapsed_milliseconds());

    usize rotated = 0;
    timer.restart();
    registry.for_each<Transform>([&rotated](Entity, Transform& transform) {
        transform.rotate(0.001f);
        ++rotated;
    });
    LOG_INFO("{} entities rotated in {:.2f} ms", rotated, timer.elapsed_milliseconds());

    // Each one moves to the archetype of the entities with both components.
    usize added = 0;
    timer.restart();
    for (usize i = 0; i < 2000; ++i) {
        if (registry.add_component(entities[i], Velocity{Vec2(coordinate(random), coordinate(random))})) ++added;
    }
    LOG_INFO("{} entities given a Velocity in {:.2f} ms", added, timer.elapsed_milliseconds());

    usize moved = 0;
    registry.for_each<Transform, Velocity>([&moved](Entity, Transform& transform, const Velocity& velocity) {
        transform.translate(velocity.per_second * 0.016f);
        ++moved;
    });
    LOG_INFO("{} entities moved", moved);

    usize removed = 0;
    for (usize i = 0; i < 500; ++i) {
        if (registry.remove_component<Velocity>(entities[i])) ++removed;
    }
    LOG_INFO("{} entities without their Velocity again", removed);
    LOG_INFO("A query finds {} entities that do not move", Query<Transform, filters::NOT<Velocity>>(registry).count());

    try {
        registry.for_each<Velocity>([&registry](Entity entity, Velocity&) { registry.destroy_entity(entity); });
    } catch (const std::logic_error& error) {
        LOG_WARN("{}", error.what());
    }

    usize destroyed = 0;
    timer.restart();
    for (usize i = 0; i < 1000; ++i) {
        if (registry.destroy_entity(entities[i])) ++destroyed;
    }
    LOG_INFO("{} entities destroyed in {:.2f} ms", destroyed, timer.elapsed_milliseconds());

    LOG_INFO("{} entities are left", registry.active_entities());
    for (const auto& [signature, count] : registry.get_archetype_stats()) {
        LOG_INFO("Archetype with {} component{}: {} entities", signature.count(), signature.count() == 1 ? "" : "s",
                 count);
    }
    LOG_INFO("{}", registry.generate_memory_report());
}

}  // namespace

int main() {
    LOG_INFO("ECScope {}", ECSCOPE_VERSION);
    show_ids();
    show_errors();
    show_time();
    show_messages();
    show_registry();
}
