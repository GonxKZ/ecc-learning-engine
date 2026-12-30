#include <ecscope/ecs/registry.hpp>

#include <ecscope/ecs/query.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory_resource>
#include <new>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Archetype;
using ecscope::ecs::Component;
using ecscope::ecs::ComponentSignature;
using ecscope::ecs::ECSMemoryStats;
using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;

struct Position {
    float x;
    float y;
    bool operator==(const Position&) const = default;
};
struct Velocity {
    float x;
    float y;
    bool operator==(const Velocity&) const = default;
};
struct Health {
    int points;
};
struct Player {};

// Queries, systems and the tables themselves keep the address of the registry.
static_assert(!std::is_copy_constructible_v<Registry> && !std::is_copy_assignable_v<Registry>);
static_assert(!std::is_move_constructible_v<Registry> && !std::is_move_assignable_v<Registry>);

// A const type would have another ID, so its components would never be found.
static_assert(Component<Position> && !Component<const Position> && !Component<volatile Position>);

TEST(Registry, AnEntityHasTheComponentsItWasCreatedWith) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1, 2}, Health{30});

    ASSERT_TRUE(registry.has_component<Position>(entity));
    ASSERT_TRUE(registry.has_component<Health>(entity));
    EXPECT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 30);
    EXPECT_FALSE(registry.has_component<Velocity>(entity));
    EXPECT_EQ(registry.get_component<Velocity>(entity), nullptr);
}

TEST(Registry, AnEntityIsCreatedFromTemporariesVariablesAndConstants) {
    Registry registry;
    Position variable{1, 2};
    const Health constant{30};

    const Entity from_temporary = registry.create_entity(Position{1, 2});
    const Entity from_variable = registry.create_entity(variable);
    const Entity from_all = registry.create_entity(variable, constant, Velocity{3, 4});
    const Entity from_nothing = registry.create_entity();

    // They are copies.
    variable.x = 100;
    for (const Entity entity : {from_temporary, from_variable, from_all}) {
        EXPECT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
    }
    EXPECT_EQ(registry.get_component<Health>(from_all)->points, 30);
    EXPECT_EQ(*registry.get_component<Velocity>(from_all), (Velocity{3, 4}));
    EXPECT_TRUE(registry.is_valid(from_nothing));
    EXPECT_FALSE(registry.has_component<Position>(from_nothing));
}

TEST(Registry, AComponentCanBeChangedThroughItsPointer) {
    Registry registry;
    const Entity first = registry.create_entity(Health{10});
    const Entity second = registry.create_entity(Health{20});

    registry.get_component<Health>(first)->points = 5;

    EXPECT_EQ(registry.get_component<Health>(first)->points, 5);
    EXPECT_EQ(registry.get_component<Health>(second)->points, 20);
}

TEST(Registry, AddingAComponentKeepsTheOthers) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1, 2});
    const Entity other = registry.create_entity(Position{3, 4});

    EXPECT_TRUE(registry.add_component(entity, Velocity{5, 6}));
    EXPECT_TRUE(registry.add_component(entity, Health{7}));

    EXPECT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
    EXPECT_EQ(*registry.get_component<Velocity>(entity), (Velocity{5, 6}));
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 7);
    EXPECT_EQ(*registry.get_component<Position>(other), (Position{3, 4}));
    EXPECT_FALSE(registry.has_component<Velocity>(other));
}

TEST(Registry, AddingAComponentThatTheEntityHasChangesItsValue) {
    Registry registry;
    const Entity entity = registry.create_entity(Health{100});

    EXPECT_TRUE(registry.add_component(entity, Health{50}));
    const Entity later = registry.create_entity(Health{200});

    EXPECT_EQ(registry.get_component<Health>(entity)->points, 50);
    EXPECT_EQ(registry.get_component<Health>(later)->points, 200);
    EXPECT_EQ(registry.archetype_count(), 1u);
}

TEST(Registry, RemovingAComponentKeepsTheOthers) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1, 2}, Velocity{3, 4}, Health{5});
    const Entity other = registry.create_entity(Position{6, 7}, Velocity{8, 9}, Health{10});

    EXPECT_TRUE(registry.remove_component<Velocity>(entity));
    EXPECT_FALSE(registry.remove_component<Velocity>(entity));

    EXPECT_FALSE(registry.has_component<Velocity>(entity));
    EXPECT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 5);
    EXPECT_EQ(*registry.get_component<Velocity>(other), (Velocity{8, 9}));
    // Three in the table where both were, and two in the one without Velocity.
    EXPECT_EQ(registry.get_memory_statistics().active_component_arrays, 5u);
}

TEST(Registry, EachChangeLeavesTheRightNumberOfEntities) {
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 1000; ++i) entities.push_back(registry.create_entity(Health{i}));

    for (std::size_t i = 0; i < entities.size(); i += 3) registry.add_component(entities[i], Position{0, 0});
    EXPECT_EQ(registry.get_entities_with<Position>().size(), 334u);
    for (std::size_t i = 0; i < entities.size(); i += 6) registry.remove_component<Position>(entities[i]);
    EXPECT_EQ(registry.get_entities_with<Position>().size(), 167u);

    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(registry.get_component<Health>(entities[static_cast<std::size_t>(i)])->points, i);
    }
    EXPECT_EQ(registry.active_entities(), 1000u);
}

TEST(Registry, ADestroyedEntityIsGone) {
    Registry registry;
    const Entity entity = registry.create_entity(Health{10});

    EXPECT_TRUE(registry.is_valid(entity));
    EXPECT_TRUE(registry.destroy_entity(entity));

    EXPECT_FALSE(registry.is_valid(entity));
    EXPECT_FALSE(registry.destroy_entity(entity));
    EXPECT_EQ(registry.active_entities(), 0u);
    EXPECT_EQ(registry.total_entities_created(), 1u);
}

TEST(Registry, DoesNothingWithAnEntityThatDoesNotExist) {
    Registry registry;
    const Entity destroyed = registry.create_entity(Health{10});
    registry.destroy_entity(destroyed);
    // It has the index of the destroyed one.
    const Entity living = registry.create_entity(Health{20});
    ASSERT_EQ(living.index, destroyed.index);

    for (const Entity entity : {destroyed, Entity(), Entity(1000, 1)}) {
        EXPECT_FALSE(registry.is_valid(entity));
        EXPECT_FALSE(registry.has_component<Health>(entity));
        EXPECT_EQ(registry.get_component<Health>(entity), nullptr);
        EXPECT_FALSE(registry.add_component(entity, Health{30}));
        EXPECT_FALSE(registry.add_component(entity, Position{1, 2}));
        EXPECT_FALSE(registry.remove_component<Health>(entity));
        EXPECT_FALSE(registry.destroy_entity(entity));
    }
    EXPECT_EQ(registry.get_component<Health>(living)->points, 20);
    EXPECT_FALSE(registry.has_component<Position>(living));
}

TEST(Registry, UsesAgainTheIndexOfADestroyedEntity) {
    Registry registry;
    std::set<std::uint32_t> generations;
    Entity previous = registry.create_entity(Health{0});
    generations.insert(previous.generation);

    for (int i = 0; i < 100'000; ++i) {
        ASSERT_TRUE(registry.destroy_entity(previous));
        const Entity entity = registry.create_entity();
        ASSERT_EQ(entity.index, previous.index);
        ASSERT_FALSE(registry.is_valid(previous));
        ASSERT_TRUE(registry.is_valid(entity));
        ASSERT_FALSE(registry.has_component<Health>(entity));
        generations.insert(entity.generation);
        previous = entity;
    }
    EXPECT_EQ(generations.size(), 100'001u);
}

TEST(Registry, EachOneHasItsOwnIds) {
    Registry first;
    Registry second;
    for (std::uint32_t i = 0; i < 10; ++i) {
        EXPECT_EQ(first.create_entity(), Entity(i, 1));
        EXPECT_EQ(second.create_entity(), Entity(i, 1));
    }
}

TEST(Registry, HoldsAHundredThousandEntities) {
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 100'000; ++i) entities.push_back(registry.create_entity(Health{i}));

    EXPECT_EQ(std::set<Entity>(entities.begin(), entities.end()).size(), 100'000u);
    for (int i = 0; i < 100'000; ++i) {
        ASSERT_EQ(registry.get_component<Health>(entities[static_cast<std::size_t>(i)])->points, i);
    }
    // One of every two, so that there are gaps everywhere.
    for (std::size_t i = 0; i < entities.size(); i += 2) ASSERT_TRUE(registry.destroy_entity(entities[i]));
    for (std::size_t i = 0; i < entities.size(); ++i) ASSERT_EQ(registry.is_valid(entities[i]), i % 2 == 1);
    EXPECT_EQ(registry.active_entities(), 50'000u);
}

TEST(Registry, BatchesThatComeAndGoLeaveNothingBehind) {
    Registry registry;
    std::size_t memory_after_the_first = 0;
    for (int batch = 0; batch < 1000; ++batch) {
        std::vector<Entity> entities;
        for (int i = 0; i < 100; ++i) {
            entities.push_back(registry.create_entity());
            ASSERT_LT(entities.back().index, 100u);
            if (i % 2 == 0) registry.add_component(entities.back(), Health{i});
        }
        for (int i = 0; i < 100; ++i) {
            const Entity entity = entities[static_cast<std::size_t>(i)];
            ASSERT_EQ(registry.has_component<Health>(entity), i % 2 == 0);
            ASSERT_TRUE(registry.destroy_entity(entity));
            ASSERT_FALSE(registry.is_valid(entity));
        }
        ASSERT_EQ(registry.active_entities(), 0u);
        if (batch == 0) memory_after_the_first = registry.memory_usage();
    }
    EXPECT_EQ(registry.memory_usage(), memory_after_the_first);
    EXPECT_EQ(registry.total_entities_created(), 100'000u);
}

TEST(Registry, KeepsComponentsOfAnySize) {
    struct Mesh {
        std::array<unsigned char, 4096> bytes;
    };
    struct Map {
        std::array<unsigned char, 100'000> bytes;
    };
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 100; ++i) {
        Mesh mesh;
        mesh.bytes.fill(static_cast<unsigned char>(i));
        Map map;
        map.bytes.fill(static_cast<unsigned char>(i + 100));
        entities.push_back(registry.create_entity(mesh));
        registry.add_component(entities.back(), map);
    }

    for (int i = 0; i < 100; ++i) {
        const Entity entity = entities[static_cast<std::size_t>(i)];
        const auto& mesh = registry.get_component<Mesh>(entity)->bytes;
        const auto& map = registry.get_component<Map>(entity)->bytes;
        EXPECT_EQ(std::count(mesh.begin(), mesh.end(), static_cast<unsigned char>(i)), 4096);
        EXPECT_EQ(std::count(map.begin(), map.end(), static_cast<unsigned char>(i + 100)), 100'000);
    }
}

TEST(Registry, AComponentWithoutDataMarksItsEntities) {
    Registry registry;
    const Entity player = registry.create_entity(Position{1, 2}, Player{});
    const Entity rock = registry.create_entity(Position{3, 4});

    EXPECT_NE(registry.get_component<Player>(player), nullptr);
    EXPECT_EQ(registry.get_entities_with<Player>(), std::vector<Entity>{player});

    EXPECT_TRUE(registry.remove_component<Player>(player));
    EXPECT_TRUE(registry.add_component(rock, Player{}));
    EXPECT_EQ(registry.get_entities_with<Player>(), std::vector<Entity>{rock});
    EXPECT_EQ(*registry.get_component<Position>(player), (Position{1, 2}));
}

TEST(Registry, KeepsTheAlignmentOfItsComponents) {
    struct alignas(64) CacheLine {
        int value;
    };
    struct alignas(4096) Page {
        int value;
    };
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 100; ++i) {
        entities.push_back(registry.create_entity(static_cast<char>(i), CacheLine{i}, Page{i}));
    }

    for (int i = 0; i < 100; ++i) {
        const Entity entity = entities[static_cast<std::size_t>(i)];
        const auto* line = registry.get_component<CacheLine>(entity);
        const auto* page = registry.get_component<Page>(entity);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(line) % 64, 0u);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(page) % 4096, 0u);
        EXPECT_EQ(line->value, i);
        EXPECT_EQ(page->value, i);
        EXPECT_EQ(*registry.get_component<char>(entity), static_cast<char>(i));
    }
}

// The value to copy is in the same table that has to grow to receive it.
TEST(Registry, CopiesTheComponentsOfAnotherEntity) {
    struct Pair {
        Health first;
        Position second;
    };
    Registry registry;
    const Entity original = registry.create_entity(Pair{{1}, {2, 3}}, Position{4, 5}, Health{6});

    for (int i = 0; i < 1000; ++i) {
        const Entity copy =
            registry.create_entity(*registry.get_component<Pair>(original), *registry.get_component<Position>(original),
                                   *registry.get_component<Health>(original));
        ASSERT_EQ(*registry.get_component<Position>(copy), (Position{4, 5}));
        ASSERT_EQ(registry.get_component<Health>(copy)->points, 6);

        // Two of these come from inside a component of another type.
        const Pair& pair = *registry.get_component<Pair>(original);
        const Entity from_parts = registry.create_entity(pair, pair.second, pair.first);
        ASSERT_EQ(*registry.get_component<Position>(from_parts), (Position{2, 3}));
        ASSERT_EQ(registry.get_component<Health>(from_parts)->points, 1);

        const Entity later = registry.create_entity(Pair{{7}, {8, 9}});
        ASSERT_TRUE(registry.add_component(later, registry.get_component<Pair>(later)->second));
        ASSERT_TRUE(registry.add_component(later, *registry.get_component<Health>(original)));
        ASSERT_EQ(*registry.get_component<Position>(later), (Position{8, 9}));
        ASSERT_EQ(registry.get_component<Health>(later)->points, 6);
    }

    EXPECT_TRUE(registry.add_component(original, *registry.get_component<Health>(original)));
    EXPECT_EQ(registry.get_component<Health>(original)->points, 6);

    // The value is in the row that the entity leaves, and the last one of the
    // table takes that row.
    const Entity first = registry.create_entity(Pair{{10}, {11, 12}});
    const Entity last = registry.create_entity(Pair{{20}, {21, 22}});
    EXPECT_TRUE(registry.add_component(first, registry.get_component<Pair>(first)->second));
    EXPECT_EQ(*registry.get_component<Position>(first), (Position{11, 12}));
    EXPECT_EQ(registry.get_component<Pair>(last)->second, (Position{21, 22}));
}

// An entity can be a component of another one, and the value may come from the
// list of a table. If it is the table that receives the component, and it is
// full, the list grows before the value is read.
TEST(Registry, CopiesAnEntityFromTheListOfATable) {
    Registry registry;
    const Entity leader = registry.create_entity(Position{1, 2}, Entity());
    const auto entities_of_the_table = [&registry] {
        std::span<const Entity> entities;
        registry.for_each_archetype([](const ComponentSignature& signature) { return signature.has<Entity>(); },
                                    [&entities](const Archetype& archetype) { entities = archetype.entities(); });
        return entities;
    };
    ASSERT_EQ(entities_of_the_table().size(), 1u);

    // The list doubles, so it grows several times in each loop.
    for (int i = 0; i < 100; ++i) {
        const Entity follower = registry.create_entity(Position{3, 4});
        ASSERT_TRUE(registry.add_component(follower, entities_of_the_table()[0]));
        ASSERT_EQ(*registry.get_component<Entity>(follower), leader);
    }
    for (int i = 0; i < 1000; ++i) {
        const Entity follower = registry.create_entity(Position{5, 6}, entities_of_the_table()[0]);
        ASSERT_EQ(*registry.get_component<Entity>(follower), leader);
    }
}

TEST(Registry, ForEachVisitsOnceEveryEntityWithThoseComponents) {
    Registry registry;
    const Entity both = registry.create_entity(Position{1, 0}, Health{10});
    const Entity only_position = registry.create_entity(Position{2, 0});
    const Entity only_health = registry.create_entity(Health{30});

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

    visited.clear();
    registry.for_each<>([&visited](Entity entity) { visited.push_back(entity); });
    std::sort(visited.begin(), visited.end());
    EXPECT_EQ(visited, (std::vector<Entity>{both, only_position, only_health}));
    EXPECT_EQ(registry.get_all_entities().size(), 3u);
}

TEST(Registry, EntitiesWithTheSameComponentsShareAnArchetype) {
    Registry registry;
    registry.create_entity(Position{}, Health{});
    registry.create_entity(Health{}, Position{});
    const Entity entity = registry.create_entity(Position{});
    registry.add_component(entity, Health{});
    registry.create_entity(Position{});

    EXPECT_EQ(registry.archetype_count(), 2u);
    std::map<std::size_t, std::size_t> entities_by_component_count;
    for (const auto& [signature, count] : registry.get_archetype_stats()) {
        entities_by_component_count[signature.count()] = count;
    }
    EXPECT_EQ(entities_by_component_count, (std::map<std::size_t, std::size_t>{{1, 1}, {2, 3}}));
}

TEST(Registry, ClearRemovesTheEntitiesAndItCanBeUsedAgain) {
    Registry registry;
    const Entity old = registry.create_entity(Health{10});

    registry.clear();
    EXPECT_EQ(registry.active_entities(), 0u);
    EXPECT_EQ(registry.archetype_count(), 0u);
    EXPECT_EQ(registry.total_entities_created(), 0u);

    const Entity entity = registry.create_entity(Health{20});
    EXPECT_EQ(registry.get_component<Health>(entity)->points, 20);
    // The new one has its index, and the old ID still means nothing.
    EXPECT_EQ(entity.index, old.index);
    EXPECT_FALSE(registry.is_valid(old));
    EXPECT_EQ(registry.get_component<Health>(old), nullptr);
}

// Passes everything on to new and delete, counts what is in use and can run out
// of memory.
class TestMemory final : public std::pmr::memory_resource {
public:
    std::size_t bytes_in_use = 0;
    int blocks_in_use = 0;
    int allocations = 0;
    int allocations_left = std::numeric_limits<int>::max();

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (allocations_left == 0) throw std::bad_alloc();
        --allocations_left;
        void* block = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        ++allocations;
        ++blocks_in_use;
        bytes_in_use += bytes;
        return block;
    }
    void do_deallocate(void* block, std::size_t bytes, std::size_t alignment) override {
        --blocks_in_use;
        bytes_in_use -= bytes;
        std::pmr::new_delete_resource()->deallocate(block, bytes, alignment);
    }
    bool do_is_equal(const memory_resource& other) const noexcept override { return this == &other; }
};

TEST(Registry, ItsMemoryComesFromTheResourceItIsGiven) {
    TestMemory memory;
    {
        Registry registry("test", &memory);
        const auto expect_what_it_says = [&] { EXPECT_EQ(registry.memory_usage(), memory.bytes_in_use); };
        expect_what_it_says();

        std::vector<Entity> entities;
        for (int i = 0; i < 10'000; ++i) entities.push_back(registry.create_entity(Position{}, Health{}));
        expect_what_it_says();
        EXPECT_GE(registry.memory_usage(), 10'000 * (sizeof(Position) + sizeof(Health) + sizeof(Entity)));

        for (const Entity entity : entities) registry.add_component(entity, Velocity{});
        for (const Entity entity : entities) registry.remove_component<Health>(entity);
        expect_what_it_says();

        registry.clear();
        expect_what_it_says();
    }
    EXPECT_EQ(memory.bytes_in_use, 0u);
}

// Every array has one block, however many entities there are: the one that it
// outgrows is given back in the same change. Each of the three loops makes a
// different table grow.
TEST(Registry, GivesBackTheBlocksThatATableOutgrows) {
    TestMemory memory;
    Registry registry("test", &memory);
    std::vector<Entity> entities(1000);
    const auto change_each_one = [&](const std::function<void(Entity&)>& change) {
        change(entities[0]);  // It creates the table
        const int blocks = memory.blocks_in_use;
        for (std::size_t i = 1; i < entities.size(); ++i) {
            change(entities[i]);
            ASSERT_EQ(memory.blocks_in_use, blocks) << "with " << i + 1 << " entities";
        }
    };

    ASSERT_NO_FATAL_FAILURE(change_each_one([&](Entity& entity) { entity = registry.create_entity(Position{1, 2}); }));
    ASSERT_NO_FATAL_FAILURE(change_each_one([&](Entity& entity) { registry.add_component(entity, Velocity{3, 4}); }));
    ASSERT_NO_FATAL_FAILURE(change_each_one([&](Entity& entity) { registry.remove_component<Position>(entity); }));
}

// The blocks double. If they grew by the same amount each time, there would be
// hundreds of allocations, and the components would be copied in each one.
TEST(Registry, AsksForMemoryAFewTimesHoweverManyEntitiesThereAre) {
    TestMemory memory;
    Registry registry("test", &memory);
    for (int i = 0; i < 32'000; ++i) registry.create_entity(Position{1, 2}, Velocity{3, 4});
    EXPECT_LT(memory.allocations, 100);
}

TEST(Registry, ItsStatisticsAreCounted) {
    Registry registry("Level 1");
    for (int i = 0; i < 1000; ++i) registry.create_entity(Position{}, Health{});
    registry.destroy_entity(registry.create_entity(Position{}));

    const ECSMemoryStats stats = registry.get_memory_statistics();
    EXPECT_EQ(stats.total_entities_created, 1001u);
    EXPECT_EQ(stats.active_entities, 1000u);
    EXPECT_EQ(stats.total_archetypes, 2u);
    EXPECT_EQ(stats.active_component_arrays, 3u);
    EXPECT_EQ(stats.component_bytes, 1000 * (sizeof(Position) + sizeof(Health)));
    EXPECT_EQ(stats.reserved_bytes, registry.memory_usage());

    const std::string report = registry.generate_memory_report();
    for (const std::string& text : {std::string("Level 1"), std::string("1000 of the 1001"), std::string("3 arrays"),
                                    std::to_string(stats.component_bytes), std::to_string(stats.reserved_bytes)}) {
        EXPECT_NE(report.find(text), std::string::npos) << text << " is not in:\n" << report;
    }
}

// Every allocation of an operation fails once. The registry has to stay as it
// was, and do the operation when there is memory again.
TEST(Registry, WithoutMemoryItStaysAsItWas) {
    const std::vector<std::function<void(Registry&, Entity)>> operations{
        [](Registry& registry, Entity) { registry.create_entity(Velocity{5, 6}, Health{7}); },
        [](Registry& registry, Entity entity) { registry.add_component(entity, Velocity{5, 6}); },
        [](Registry& registry, Entity entity) { registry.remove_component<Position>(entity); },
    };
    // The operation needs a new table, or it finds its table and the list of
    // IDs full. A full table has to grow its arrays and its list of entities,
    // and the first operation also the list of IDs.
    const std::array blocks_that_grow{4, 4, 2};
    for (const bool full : {false, true}) {
        for (std::size_t i = 0; i < operations.size(); ++i) {
            SCOPED_TRACE("operation " + std::to_string(i) + (full ? ", full" : ", with a new table"));
            int failures = 0;
            for (bool done = false; !done; ++failures) {
                TestMemory memory;
                Registry registry("test", &memory);
                const Entity entity = registry.create_entity(Position{1, 2}, Health{3});
                if (full) {
                    for (int row = 0; row < 256; ++row) {
                        operations[i](registry, registry.create_entity(Position{4, 5}, Health{6}));
                    }
                    while (registry.active_entities() < 1024) registry.create_entity();
                }
                const std::vector<Entity> entities = registry.get_all_entities();
                const std::size_t with_velocity = registry.get_entities_with<Velocity>().size();
                const auto iterator = Query<Position>(registry).iter();
                memory.allocations_left = failures;
                try {
                    operations[i](registry, entity);
                    done = true;
                } catch (const std::bad_alloc&) {
                    // The tables may have moved before the memory ran out.
                    ASSERT_THROW(iterator.entity(), std::logic_error);
                    ASSERT_EQ(registry.active_entities(), entities.size());
                    ASSERT_EQ(registry.total_entities_created(), entities.size());
                    ASSERT_EQ(registry.get_all_entities(), entities);
                    ASSERT_EQ(*registry.get_component<Position>(entity), (Position{1, 2}));
                    ASSERT_EQ(registry.get_component<Health>(entity)->points, 3);
                    ASSERT_FALSE(registry.has_component<Velocity>(entity));
                    ASSERT_EQ(registry.memory_usage(), memory.bytes_in_use);
                }
                memory.allocations_left = std::numeric_limits<int>::max();
                if (!done) operations[i](registry, entity);
                ASSERT_EQ(registry.active_entities(), entities.size() + (i == 0 ? 1 : 0));
                ASSERT_EQ(registry.get_component<Health>(entity)->points, 3);
                ASSERT_EQ(registry.get_entities_with<Velocity>().size(), with_velocity + (i == 2 ? 0 : 1));
                ASSERT_EQ(registry.has_component<Position>(entity), i != 2);
                // The third table has the entities that fill the list of IDs.
                ASSERT_EQ(registry.archetype_count(), full ? 3u : 2u);
            }
            EXPECT_GT(failures, full ? blocks_that_grow[i] : 3);
        }
    }
}

// It is how a program knows whether the pointers that it keeps are still valid.
TEST(Registry, TheStructureVersionChangesWithTheStructureAndNotWithTheValues) {
    Registry registry;
    const Entity entity = registry.create_entity(Health{1});
    const auto changes_with = [&registry](const auto& operation) {
        const std::uint64_t before = registry.structure_version();
        operation();
        return registry.structure_version() != before;
    };

    EXPECT_FALSE(changes_with([&] { registry.get_component<Health>(entity)->points = 2; }));
    EXPECT_FALSE(changes_with([&] { registry.add_component(entity, Health{3}); }));
    EXPECT_FALSE(changes_with([&] { registry.remove_component<Position>(entity); }));
    EXPECT_FALSE(changes_with([&] { registry.for_each<Health>([](Entity, Health& health) { ++health.points; }); }));

    EXPECT_TRUE(changes_with([&] { registry.create_entity(); }));
    EXPECT_TRUE(changes_with([&] { registry.add_component(entity, Position{1, 2}); }));
    EXPECT_TRUE(changes_with([&] { registry.remove_component<Position>(entity); }));
    EXPECT_TRUE(changes_with([&] { registry.destroy_entity(entity); }));
    EXPECT_TRUE(changes_with([&] { registry.clear(); }));
}

TEST(Registry, HasTheNameItWasGiven) {
    EXPECT_EQ(Registry("Level 1").name(), "Level 1");
    EXPECT_FALSE(Registry().name().empty());
}

}  // namespace
