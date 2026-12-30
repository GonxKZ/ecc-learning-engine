// Random steps on a registry and on a std::map that does the same in the
// simplest way. After each step they have to agree about the entity that has
// changed, another one, one that no longer exists and how many there are. Every
// 500 steps, about all of them.

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

template <std::size_t Size, std::size_t Alignment>
struct alignas(Alignment) Block {
    std::array<unsigned char, Size> bytes;
};

using Types = std::tuple<Block<1, 1>, Block<12, 4>, Block<192, 64>, Block<20'000, 8>, Block<100'000, 1>>;
constexpr std::size_t type_count = std::tuple_size_v<Types>;

// A component whose bytes, from the first to the last, depend on a number.
template <typename T>
T block(std::uint32_t number) {
    T result;
    std::memset(result.bytes.data(), static_cast<int>(number % 251), result.bytes.size());
    std::memcpy(result.bytes.data(), &number, std::min(sizeof number, result.bytes.size()));
    return result;
}

// Calls function<T>() with the type that has that position in Types.
template <typename Function>
void with_type(std::size_t position, const Function& function) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        ((I == position ? function.template operator()<std::tuple_element_t<I, Types>>() : void()), ...);
    }(std::make_index_sequence<type_count>());
}

class Registries {
public:
    explicit Registries(unsigned seed)
        : random_(seed) {}

    void create() {
        const std::uint32_t number = next_number_++;
        Entity entity;
        std::array<bool, type_count> has{};
        switch (random_() % 4) {
            case 0:
                entity = registry_.create_entity();
                break;
            case 1:
                entity = registry_.create_entity(block<Type<0>>(number));
                has = {true};
                break;
            case 2:
                entity = registry_.create_entity(block<Type<3>>(number), block<Type<1>>(number));
                has = {false, true, false, true};
                break;
            default:
                entity =
                    registry_.create_entity(block<Type<0>>(number), block<Type<2>>(number), block<Type<4>>(number));
                has = {true, false, true, false, true};
        }
        const auto [position, is_new] = expected_.try_emplace(entity);
        ASSERT_TRUE(is_new) << entity << " is the ID of two entities";
        for (std::size_t type = 0; type < type_count; ++type) {
            if (has[type]) position->second[type] = number;
        }
        check(entity);
    }

    void destroy() {
        const Entity entity = any_entity();
        ASSERT_TRUE(registry_.destroy_entity(entity)) << entity;
        expected_.erase(entity);
        destroyed_.push_back(entity);
    }

    // Adds a component, or gives another value to the one that the entity has.
    void add() {
        const Entity entity = any_entity();
        const std::size_t type = random_() % type_count;
        const std::uint32_t number = next_number_++;
        with_type(type,
                  [&]<typename T>() { ASSERT_TRUE(registry_.add_component(entity, block<T>(number))) << entity; });
        expected_.at(entity)[type] = number;
        check(entity);
    }

    void remove() {
        const Entity entity = any_entity();
        const std::size_t type = random_() % type_count;
        std::optional<std::uint32_t>& number = expected_.at(entity)[type];
        with_type(type, [&]<typename T>() {
            ASSERT_EQ(registry_.remove_component<T>(entity), number.has_value()) << entity;
        });
        number.reset();
        check(entity);
    }

    // Writes through the pointer.
    void change() {
        const Entity entity = any_entity();
        const std::size_t type = random_() % type_count;
        std::optional<std::uint32_t>& number = expected_.at(entity)[type];
        if (!number) return;
        number = next_number_++;
        with_type(type, [&]<typename T>() {
            T* component = registry_.get_component<T>(entity);
            ASSERT_NE(component, nullptr) << entity;
            *component = block<T>(*number);
        });
        check(entity);
    }

    void check_any() {
        if (!expected_.empty()) check(any_entity());
        if (!destroyed_.empty()) {
            const Entity entity = destroyed_[random_() % destroyed_.size()];
            ASSERT_FALSE(registry_.is_valid(entity)) << entity;
        }
        ASSERT_EQ(registry_.active_entities(), expected_.size());
    }

    void check_all() {
        for (const auto& [entity, numbers] : expected_) check(entity);
        ASSERT_EQ(registry_.get_all_entities().size(), expected_.size());
        for (std::size_t type = 0; type < type_count; ++type) {
            std::size_t with_it = 0;
            for (const auto& [entity, numbers] : expected_) with_it += numbers[type].has_value() ? 1 : 0;
            with_type(type, [&]<typename T>() {
                std::size_t visited = 0;
                registry_.for_each<T>([&](Entity, T&) { ++visited; });
                ASSERT_EQ(visited, with_it) << "type " << type;
            });
        }
    }

    std::size_t size() const { return expected_.size(); }

private:
    template <std::size_t Position>
    using Type = std::tuple_element_t<Position, Types>;

    Entity any_entity() {
        return std::next(expected_.begin(), static_cast<std::ptrdiff_t>(random_() % expected_.size()))->first;
    }

    void check(Entity entity) {
        ASSERT_TRUE(registry_.is_valid(entity)) << entity;
        for (std::size_t type = 0; type < type_count; ++type) {
            const std::optional<std::uint32_t>& number = expected_.at(entity)[type];
            with_type(type, [&]<typename T>() {
                const T* component = registry_.get_component<T>(entity);
                ASSERT_EQ(component != nullptr, number.has_value()) << entity << ", type " << type;
                if (component == nullptr) return;
                ASSERT_EQ(reinterpret_cast<std::uintptr_t>(component) % alignof(T), 0u) << entity << ", type " << type;
                ASSERT_EQ(component->bytes, block<T>(*number).bytes) << entity << ", type " << type;
            });
        }
    }

    Registry registry_;
    std::map<Entity, std::array<std::optional<std::uint32_t>, type_count>> expected_;
    std::vector<Entity> destroyed_;
    std::mt19937 random_;
    std::uint32_t next_number_ = 1;
};

// The seed is part of the name of the test.
class RegistryRandom : public testing::TestWithParam<unsigned> {};

TEST_P(RegistryRandom, DoesTheSameAsAMap) {
    constexpr std::size_t entity_count = 1'000;
    Registries both(GetParam());
    std::mt19937 random(GetParam());

    while (both.size() < entity_count) ASSERT_NO_FATAL_FAILURE(both.create());
    for (int step = 0; step < 10'000; ++step) {
        SCOPED_TRACE("step " + std::to_string(step));
        switch (random() % 8) {
            case 0:
                ASSERT_NO_FATAL_FAILURE(both.create());
                break;
            case 1:
                ASSERT_NO_FATAL_FAILURE(both.destroy());
                break;
            case 2:
            case 3:
            case 4:
                ASSERT_NO_FATAL_FAILURE(both.add());
                break;
            case 5:
            case 6:
                ASSERT_NO_FATAL_FAILURE(both.remove());
                break;
            default:
                ASSERT_NO_FATAL_FAILURE(both.change());
        }
        ASSERT_NO_FATAL_FAILURE(both.check_any());
        if (step % 500 == 0) {
            ASSERT_NO_FATAL_FAILURE(both.check_all());
        }
    }
    ASSERT_NO_FATAL_FAILURE(both.check_all());
}

INSTANTIATE_TEST_SUITE_P(Seeds, RegistryRandom, testing::Values(1, 20250917), testing::PrintToStringParamName());

}  // namespace
