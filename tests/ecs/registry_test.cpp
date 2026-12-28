#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <memory_resource>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::AllocatorConfig;
using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

struct Position {
    float x;
    float y;
    bool operator==(const Position&) const = default;
};

struct Health {
    int points;
};

struct Name {
    char text[16];
};

TEST(Registry, AnEntityHasTheComponentsItWasCreatedWith) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1, 2}, Health{30});

    ASSERT_TRUE(registry.has_component<Position>(entity));
    ASSERT_TRUE(registry.has_component<Health>(entity));
    EXPECT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 30);
    EXPECT_FALSE(registry.has_component<Name>(entity));
    EXPECT_EQ(registry.get_component<Name>(entity), nullptr);
}

TEST(Registry, AComponentCanBeChangedThroughItsPointer) {
    Registry registry;
    const Entity first = registry.create_entity(Health{10});
    const Entity second = registry.create_entity(Health{20});

    registry.get_component<Health>(first)->points = 5;

    EXPECT_EQ(registry.get_component<Health>(first)->points, 5);
    EXPECT_EQ(registry.get_component<Health>(second)->points, 20);
}

TEST(Registry, ADestroyedEntityIsGone) {
    Registry registry;
    const Entity entity = registry.create_entity(Health{10});

    EXPECT_TRUE(registry.is_valid(entity));
    EXPECT_TRUE(registry.destroy_entity(entity));

    EXPECT_FALSE(registry.is_valid(entity));
    EXPECT_EQ(registry.get_component<Health>(entity), nullptr);
    EXPECT_FALSE(registry.destroy_entity(entity));
    EXPECT_EQ(registry.active_entities(), 0u);
    EXPECT_EQ(registry.total_entities_created(), 1u);
}

// The registry fills the gap that an entity leaves with the last one. A map
// with the same entities says what each of them has to keep.
TEST(Registry, DestroyingEntitiesDoesNotChangeTheOthers) {
    constexpr unsigned seed = 20250917;
    SCOPED_TRACE("seed " + std::to_string(seed));
    std::mt19937 random(seed);
    Registry registry;
    std::map<Entity, Position> expected;

    for (int step = 0; step < 1000; ++step) {
        if (expected.empty() || random() % 5 < 3) {
            const auto x = static_cast<float>(step);
            expected[registry.create_entity(Position{x, -x}, Health{step})] = Position{x, -x};
        } else {
            const auto victim = std::next(expected.begin(), static_cast<std::ptrdiff_t>(random() % expected.size()));
            ASSERT_TRUE(registry.destroy_entity(victim->first));
            expected.erase(victim);
        }
    }

    EXPECT_EQ(registry.active_entities(), expected.size());
    for (const auto& [entity, position] : expected) {
        const Position* found = registry.get_component<Position>(entity);
        ASSERT_NE(found, nullptr) << entity;
        EXPECT_EQ(*found, position) << entity;
        EXPECT_EQ(registry.get_component<Health>(entity)->points, static_cast<int>(position.x)) << entity;
    }
}

TEST(Registry, ForEachVisitsOnceEveryEntityWithThoseComponents) {
    Registry registry;
    const Entity both = registry.create_entity(Position{1, 0}, Health{10});
    const Entity only_position = registry.create_entity(Position{2, 0});
    registry.create_entity(Health{30});

    std::vector<Entity> visited;
    registry.for_each<Position>([&visited](Entity entity, Position& position) {
        visited.push_back(entity);
        position.y = position.x * 10;
    });
    std::sort(visited.begin(), visited.end());
    EXPECT_EQ(visited, (std::vector<Entity>{both, only_position}));
    EXPECT_EQ(*registry.get_component<Position>(both), (Position{1, 10}));
    EXPECT_EQ(*registry.get_component<Position>(only_position), (Position{2, 20}));

    visited.clear();
    registry.for_each<Position, Health>([&visited](Entity entity, const Position& position, const Health& health) {
        visited.push_back(entity);
        EXPECT_EQ(position.x, 1);
        EXPECT_EQ(health.points, 10);
    });
    EXPECT_EQ(visited, std::vector<Entity>{both});
    EXPECT_EQ((registry.get_entities_with<Position, Health>()), std::vector<Entity>{both});
}

TEST(Registry, EntitiesWithTheSameComponentsShareAnArchetype) {
    Registry registry;
    registry.create_entity(Position{}, Health{});
    registry.create_entity(Health{}, Position{});
    registry.create_entity(Position{});

    EXPECT_EQ(registry.archetype_count(), 2u);
    std::map<std::size_t, std::size_t> entities_by_component_count;
    for (const auto& [signature, count] : registry.get_archetype_stats()) {
        entities_by_component_count[signature.count()] = count;
    }
    EXPECT_EQ(entities_by_component_count, (std::map<std::size_t, std::size_t>{{1, 1}, {2, 2}}));
}

TEST(Registry, ClearRemovesTheEntitiesAndItCanBeUsedAgain) {
    Registry registry;
    const Entity old = registry.create_entity(Health{10});

    registry.clear();
    EXPECT_EQ(registry.active_entities(), 0u);
    EXPECT_FALSE(registry.is_valid(old));

    const Entity entity = registry.create_entity(Health{20});
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 20);
}

// Counts what is asked of it and passes it on to new and delete.
class CountingResource final : public std::pmr::memory_resource {
public:
    int allocations = 0;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++allocations;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }
    void do_deallocate(void* pointer, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(pointer, bytes, alignment);
    }
    bool do_is_equal(const memory_resource& other) const noexcept override { return this == &other; }
};

int allocations_of_a_registry(bool enable_pmr_containers) {
    CountingResource resource;
    std::pmr::memory_resource* previous = std::pmr::set_default_resource(&resource);
    {
        AllocatorConfig config;
        config.enable_pmr_containers = enable_pmr_containers;
        Registry registry(config, "test");
        registry.create_entity(Health{10});
    }
    std::pmr::set_default_resource(previous);
    return resource.allocations;
}

TEST(Registry, ItsContainersUseTheDefaultMemoryResourceOnlyIfAsked) {
    EXPECT_GT(allocations_of_a_registry(true), 0);
    EXPECT_EQ(allocations_of_a_registry(false), 0);
}

TEST(Registry, HasTheNameItWasGiven) {
    const Registry registry(AllocatorConfig(), "Level 1");
    EXPECT_EQ(registry.name(), "Level 1");
}

}  // namespace
