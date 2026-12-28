#include <ecscope/ecs/system.hpp>

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;
using ecscope::ecs::System;
using ecscope::ecs::SystemContext;
using ecscope::ecs::SystemPhase;

struct Position {
    float x;
};
struct Velocity {
    float x;
};

class Movement final : public System {
public:
    Movement()
        : System("Movement") {}
    void update(const SystemContext& context) override {
        const auto seconds = static_cast<float>(context.delta_time());
        context.registry().for_each<Position, Velocity>(
            [seconds](Entity, Position& position, const Velocity& velocity) { position.x += velocity.x * seconds; });
    }
};

// The manager does not initialize the systems. This is how a program can run
// one by itself.
TEST(System, RunsFromTheMomentItIsInitialized) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{0}, Velocity{4});
    const SystemContext frame(&registry, nullptr, nullptr, nullptr, 0.5, 0.5, 1, SystemPhase::Update);
    Movement movement;

    movement.execute_internal(frame);
    EXPECT_EQ(registry.get_component<Position>(entity)->x, 0);

    ASSERT_TRUE(movement.initialize(frame));
    movement.execute_internal(frame);
    movement.execute_internal(frame);
    EXPECT_EQ(registry.get_component<Position>(entity)->x, 4);

    movement.set_enabled(false);
    movement.execute_internal(frame);
    EXPECT_EQ(registry.get_component<Position>(entity)->x, 4);
    EXPECT_EQ(movement.statistics().total_executions, 2u);
    EXPECT_EQ(movement.statistics().total_skipped, 2u);

    movement.shutdown(frame);
    EXPECT_FALSE(movement.is_initialized());
}

}  // namespace
