// What it costs to create entities, to go through them, to look one up and to
// change its components, and how that cost grows with their number.
// "items_per_second" should be about the same with 1,000 entities as with
// 64,000. The loop over two vectors does the same work as the one over
// entities, without the engine.

#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <vector>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;

struct Position {
    float x;
    float y;
};

struct Velocity {
    float x;
    float y;
};

struct Frozen {};

std::vector<Entity> fill(Registry& registry, std::int64_t count) {
    std::vector<Entity> entities;
    entities.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 0; i < count; ++i) {
        entities.push_back(registry.create_entity(Position{0, 0}, Velocity{1, 2}));
    }
    return entities;
}

struct World {
    std::unique_ptr<Registry> registry;
    std::vector<Entity> entities;
};

// The same one in every repetition, because filling it takes longer than
// measuring it.
World& world_with(std::int64_t count) {
    static std::map<std::int64_t, World> worlds;
    World& world = worlds[count];
    if (!world.registry) {
        world.registry = std::make_unique<Registry>();
        world.entities = fill(*world.registry, count);
    }
    return world;
}

void report_entities(benchmark::State& state) { state.SetItemsProcessed(state.iterations() * state.range(0)); }

void create(benchmark::State& state) {
    for ([[maybe_unused]] auto _ : state) {
        state.PauseTiming();
        auto registry = std::make_unique<Registry>();
        state.ResumeTiming();

        benchmark::DoNotOptimize(fill(*registry, state.range(0)).data());

        state.PauseTiming();
        registry.reset();
        state.ResumeTiming();
    }
    report_entities(state);
}

void iterate(benchmark::State& state) {
    const Registry& registry = *world_with(state.range(0)).registry;
    for ([[maybe_unused]] auto _ : state) {
        registry.for_each<Position, Velocity>([](Entity, Position& position, const Velocity& velocity) {
            position.x += velocity.x;
            position.y += velocity.y;
        });
        benchmark::ClobberMemory();
    }
    report_entities(state);
}

void iterate_query(benchmark::State& state) {
    const Query<Position, Velocity> query(*world_with(state.range(0)).registry);
    for ([[maybe_unused]] auto _ : state) {
        query.for_each([](Entity, Position* position, const Velocity* velocity) {
            position->x += velocity->x;
            position->y += velocity->y;
        });
        benchmark::ClobberMemory();
    }
    report_entities(state);
}

void iterate_two_vectors(benchmark::State& state) {
    std::vector<Position> positions(static_cast<std::size_t>(state.range(0)), Position{0, 0});
    const std::vector<Velocity> velocities(positions.size(), Velocity{1, 2});
    for ([[maybe_unused]] auto _ : state) {
        for (std::size_t i = 0; i < positions.size(); ++i) {
            positions[i].x += velocities[i].x;
            positions[i].y += velocities[i].y;
        }
        benchmark::DoNotOptimize(positions.data());
        benchmark::ClobberMemory();
    }
    report_entities(state);
}

void look_up(benchmark::State& state) {
    World& world = world_with(state.range(0));
    std::vector<Entity> entities = world.entities;
    std::shuffle(entities.begin(), entities.end(), std::mt19937(1));
    for ([[maybe_unused]] auto _ : state) {
        for (const Entity entity : entities) {
            benchmark::DoNotOptimize(world.registry->get_component<Position>(entity));
        }
    }
    report_entities(state);
}

// Each entity goes to another table and comes back.
void add_and_remove(benchmark::State& state) {
    World& world = world_with(state.range(0));
    for ([[maybe_unused]] auto _ : state) {
        for (const Entity entity : world.entities) world.registry->add_component(entity, Frozen{});
        for (const Entity entity : world.entities) world.registry->remove_component<Frozen>(entity);
    }
    report_entities(state);
}

void sizes(benchmark::Benchmark* benchmark) {
    benchmark->Arg(1'000)->Arg(64'000)->Unit(benchmark::kMillisecond)->Repetitions(10)->DisplayAggregatesOnly();
}

BENCHMARK(create)->Apply(sizes);
BENCHMARK(iterate)->Apply(sizes);
BENCHMARK(iterate_query)->Apply(sizes);
BENCHMARK(iterate_two_vectors)->Apply(sizes);
BENCHMARK(look_up)->Apply(sizes);
BENCHMARK(add_and_remove)->Apply(sizes);

}  // namespace
