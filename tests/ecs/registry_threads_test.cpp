// What several threads can do with a registry at the same time. The errors of
// these tests are found by ThreadSanitizer.

#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <functional>
#include <latch>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace {

using ecscope::ecs::DynamicQuery;
using ecscope::ecs::Entity;
using ecscope::ecs::get_registry;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;

struct Position {
    int x;
};
struct Velocity {
    int x;
};

// Runs function(0), function(1)... in as many threads, all at the same time.
void in_threads(int count, const std::function<void(int)>& function) {
    std::latch ready(count);
    std::vector<std::thread> threads;
    for (int number = 0; number < count; ++number) {
        threads.emplace_back([&ready, &function, number] {
            ready.arrive_and_wait();
            function(number);
        });
    }
    for (std::thread& thread : threads) thread.join();
}

// ctest runs each test in its own process, so this is the first time that
// anybody asks for the global registry.
TEST(GlobalRegistry, IsTheSameForTheThreadsThatAskForItFirst) {
    std::vector<Registry*> found(16);
    in_threads(16, [&found](int number) { found[static_cast<std::size_t>(number)] = &get_registry(); });
    EXPECT_EQ(std::set<Registry*>(found.begin(), found.end()).size(), 1u);
}

TEST(RegistryThreads, SeveralCanWriteToDifferentEntities) {
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 1000; ++i) entities.push_back(registry.create_entity(Position{i}, Velocity{i}));

    // Two write positions, each in its half, and two read velocities.
    std::atomic<int> read = 0;
    in_threads(4, [&](int number) {
        for (int round = 0; round < 50; ++round) {
            for (std::size_t i = static_cast<std::size_t>(number % 2); i < entities.size(); i += 2) {
                if (number < 2) {
                    registry.get_component<Position>(entities[i])->x += 1;
                } else {
                    const Registry& reader = registry;
                    if (reader.get_component<Velocity>(entities[i])->x == static_cast<int>(i)) ++read;
                }
            }
        }
    });

    EXPECT_EQ(read, 50 * 1000);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(registry.get_component<Position>(entities[static_cast<std::size_t>(i)])->x, i + 50);
    }
}

TEST(RegistryThreads, SeveralCanGoThroughItAtTheSameTime) {
    Registry registry;
    for (int i = 0; i < 2000; ++i) {
        if (i % 2 == 0) {
            registry.create_entity(Position{i});
        } else {
            registry.create_entity(Position{i}, Velocity{i});
        }
    }
    const Query<Position> positions(registry);
    const Query<Position, Velocity> moving(registry);
    DynamicQuery dynamic(registry);
    dynamic.require<Velocity>();

    std::atomic<int> wrong = 0;
    in_threads(4, [&](int number) {
        for (int round = 0; round < 50; ++round) {
            std::size_t visited = 0;
            switch (number) {
                case 0:
                    registry.for_each<Position>([&visited](Entity, const Position&) { ++visited; });
                    if (visited != 2000) ++wrong;
                    break;
                case 1:
                    positions.for_each([&visited](Entity, const Position*) { ++visited; });
                    if (visited != 2000) ++wrong;
                    break;
                case 2:
                    for (auto it = moving.iter(); it.is_valid(); it.advance()) ++visited;
                    if (visited != 1000 || moving.count() != 1000) ++wrong;
                    break;
                default:
                    dynamic.for_each([&visited](Entity, void**) { ++visited; });
                    if (visited != 1000) ++wrong;
            }
        }
    });
    EXPECT_EQ(wrong, 0);

    // The loops of all the threads have ended.
    EXPECT_NO_THROW(registry.create_entity());
}

// Creating, destroying, adding and removing need the registry for one thread.
TEST(RegistryThreads, TheyTakeTurnsToCreateAndDestroy) {
    Registry registry;
    std::mutex turn;
    std::vector<std::vector<Entity>> left(4);

    in_threads(4, [&](int number) {
        std::vector<Entity>& mine = left[static_cast<std::size_t>(number)];
        for (int i = 0; i < 1000; ++i) {
            const std::lock_guard lock(turn);
            mine.push_back(registry.create_entity(Position{number * 1000 + i}));
            if (i % 2 == 0) registry.add_component(mine.back(), Velocity{i});
            if (i % 5 == 0) {
                registry.destroy_entity(mine.front());
                mine.erase(mine.begin());
            }
        }
    });

    std::set<Entity> all;
    for (int number = 0; number < 4; ++number) {
        const std::vector<Entity>& mine = left[static_cast<std::size_t>(number)];
        ASSERT_EQ(mine.size(), 800u);
        for (const Entity entity : mine) {
            ASSERT_TRUE(registry.is_valid(entity));
            ASSERT_EQ(registry.get_component<Position>(entity)->x / 1000, number);
        }
        all.insert(mine.begin(), mine.end());
    }
    EXPECT_EQ(all.size(), 3200u);
    EXPECT_EQ(registry.active_entities(), 3200u);
}

}  // namespace
