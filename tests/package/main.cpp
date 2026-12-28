#include <ecscope/ecscope.hpp>

#include <iostream>

struct Position {
    float x;
    float y;
};

int main() {
    ecscope::core::get_logger().set_level(ecscope::core::LogLevel::Warn);

    ecscope::ecs::Registry registry;
    const ecscope::ecs::Entity entity = registry.create_entity(Position{3, 4});

    const Position* position = registry.get_component<Position>(entity);
    if (position == nullptr) return 1;
    std::cout << entity << " is at " << position->x << ", " << position->y << '\n';
}
