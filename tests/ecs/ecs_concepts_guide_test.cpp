// The code of docs/guides/ECS_CONCEPTS_GUIDE.md. What is between two marks is in
// the guide as it is here, and the tests check what the guide says about it.

#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;
namespace filters = ecscope::ecs::filters;

namespace inheritance {

// [inheritance]
class GameObject {
public:
    virtual ~GameObject() = default;
    virtual void update(float seconds) = 0;
    virtual void render() const = 0;  // What does an object that is not seen do here?
};

class Car : public GameObject {
    float x_ = 0;

public:
    void update(float seconds) override { x_ += 20 * seconds; }  // And a parked car?
    void render() const override {}
};
// [/inheritance]

static_assert(!std::is_abstract_v<Car>);

}  // namespace inheritance

// [components]
struct Position {
    float x, y;
};
struct Velocity {
    float x, y;  // For each second
};
struct Health {
    int current, maximum;
    bool is_alive() const { return current > 0; }
};
struct Player {};  // Without data, only to tell some entities from the others
// [/components]

// [move]
void move(Registry& registry, float seconds) {
    registry.for_each<Position, Velocity>([seconds](Entity, Position& position, const Velocity& velocity) {
        position.x += velocity.x * seconds;
        position.y += velocity.y * seconds;
    });
}
// [/move]

// [steer]
struct Joystick {
    float x, y;  // From -1 to 1
};

void steer(Registry& registry) {
    registry.for_each<Joystick, Velocity>(
        [](Entity, const Joystick& joystick, Velocity& velocity) { velocity = {joystick.x * 100, joystick.y * 100}; });
}
// [/steer]

// [collisions]
struct Circle {
    float radius;
};

// The pairs of circles that touch, if one of the two moves
std::vector<std::pair<Entity, Entity>> find_collisions(const Registry& registry) {
    std::vector<std::pair<Entity, Entity>> collisions;
    registry.for_each<Position, Circle, Velocity>(
        [&](Entity entity, const Position& position, const Circle& circle, const Velocity&) {
            registry.for_each<Position, Circle>(
                [&](Entity other, const Position& other_position, const Circle& other_circle) {
                    if (other == entity) return;
                    // Two that move find each other. This keeps the pair only once.
                    if (other < entity && registry.has_component<Velocity>(other)) return;

                    const float x = other_position.x - position.x;
                    const float y = other_position.y - position.y;
                    const float reach = circle.radius + other_circle.radius;
                    if (x * x + y * y < reach * reach) collisions.emplace_back(entity, other);
                });
        });
    return collisions;
}
// [/collisions]

// [children]
struct Parent {
    Entity entity;
};
struct Offset {
    float x, y;  // From the parent
};

void place_children(Registry& registry) {
    registry.for_each<Position, Parent, Offset>(
        [&registry](Entity, Position& position, const Parent& parent, const Offset& offset) {
            const Position* origin = registry.get_component<Position>(parent.entity);
            if (origin != nullptr) position = {origin->x + offset.x, origin->y + offset.y};
        });
}
// [/children]

// [damage]
struct Damage {
    int points;
};

void apply_damage(Registry& registry) {
    registry.for_each<Damage, Health>(
        [](Entity, const Damage& damage, Health& health) { health.current -= damage.points; });
    for (const Entity entity : registry.get_entities_with<Damage>()) registry.remove_component<Damage>(entity);
}
// [/damage]

// [remove_dead]
void remove_dead(Registry& registry) {
    std::vector<Entity> dead;
    registry.for_each<Health>([&dead](Entity entity, const Health& health) {
        if (!health.is_alive()) dead.push_back(entity);
    });
    for (const Entity entity : dead) registry.destroy_entity(entity);
}
// [/remove_dead]

// [frame]
void run_frame(Registry& registry, float seconds) {
    steer(registry);
    move(registry, seconds);
    place_children(registry);
    for (const auto& [entity, other] : find_collisions(registry)) {
        registry.add_component(entity, Damage{10});
        registry.add_component(other, Damage{10});
    }
    apply_damage(registry);
    remove_dead(registry);
}
// [/frame]

Position position_of(const Registry& registry, Entity entity) {
    const Position* position = registry.get_component<Position>(entity);
    return position != nullptr ? *position : Position{-1, -1};
}

TEST(EcsConceptsGuide, AnEntityTakesTheIndexOfAnother) {
    // [entities]
    Registry registry;
    const Entity player = registry.create_entity(Position{100, 100}, Health{100, 100}, Player{});
    const Entity bullet = registry.create_entity(Position{100, 100}, Velocity{500, 0});

    registry.destroy_entity(bullet);
    const Entity enemy = registry.create_entity(Position{300, 100}, Health{50, 50});

    const bool same_index = enemy.index == bullet.index;               // true
    const bool bullet_exists = registry.is_valid(bullet);              // false
    const Position* where = registry.get_component<Position>(bullet);  // null
    // [/entities]

    EXPECT_TRUE(same_index);
    EXPECT_FALSE(bullet_exists);
    EXPECT_EQ(where, nullptr);
    EXPECT_TRUE(registry.is_valid(player));
}

TEST(EcsConceptsGuide, AnEntityChangesItsComponents) {
    // [change]
    Registry registry;
    const Entity entity = registry.create_entity(Position{0, 0});

    registry.add_component(entity, Velocity{10, 0});   // Position and Velocity
    registry.add_component(entity, Health{100, 100});  // Position, Velocity and Health
    registry.add_component(entity, Health{80, 100});   // The same three, with less health
    registry.remove_component<Velocity>(entity);       // Position and Health
    // [/change]

    EXPECT_TRUE(registry.has_component<Position>(entity));
    EXPECT_FALSE(registry.has_component<Velocity>(entity));
    EXPECT_EQ(registry.get_component<Health>(entity)->current, 80);
    EXPECT_EQ(registry.archetype_count(), 4u);
}

TEST(EcsConceptsGuide, EachQueryFindsWhatTheGuideSays) {
    Registry registry;
    for (int i = 0; i < 100; ++i) registry.create_entity(Position{}, Velocity{});
    for (int i = 0; i < 50; ++i) registry.create_entity(Position{}, Health{});
    for (int i = 0; i < 10; ++i) registry.create_entity(Position{}, Velocity{}, Health{});

    // [queries]
    const Query<Position, Velocity> moving(registry);                  // They have both: 110
    const Query<Position, filters::NOT<Velocity>> still(registry);     // Only the first one: 50
    const Query<filters::ANY<Velocity, Health>> either(registry);      // One of them, or both: 160
    const Query<Velocity, filters::OPTIONAL<Health>> maybe(registry);  // The second may be missing: 110

    int without_health = 0;
    maybe.for_each([&without_health](Entity, Velocity*, const Health* health) {
        if (health == nullptr) ++without_health;  // 100 of them
    });
    // [/queries]

    EXPECT_EQ(moving.count(), 110u);
    EXPECT_EQ(still.count(), 50u);
    EXPECT_EQ(either.count(), 160u);
    EXPECT_EQ(maybe.count(), 110u);
    EXPECT_EQ(without_health, 100);
}

TEST(EcsConceptsGuide, OnlyTheEntitiesWithAVelocityMove) {
    Registry registry;
    const Entity moving = registry.create_entity(Position{1, 2}, Velocity{10, -20});
    const Entity still = registry.create_entity(Position{3, 4});

    move(registry, 0.5f);

    EXPECT_EQ(position_of(registry, moving).x, 6);
    EXPECT_EQ(position_of(registry, moving).y, -8);
    EXPECT_EQ(position_of(registry, still).x, 3);
    EXPECT_EQ(position_of(registry, still).y, 4);
}

TEST(EcsConceptsGuide, EachCollisionIsFoundOnce) {
    Registry registry;
    const Entity first = registry.create_entity(Position{0, 0}, Circle{1}, Velocity{});
    const Entity second = registry.create_entity(Position{1, 0}, Circle{1}, Velocity{});
    const Entity wall = registry.create_entity(Position{0, 1.5f}, Circle{1});
    registry.create_entity(Position{0, 2.5f}, Circle{1});             // Touches the wall, but none of them moves
    registry.create_entity(Position{100, 0}, Circle{1}, Velocity{});  // Touches nothing

    std::vector<std::pair<Entity, Entity>> collisions = find_collisions(registry);
    std::sort(collisions.begin(), collisions.end());
    EXPECT_EQ(collisions, (std::vector<std::pair<Entity, Entity>>{{first, second}, {first, wall}, {second, wall}}));
}

TEST(EcsConceptsGuide, AChildStaysNextToItsParent) {
    Registry registry;
    const Entity ship = registry.create_entity(Position{0, 0}, Velocity{60, 30});
    const Entity tower = registry.create_entity(Position{0, 0}, Parent{ship}, Offset{2, 1});

    for (int frame = 0; frame < 60; ++frame) {
        run_frame(registry, 1.0f / 60);
        ASSERT_NEAR(position_of(registry, tower).x - position_of(registry, ship).x, 2, 1e-4);
        ASSERT_NEAR(position_of(registry, tower).y - position_of(registry, ship).y, 1, 1e-4);
    }
    EXPECT_NEAR(position_of(registry, ship).x, 60, 1e-3);

    registry.destroy_entity(ship);
    run_frame(registry, 1.0f / 60);
    EXPECT_NEAR(position_of(registry, tower).x, 62, 1e-3);
}

TEST(EcsConceptsGuide, AFrameRunsTheSystemsInOrder) {
    Registry registry;
    const Entity ball =
        registry.create_entity(Position{0, 0}, Velocity{0, 0}, Joystick{1, 0}, Circle{1}, Health{15, 15});
    const Entity wall = registry.create_entity(Position{12, 0}, Circle{1}, Health{100, 100});

    run_frame(registry, 0.1f);  // The ball is at 10, and does not reach the wall.
    EXPECT_NEAR(position_of(registry, ball).x, 10, 1e-3);
    EXPECT_EQ(registry.get_component<Health>(ball)->current, 15);

    run_frame(registry, 0.01f);  // At 11 it does.
    EXPECT_EQ(registry.get_component<Health>(ball)->current, 5);
    EXPECT_EQ(registry.get_component<Health>(wall)->current, 90);
    EXPECT_FALSE(registry.has_component<Damage>(ball));

    run_frame(registry, 0.01f);
    EXPECT_FALSE(registry.is_valid(ball));
    EXPECT_EQ(registry.get_component<Health>(wall)->current, 80);
}

}  // namespace
