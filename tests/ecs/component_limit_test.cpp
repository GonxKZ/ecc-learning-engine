// The types of component are numbered for the whole program, so this test has a
// program to itself: the 257 types of this file are the only ones.

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

constexpr std::size_t limit = 256;

template <std::size_t Number>
struct Component {
    std::size_t value;
};

// Calls function<Component<0>>(0), function<Component<1>>(1)... for the types
// that fit.
template <typename Function>
void with_each_type(const Function& function) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        (function.template operator()<Component<I>>(I), ...);
    }(std::make_index_sequence<limit>());
}

TEST(ComponentLimit, Type256WorksAndType257IsAnError) {
    Registry registry;
    std::vector<Entity> entities;

    with_each_type([&]<typename T>(std::size_t number) { entities.push_back(registry.create_entity(T{number * 10})); });
    EXPECT_EQ(registry.archetype_count(), limit);

    // Each entity has its component, and not that of any other type.
    with_each_type([&]<typename T>(std::size_t number) {
        const T* component = registry.get_component<T>(entities[number]);
        ASSERT_NE(component, nullptr) << number;
        EXPECT_EQ(component->value, number * 10);
        EXPECT_EQ(registry.get_entities_with<T>(), std::vector<Entity>{entities[number]});
    });

    // And one can have all of them.
    const Entity with_all = registry.create_entity();
    with_each_type([&]<typename T>(std::size_t number) { registry.add_component(with_all, T{number}); });
    with_each_type([&]<typename T>(std::size_t number) {
        const T* component = registry.get_component<T>(with_all);
        ASSERT_NE(component, nullptr) << number;
        EXPECT_EQ(component->value, number);
    });

    using OneTooMany = Component<limit>;
    const std::size_t archetypes = registry.archetype_count();
    try {
        registry.create_entity(OneTooMany{1});
        FAIL() << "the registry has accepted the type 257";
    } catch (const std::length_error& error) {
        EXPECT_NE(std::string(error.what()).find("256"), std::string::npos) << error.what();
    }
    EXPECT_THROW(registry.add_component(entities[1], OneTooMany{1}), std::length_error);
    EXPECT_THROW(registry.for_each<OneTooMany>([](Entity, OneTooMany&) {}), std::length_error);

    // Asking whether an entity has it is not an error: none can.
    EXPECT_FALSE(registry.has_component<OneTooMany>(entities[1]));
    EXPECT_EQ(registry.get_component<OneTooMany>(entities[1]), nullptr);
    EXPECT_FALSE(registry.remove_component<OneTooMany>(entities[1]));

    // Nothing has changed.
    EXPECT_EQ(registry.archetype_count(), archetypes);
    EXPECT_EQ(registry.active_entities(), limit + 1);
    EXPECT_EQ(registry.get_component<Component<1>>(entities[1])->value, 10u);
}

}  // namespace
