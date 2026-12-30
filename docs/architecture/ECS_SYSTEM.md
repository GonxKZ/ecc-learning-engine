# How the ECS of ECScope works

This page explains how the engine keeps entities and components, what can be done with them and what it costs. For the idea of an ECS and how to write a game with it, start with [Understanding ECS with ECScope](../guides/ECS_CONCEPTS_GUIDE.md).

The code of this page is in [one test file](../../tests/ecs/ecs_system_page_test.cpp), which is compiled and run with every change, except the system, which has [its own](../../tests/ecs/system_test.cpp).

## What works and what does not

| Part | State |
|---|---|
| `Registry` | Works: creates, changes, finds and destroys entities, with one ID each |
| `Query` and `DynamicQuery` | Work |
| `System` | Works for one system that the program initializes and runs |
| `SystemManager` and `SystemScheduler` | Accept systems and run none. They compile, and have to be repaired |
| Events and resources | `context.events()` and `context.resources()` are only declared, and must not be called |
| Parents and children, saving a world to a file, an inspector | There is nothing in the build yet |

## The parts

| Header, in `ecscope/ecs/` | What it has |
|---|---|
| [`entity.hpp`](../../include/ecscope/ecs/entity.hpp) | The ID of an entity |
| [`component.hpp`](../../include/ecscope/ecs/component.hpp) | What a type needs to be a component |
| [`signature.hpp`](../../include/ecscope/ecs/signature.hpp) | A set of types of component, with one bit for each |
| [`entity_directory.hpp`](../../include/ecscope/ecs/entity_directory.hpp) | Which IDs exist, and where each entity is |
| [`archetype.hpp`](../../include/ecscope/ecs/archetype.hpp) | The table of the entities that have the same types |
| [`registry.hpp`](../../include/ecscope/ecs/registry.hpp) | All the tables and the directory. It is what a program uses |
| [`query.hpp`](../../include/ecscope/ecs/query.hpp) | Looking for entities |
| [`system.hpp`](../../include/ecscope/ecs/system.hpp) | The base class of the systems |

## Entities

An ID has 64 bits: an index of 32 and a generation of 32. Each registry gives out its own, from index 0 and generation 1.

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#generations -->
```cpp
Registry registry;
const Entity first = registry.create_entity();   // EntityID(0:1)
const Entity second = registry.create_entity();  // EntityID(1:1)
registry.destroy_entity(first);
const Entity third = registry.create_entity();  // EntityID(0:2)
```

The index is a position in the directory, which has the generation that is valid now, the table of the entity and its row. With an ID, the registry reads that position and compares the generation, so an old ID is recognized without looking for anything.

The indexes that are free form a list inside the directory itself, so destroying an entity does not need memory and cannot fail. An index that has gone through its 4,294,967,295 generations is not used again: starting over would make valid the ID of an entity destroyed long ago.

## Components

A component is copied as bytes, and its type has to allow it. The concept `Component` checks it when compiling:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#component -->
```cpp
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
```

It can have any size and any alignment. If it has no data, it marks the entities that have it.

A program can use 256 types. Each one gets its number the first time that it is used, so the same type can have another number in another run, and the numbers are not for a file. The type number 257 throws `std::length_error` with the limit in its message.

## Tables

An archetype is a set of types and a table: one array with the entities, and one for each type, all in the same order. A signature leads to its archetype through a hash table.

Adding a `Velocity` to the entity 2 takes it to another table, and the last row fills its place:

```text
         Position                 Position, Velocity

before   entity   │ 7 │ 2 │ 9 │   entity   │ 4 │
         Position │ a │ b │ c │   Position │ d │
                                  Velocity │ s │

after    entity   │ 7 │ 9 │       entity   │ 4 │ 2 │
         Position │ a │ c │       Position │ d │ b │
                                  Velocity │ s │ t │
```

It goes in this order:

1. Find the table, or create it.
2. Make room for one more row. This, and creating the table, are the only steps that can fail. If there is no memory, the function throws `std::bad_alloc` and the entities are as they were.
3. Copy to the new row the components that both tables have, and then the new one.
4. Remove the old row.
5. Write the new place of the entity in the directory.
6. Free the blocks that the table has outgrown. They wait until the end because the value to add can be in one of them, as when an entity gets a copy of the component of another one.

The array of the entities starts with room for 16, and each of the others with 1 KB, or with one component if it is larger. An array doubles when it is full, and keeps its memory until `clear()`. [The decision to store it like this](../decisions/0002-archetype-storage.md) says what else was considered.

## How long a pointer is valid

The structure of a registry is which entities there are and which types each one has. `create_entity()`, `destroy_entity()`, `add_component()`, `remove_component()` and `clear()` change it, and then all the pointers and references to components stop being valid, also those of other entities:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#pointers -->
```cpp
Registry registry;
const Entity entity = registry.create_entity(Position{1, 2});

Position* position = registry.get_component<Position>(entity);
position->x = 10;                                     // Correct
registry.create_entity(Position{3, 4});               // The table may move
position = registry.get_component<Position>(entity);  // So it has to be asked for again
```

The same goes for the archetypes and for their lists of entities, `Archetype::entities()` and the `entities` of a chunk. An `Entity` can be kept.

Changing the value of a component is not a change of structure, not even with `add_component()` if the entity already has one of that type.

For the same reason the structure cannot change inside `for_each()`, `for_each_chunk()` or `for_each_archetype()`. Those functions throw `std::logic_error` and change nothing:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#rejected -->
```cpp
try {
    registry.for_each<Position>([&registry](Entity visited, Position&) { registry.destroy_entity(visited); });
} catch (const std::logic_error& error) {
    message = error.what();
}
```

Keep the entities in a vector and change them after the loop.

`structure_version()` is another number after each change, also after one that finds no memory, because some tables may have moved before it failed. The iterators of the queries use it to know that they have lost their place, and a program can do the same with its own pointers.

## Queries

A `Query` is written with the types that it needs, or with these filters:

| Filter | The entity | What the function receives |
|---|---|---|
| `T`, `WITH<T>` | has it | a pointer |
| `ALL<T, U>` | has all of them | a pointer to each one |
| `NOT<T, U>`, `WITHOUT<T>` | has none of them | nothing |
| `ANY<T, U>` | has one or more | nothing |
| `OPTIONAL<T>` | may have it | a pointer, or null |

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#query -->
```cpp
const Query<Position, Velocity, filters::NOT<Frozen>> moving(registry, "Moving");

moving.for_each([](Entity, Position* position, const Velocity* velocity) {
    position->x += velocity->x;
    position->y += velocity->y;
});
```

There are two more ways of going through the same entities. In chunks, for a loop that works with the arrays:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#chunks -->
```cpp
moving.for_each_chunk([](const auto& chunk) {
    const auto [positions, velocities] = chunk.component_arrays;
    for (std::size_t i = 0; i < chunk.count; ++i) {
        positions[i].x += velocities[i].x;
        positions[i].y += velocities[i].y;
    }
});
```

And with an iterator, for a loop that cannot be a function:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#iterator -->
```cpp
for (auto it = moving.iter(); it.is_valid(); it.advance()) {
    const auto [position, velocity] = it.components();
    position->x += velocity->x;
    position->y += velocity->y;
}
```

The registry does not know that an iterator exists, so it does not reject the changes. If the structure changes, it is the iterator that throws `std::logic_error` the next time that it is used.

When the types are not known until the program runs, as in a tool or a script, there is `DynamicQuery`:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#dynamic -->
```cpp
DynamicQuery moving(registry);
moving.require<Position>().require<Velocity>().forbid<Frozen>();

moving.for_each([](Entity, void** components) {
    auto* position = static_cast<Position*>(components[0]);
    const auto* velocity = static_cast<const Velocity*>(components[1]);
    position->x += velocity->x;
    position->y += velocity->y;
});
```

No query keeps its result. Using one looks at the signature of each table, and there are as many as different sets of components, not as entities.

## Systems

A system is a class with an `update()` that receives the registry and the time:

<!-- snippet: tests/ecs/system_test.cpp#system -->
```cpp
class Movement final : public System {
public:
    Movement()
        : System("Movement") {}
    void update(const SystemContext& context) override {
        const auto seconds = static_cast<float>(context.delta_time());
        context.registry().for_each<Position, Velocity>(
            [seconds](Entity, Position& position, const Velocity& velocity) { position.x += velocity.x * seconds; });
    }
};
```

`context.create_query<Position, filters::NOT<Velocity>>()` makes a query in the registry of the context. Until `SystemManager` runs the systems, a program has to call `initialize()` and `execute_internal()` itself, as the test does, or use functions as in the guide.

## Threads

Any number of threads can read, go through the entities and use queries at the same time. One can also write to a component, if no other thread is using that same one. The structure can only change when no other thread is using the registry, and for that the program needs its own lock. [The tests](../../tests/ecs/registry_threads_test.cpp) do these things, and CI runs them with ThreadSanitizer.

A registry cannot be copied or moved, because queries and systems keep its address. `get_registry()` gives one for the whole program, which is created the first time that it is asked for, even if several threads ask at once.

## Memory

A registry takes the memory of its entities and components from the `std::pmr::memory_resource` that it is given, or from `new` if it is given none:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#memory -->
```cpp
std::pmr::monotonic_buffer_resource level_memory;
Registry level("Level 1", &level_memory);
for (int i = 0; i < 1000; ++i) level.create_entity(Position{}, Velocity{});

const ECSMemoryStats stats = level.get_memory_statistics();
// stats.component_bytes is 1000 * (sizeof(Position) + sizeof(Velocity)), and
// stats.reserved_bytes is what the registry has asked level_memory for.
```

`generate_memory_report()` has the same figures as a text. They are counted, not estimated.

## What each operation costs

| Operation | What it does |
|---|---|
| `is_valid()`, `has_component()`, `get_component()` | Reads one position of the directory and one of the table. The number of entities does not matter |
| `create_entity()` | Finds the table and adds a row. When the table grows it copies what it has, fewer than two copies for each entity in total |
| `destroy_entity()` | Copies the last row to the place of the one that goes |
| `add_component()`, `remove_component()` | Copies the components of the entity to another table, and the last row to its place |
| `for_each()`, in the registry and in a query | Looks at the signature of each table and calls the function with each entity of those that fit |
| `count()` | Looks at the signature of each table, and adds the sizes of those that fit |

`ecscope_ecs_benchmarks` measures the main ones with 1,000 and with 64,000 entities, next to a loop over two vectors that does the same work without the engine:

```sh
cmake --preset release -DECSCOPE_BUILD_BENCHMARKS=ON
cmake --build --preset release --target ecscope_ecs_benchmarks
./build/release/bin/ecscope_ecs_benchmarks --benchmark_enable_random_interleaving=true
```

The [build guide](../build-system/BUILD_AND_SETUP.md) says how to compare two measurements.

## Looking inside

A program can go through the tables. This function writes what each one has:

<!-- snippet: tests/ecs/ecs_system_page_test.cpp#tables -->
```cpp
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
```
