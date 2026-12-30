// The code of docs/architecture/ECS_SYSTEM.md. What is between two marks is in
// the page as it is here, and the tests check what the page says about it.

#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <memory_resource>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using ecscope::ecs::Archetype;
using ecscope::ecs::Component;
using ecscope::ecs::ComponentArray;
using ecscope::ecs::ComponentSignature;
using ecscope::ecs::DynamicQuery;
using ecscope::ecs::ECSMemoryStats;
using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;
namespace filters = ecscope::ecs::filters;

struct Position {
    float x, y;
};
struct Velocity {
    float x, y;
};
struct Frozen {};

// [component]
struct Body {
    float mass = 1;
    std::array<float, 2> force{};
};
struct Label {
    std::string text;
};

static_assert(Component<Body>);
static_assert(!Component<Label>);  // A copy of its bytes is not a copy of the text
static_assert(!Component<Body*>);
static_assert(!Component<const Body>);
// [/component]

TEST(EcsSystemPage, AnIndexIsUsedAgainWithAnotherGeneration) {
    // [generations]
    Registry registry;
    const Entity first = registry.create_entity();   // EntityID(0:1)
    const Entity second = registry.create_entity();  // EntityID(1:1)
    registry.destroy_entity(first);
    const Entity third = registry.create_entity();  // EntityID(0:2)
    // [/generations]

    EXPECT_EQ(std::format("{} {} {}", first, second, third), "EntityID(0:1) EntityID(1:1) EntityID(0:2)");
}

TEST(EcsSystemPage, APointerIsForNow) {
    // [pointers]
    Registry registry;
    const Entity entity = registry.create_entity(Position{1, 2});

    Position* position = registry.get_component<Position>(entity);
    position->x = 10;                                     // Correct
    registry.create_entity(Position{3, 4});               // The table may move
    position = registry.get_component<Position>(entity);  // So it has to be asked for again
    // [/pointers]

    EXPECT_EQ(position->x, 10);
}

TEST(EcsSystemPage, ALoopRejectsTheChanges) {
    Registry registry("World");
    const Entity entity = registry.create_entity(Position{1, 2});
    std::string message;

    // [rejected]
    try {
        registry.for_each<Position>([&registry](Entity visited, Position&) { registry.destroy_entity(visited); });
    } catch (const std::logic_error& error) {
        message = error.what();
    }
    // [/rejected]

    EXPECT_EQ(message, "Cannot destroy an entity while the registry 'World' is being iterated. Do it after the loop");
    EXPECT_TRUE(registry.is_valid(entity));
}

TEST(EcsSystemPage, TheRegistryAsksAResourceForItsMemory) {
    // [memory]
    std::pmr::monotonic_buffer_resource level_memory;
    Registry level("Level 1", &level_memory);
    for (int i = 0; i < 1000; ++i) level.create_entity(Position{}, Velocity{});

    const ECSMemoryStats stats = level.get_memory_statistics();
    // stats.component_bytes is 1000 * (sizeof(Position) + sizeof(Velocity)), and
    // stats.reserved_bytes is what the registry has asked level_memory for.
    // [/memory]

    EXPECT_EQ(stats.component_bytes, 16'000u);
    EXPECT_EQ(stats.reserved_bytes, level.memory_usage());
    EXPECT_GT(stats.reserved_bytes, stats.component_bytes);
}

// [tables]
std::string tables(const Registry& registry) {
    std::string text;
    const auto all = [](const ComponentSignature&) { return true; };
    registry.for_each_archetype(all, [&text](const Archetype& archetype) {
        text += std::format("{} entities\n", archetype.entity_count());
        for (const ComponentArray& array : archetype.component_arrays()) {
            text += std::format("  {}, {} bytes each\n", array.type().id, array.type().size);
        }
    });
    return text;
}
// [/tables]

TEST(EcsSystemPage, TheTablesCanBeLookedAt) {
    Registry registry;
    registry.create_entity(Position{});
    registry.create_entity(Position{}, Velocity{});
    registry.create_entity(Position{}, Velocity{});

    const std::string position = std::format("  {}, 8 bytes each\n", ecscope::ecs::component_id<Position>());
    const std::string velocity = std::format("  {}, 8 bytes each\n", ecscope::ecs::component_id<Velocity>());
    EXPECT_EQ(tables(registry), "1 entities\n" + position + "2 entities\n" + position + velocity);
}

class QueriesOfThePage : public testing::Test {
protected:
    QueriesOfThePage() {
        for (int i = 0; i < 100; ++i) registry.create_entity(Position{0, 0}, Velocity{1, 2});
        for (int i = 0; i < 10; ++i) registry.create_entity(Position{0, 0}, Velocity{1, 2}, Frozen{});
    }

    void expect_moved(float x, float y) {
        registry.for_each<Position>([&](Entity entity, const Position& position) {
            const bool frozen = registry.has_component<Frozen>(entity);
            EXPECT_EQ(position.x, frozen ? 0 : x);
            EXPECT_EQ(position.y, frozen ? 0 : y);
        });
    }

    Registry registry;
};

TEST_F(QueriesOfThePage, ForEach) {
    // [query]
    const Query<Position, Velocity, filters::NOT<Frozen>> moving(registry, "Moving");

    moving.for_each([](Entity, Position* position, const Velocity* velocity) {
        position->x += velocity->x;
        position->y += velocity->y;
    });
    // [/query]

    EXPECT_EQ(moving.count(), 100u);
    expect_moved(1, 2);
}

TEST_F(QueriesOfThePage, Chunks) {
    const Query<Position, Velocity, filters::NOT<Frozen>> moving(registry);

    // [chunks]
    moving.for_each_chunk([](const auto& chunk) {
        const auto [positions, velocities] = chunk.component_arrays;
        for (std::size_t i = 0; i < chunk.count; ++i) {
            positions[i].x += velocities[i].x;
            positions[i].y += velocities[i].y;
        }
    });
    // [/chunks]

    expect_moved(1, 2);
}

TEST_F(QueriesOfThePage, Iterator) {
    const Query<Position, Velocity, filters::NOT<Frozen>> moving(registry);

    // [iterator]
    for (auto it = moving.iter(); it.is_valid(); it.advance()) {
        const auto [position, velocity] = it.components();
        position->x += velocity->x;
        position->y += velocity->y;
    }
    // [/iterator]

    expect_moved(1, 2);
}

TEST_F(QueriesOfThePage, Dynamic) {
    // [dynamic]
    DynamicQuery moving(registry);
    moving.require<Position>().require<Velocity>().forbid<Frozen>();

    moving.for_each([](Entity, void** components) {
        auto* position = static_cast<Position*>(components[0]);
        const auto* velocity = static_cast<const Velocity*>(components[1]);
        position->x += velocity->x;
        position->y += velocity->y;
    });
    // [/dynamic]

    EXPECT_EQ(moving.count(), 100u);
    expect_moved(1, 2);
}

}  // namespace
