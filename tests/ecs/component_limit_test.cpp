// The types of component are numbered for the whole program, so this test has a
// program to itself: the 257 types of this file are the only ones.

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

// The static analyzer follows the types one by one, and does not end with all of
// them. For it, four are the same as 256.
#ifdef __clang_analyzer__
constexpr std::size_t limit = 4;
#else
constexpr std::size_t limit = 256;
#endif

template <std::size_t Number>
struct Component {
    std::size_t value;
};

// An entity for each type, with nothing else. The value is the number of the type.
template <std::size_t... Numbers>
std::vector<Entity> create_one_with_each(Registry& registry, std::index_sequence<Numbers...>) {
    return {registry.create_entity(Component<Numbers>{Numbers})...};
}

template <std::size_t... Numbers>
Entity create_one_with_all(Registry& registry, std::index_sequence<Numbers...>) {
    return registry.create_entity(Component<Numbers>{Numbers}...);
}

constexpr std::size_t missing = limit;

// The value of the component of each type, or `missing`
template <std::size_t... Numbers>
std::vector<std::size_t> values_of(const Registry& registry, Entity entity, std::index_sequence<Numbers...>) {
    const auto value = [](const auto* component) { return component != nullptr ? component->value : missing; };
    return {value(registry.get_component<Component<Numbers>>(entity))...};
}

TEST(ComponentLimit, Type256WorksAndType257IsAnError) {
    constexpr auto every_type = std::make_index_sequence<limit>();
    Registry registry;

    // Each entity has its component, and not that of any other type.
    const std::vector<Entity> entities = create_one_with_each(registry, every_type);
    EXPECT_EQ(registry.archetype_count(), limit);
    for (std::size_t number = 0; number < limit; ++number) {
        std::vector<std::size_t> only_one(limit, missing);
        only_one[number] = number;
        ASSERT_EQ(values_of(registry, entities[number], every_type), only_one);
    }

    // And one can have all of them, lose the last one and get it back.
    using Last = Component<limit - 1>;
    const Entity with_all = create_one_with_all(registry, every_type);
    std::vector<std::size_t> values(limit);
    std::iota(values.begin(), values.end(), std::size_t{0});
    EXPECT_EQ(values_of(registry, with_all, every_type), values);
    EXPECT_TRUE(registry.remove_component<Last>(with_all));
    EXPECT_EQ(registry.get_entities_with<Last>(), std::vector<Entity>{entities.back()});
    EXPECT_TRUE(registry.add_component(with_all, Last{limit - 1}));
    EXPECT_EQ(values_of(registry, with_all, every_type), values);

    using OneTooMany = Component<limit>;
    const std::size_t archetypes = registry.archetype_count();
    std::string error;
    try {
        registry.create_entity(OneTooMany{1});
    } catch (const std::length_error& thrown) {
        error = thrown.what();
    }
    EXPECT_NE(error.find("a program can use 256 component types"), std::string::npos) << "the error was: " << error;
    EXPECT_THROW(registry.add_component(with_all, OneTooMany{1}), std::length_error);
    EXPECT_THROW(registry.for_each<OneTooMany>([](Entity, OneTooMany&) {}), std::length_error);

    // Asking whether an entity has it is not an error: none can.
    EXPECT_FALSE(registry.has_component<OneTooMany>(with_all));
    EXPECT_EQ(registry.get_component<OneTooMany>(with_all), nullptr);
    EXPECT_FALSE(registry.remove_component<OneTooMany>(with_all));

    // Nothing has changed.
    EXPECT_EQ(registry.archetype_count(), archetypes);
    EXPECT_EQ(registry.active_entities(), limit + 1);
    EXPECT_EQ(values_of(registry, with_all, every_type), values);
}

}  // namespace
