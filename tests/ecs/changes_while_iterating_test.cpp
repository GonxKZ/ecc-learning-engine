// What happens when the registry changes while something goes through it: the
// change throws and the registry stays as it was. It can be made when the loop
// has ended.

#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

using ecscope::ecs::DynamicQuery;
using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;

struct Position {
    int x;
};
struct Velocity {
    int x;
};
struct Frozen {};

struct Loop {
    std::string name;
    std::function<void(Registry&, const std::function<void(Entity)>&)> run;
};

struct Change {
    std::string name;
    std::function<void(Registry&, Entity)> apply;
    // For each entity that there was, how many have each component when all of
    // them have changed
    std::size_t with_position;
    std::size_t with_velocity;
    std::size_t with_frozen;
};

void PrintTo(const Loop& loop, std::ostream* stream) { *stream << loop.name; }
void PrintTo(const Change& change, std::ostream* stream) { *stream << change.name; }

std::vector<Loop> loops() {
    return {
        {"registry",
         [](Registry& registry, const std::function<void(Entity)>& visit) {
             registry.for_each<Position>([&visit](Entity entity, const Position&) { visit(entity); });
         }},
        {"query",
         [](Registry& registry, const std::function<void(Entity)>& visit) {
             Query<Position>(registry).for_each([&visit](Entity entity, const Position*) { visit(entity); });
         }},
        {"chunks",
         [](Registry& registry, const std::function<void(Entity)>& visit) {
             Query<Position>(registry).for_each_chunk([&visit](const auto& chunk) {
                 for (const Entity entity : chunk.entities) visit(entity);
             });
         }},
        {"dynamic_query",
         [](Registry& registry, const std::function<void(Entity)>& visit) {
             DynamicQuery query(registry);
             query.require<Position>().for_each([&visit](Entity entity, void**) { visit(entity); });
         }},
        {"iterator",
         [](Registry& registry, const std::function<void(Entity)>& visit) {
             const Query<Position> query(registry);
             for (auto position = query.iter(); position.is_valid(); position.advance()) visit(position.entity());
         }},
    };
}

std::vector<Change> changes() {
    return {
        {"create", [](Registry& registry, Entity) { registry.create_entity(Position{0}, Velocity{0}); }, 2, 2, 0},
        {"destroy", [](Registry& registry, Entity entity) { registry.destroy_entity(entity); }, 0, 0, 0},
        {"add", [](Registry& registry, Entity entity) { registry.add_component(entity, Frozen{}); }, 1, 1, 1},
        {"remove", [](Registry& registry, Entity entity) { registry.remove_component<Velocity>(entity); }, 1, 0, 0},
    };
}

class ChangesWhileIterating : public testing::TestWithParam<std::tuple<int, Loop, Change>> {
protected:
    void create_entities() {
        const int count = std::get<int>(GetParam());
        for (int i = 0; i < count; ++i) entities_.push_back(registry_.create_entity(Position{i}, Velocity{-i}));
    }

    std::vector<Entity> visited() {
        std::vector<Entity> result;
        std::get<Loop>(GetParam()).run(registry_, [&result](Entity entity) { result.push_back(entity); });
        std::sort(result.begin(), result.end());
        return result;
    }

    Registry registry_;
    std::vector<Entity> entities_;
};

TEST_P(ChangesWhileIterating, Throw) {
    const auto& [count, loop, change] = GetParam();
    create_entities();

    int visits = 0;
    const auto change_it = [&, &change = change](Entity entity) {
        ++visits;
        change.apply(registry_, entity);
    };
    EXPECT_THROW(loop.run(registry_, change_it), std::logic_error);
    EXPECT_EQ(visits, 1);

    // An iterator belongs to the caller, and the registry does not know that it
    // exists. The change is made, and it is the iterator that cannot go on.
    if (loop.name == "iterator") return;

    EXPECT_EQ(registry_.archetype_count(), 1u);
    ASSERT_EQ(registry_.active_entities(), entities_.size());
    for (int i = 0; i < count; ++i) {
        const Entity entity = entities_[static_cast<std::size_t>(i)];
        ASSERT_TRUE(registry_.has_component<Position>(entity)) << entity;
        ASSERT_TRUE(registry_.has_component<Velocity>(entity)) << entity;
        ASSERT_EQ(registry_.get_component<Position>(entity)->x, i);
        ASSERT_EQ(registry_.get_component<Velocity>(entity)->x, -i);
    }
    EXPECT_EQ(visited(), entities_);
}

TEST_P(ChangesWhileIterating, CanBeMadeAfterTheLoop) {
    const auto& [count, loop, change] = GetParam();
    create_entities();

    const std::vector<Entity> found = visited();
    ASSERT_EQ(found, entities_);
    for (const Entity entity : found) ASSERT_NO_THROW(change.apply(registry_, entity));

    EXPECT_EQ(visited().size(), entities_.size() * change.with_position);
    EXPECT_EQ(registry_.get_entities_with<Velocity>().size(), entities_.size() * change.with_velocity);
    EXPECT_EQ(registry_.get_entities_with<Frozen>().size(), entities_.size() * change.with_frozen);
}

INSTANTIATE_TEST_SUITE_P(Registry, ChangesWhileIterating,
                         testing::Combine(testing::Values(4, 20'000), testing::ValuesIn(loops()),
                                          testing::ValuesIn(changes())),
                         [](const auto& test) {
                             return std::get<Change>(test.param).name + "_in_" + std::get<Loop>(test.param).name +
                                    "_with_" + std::to_string(std::get<int>(test.param));
                         });

TEST(ChangingAValueWhileIterating, IsAllowed) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1}, Velocity{2});

    registry.for_each<Position, Velocity>([&](Entity visited, Position& position, const Velocity& velocity) {
        position.x += velocity.x;
        // It has the component, so only the value changes.
        EXPECT_TRUE(registry.add_component(visited, Velocity{5}));
    });

    EXPECT_EQ(registry.get_component<Position>(entity)->x, 3);
    EXPECT_EQ(registry.get_component<Velocity>(entity)->x, 5);
}

TEST(ClearingWhileIterating, Throws) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1});

    EXPECT_THROW(registry.for_each<Position>([&registry](Entity, const Position&) { registry.clear(); }),
                 std::logic_error);
    EXPECT_TRUE(registry.is_valid(entity));

    registry.clear();
    EXPECT_FALSE(registry.is_valid(entity));
}

TEST(ALoopThatEndsWithAnException, LeavesTheRegistryReadyForChanges) {
    Registry registry;
    const Entity entity = registry.create_entity(Position{1});

    EXPECT_THROW(registry.for_each<Position>([](Entity, const Position&) { throw std::runtime_error("stop"); }),
                 std::runtime_error);

    EXPECT_NO_THROW(registry.destroy_entity(entity));
}

// Two loops, one inside the other: the registry can change again only when both
// have ended.
TEST(ALoopInsideAnother, KeepsTheRegistryFromChangingUntilBothEnd) {
    Registry registry;
    registry.create_entity(Position{1});
    registry.create_entity(Position{2});

    int pairs = 0;
    registry.for_each<Position>([&](Entity, const Position&) {
        registry.for_each<Position>([&pairs](Entity, const Position&) { ++pairs; });
        EXPECT_THROW(registry.create_entity(), std::logic_error);
    });
    EXPECT_EQ(pairs, 4);
    EXPECT_NO_THROW(registry.create_entity());
}

}  // namespace
