#include <ecscope/ecs/system.hpp>

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <cstddef>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;
using ecscope::ecs::System;
using ecscope::ecs::SystemContext;
using ecscope::ecs::SystemPhase;
using ecscope::ecs::filters::NOT;

struct Position {
    float x;
};
struct Velocity {
    float x;
};

// Between the marks is the example of docs/architecture/ECS_SYSTEM.md.
// [system]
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
// [/system]

// The manager does not initialize the systems. This is how a program can run
// one by itself.
TEST(System, RunsFromTheMomentItIsInitialized) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{0}, Velocity{4});
    const SystemContext frame(&registry, nullptr, nullptr, 0.5, 0.5, 1, SystemPhase::Update);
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

class Counter final : public System {
public:
    std::size_t moving = 0;
    std::size_t still = 0;

    Counter()
        : System("Counter") {}
    void update(const SystemContext& context) override {
        moving = context.create_dynamic_query("Moving").require<Velocity>().count();
        still = context.create_query<Position, NOT<Velocity>>("Still").count();
    }
};

TEST(System, FindsEntitiesWithTheQueriesOfItsContext) {
    Registry registry;
    for (int i = 0; i < 10; ++i) registry.create_entity(Position{0});
    for (int i = 0; i < 3; ++i) registry.create_entity(Position{0}, Velocity{1});
    const SystemContext frame(&registry, nullptr, nullptr, 0.5, 0.5, 1, SystemPhase::Update);
    Counter counter;

    ASSERT_TRUE(counter.initialize(frame));
    counter.execute_internal(frame);
    counter.shutdown(frame);

    EXPECT_EQ(counter.moving, 3u);
    EXPECT_EQ(counter.still, 10u);
}

}  // namespace
