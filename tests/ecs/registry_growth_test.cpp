// The cost of an entity must not depend on how many others there are. The
// times are not compared with any limit, which would depend on the computer:
// the same work is done with few entities and with many.

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

struct Position {
    float x;
};
struct Velocity {
    float x;
};

constexpr int few = 500;
constexpr int many = 32'000;

std::vector<Entity> fill(Registry& registry, int count) {
    std::vector<Entity> entities;
    for (int i = 0; i < count; ++i) entities.push_back(registry.create_entity(Position{0}, Velocity{1}));
    return entities;
}

// The best of several times is the one with fewer interruptions.
double seconds(const std::function<void()>& work) {
    double best = std::numeric_limits<double>::max();
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto start = std::chrono::steady_clock::now();
        work();
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
    return best;
}

TEST(RegistryGrowth, AnEntityCostsTheSameAmongManyAsAmongFew) {
    // Seconds that each operation takes for the same number of entities.
    std::map<std::string, std::map<int, double>> times;
    for (const int count : {few, many}) {
        const int rounds = many / count;

        times["create"][count] = seconds([&] {
            for (int round = 0; round < rounds; ++round) {
                Registry registry;
                fill(registry, count);
            }
        });

        Registry registry;
        const std::vector<Entity> entities = fill(registry, count);
        times["iterate"][count] = seconds([&] {
            for (int round = 0; round < rounds; ++round) {
                registry.for_each<Position, Velocity>(
                    [](Entity, Position& position, const Velocity& velocity) { position.x += velocity.x; });
            }
        });
        times["look up"][count] = seconds([&] {
            for (int round = 0; round < rounds; ++round) {
                for (const Entity entity : entities) registry.get_component<Position>(entity)->x += 1;
            }
        });
    }

    // Without an index, "many" would take 64 times as long. The rest is for the
    // caches of the processor and for whatever else the computer is doing.
    for (const auto& [operation, time] : times) {
        EXPECT_LT(time.at(many), 10 * time.at(few)) << "to " << operation;
    }
}

}  // namespace
