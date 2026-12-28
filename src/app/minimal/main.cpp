// The smallest program that uses the engine: three entities with a position and
// a velocity that move for one second.

#include <ecscope/core/log.hpp>
#include <ecscope/ecs/registry.hpp>

#include <format>
#include <iostream>

namespace {

struct Position {
    float x;
    float y;
};

struct Velocity {
    float x;
    float y;
};

}  // namespace

int main() {
    using ecscope::ecs::Entity;

    // The registry writes messages about its memory. Here only the result matters.
    ecscope::core::get_logger().set_level(ecscope::core::LogLevel::Warn);

    ecscope::ecs::Registry registry;
    registry.create_entity(Position{0, 0}, Velocity{1, 0});
    registry.create_entity(Position{0, 10}, Velocity{0, -2});
    registry.create_entity(Position{5, 5}, Velocity{0, 0});

    constexpr float step = 0.25f;  // seconds
    for (int i = 0; i < 4; ++i) {
        registry.for_each<Position, Velocity>([](Entity, Position& position, const Velocity& velocity) {
            position.x += velocity.x * step;
            position.y += velocity.y * step;
        });
    }

    std::cout << "After one second:\n";
    registry.for_each<Position>([](Entity entity, const Position& position) {
        std::cout << std::format("  {} is at ({}, {})\n", entity, position.x, position.y);
    });
}
