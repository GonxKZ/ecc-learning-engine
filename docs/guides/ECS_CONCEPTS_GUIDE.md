# Understanding ECS with ECScope

An entity-component-system, or ECS, is a way of organizing the objects of a game or of a simulation. This guide explains the idea and how it is used in ECScope. All its code is in [one test file](../../tests/ecs/ecs_concepts_guide_test.cpp), which is compiled and run with every change.

How the engine does it inside is in [another page](../architecture/ECS_SYSTEM.md).

## What works today

| Part | State |
|---|---|
| Entities and components | They work, with as many entities as fit in memory and up to 256 types of component |
| Queries | They work |
| Systems | A system is a function that the program calls, as in this guide. `SystemManager`, which should choose the order and use several threads, runs nothing yet |
| Events, and entities that have a parent | The engine has nothing for them yet. This guide does both with components |

## What an ECS is

A common way of describing the objects of a game is a hierarchy of classes:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#inheritance -->
```cpp
class GameObject {
public:
    virtual ~GameObject() = default;
    virtual void update(float seconds) = 0;
    virtual void render() const = 0;  // What does an object that is not seen do here?
};

class Car : public GameObject {
    float x_ = 0;

public:
    void update(float seconds) override { x_ += 20 * seconds; }  // And a parked car?
    void render() const override {}
};
```

It works while each object is one thing. Then comes a door that opens, an enemy that can be driven as a car or a light that nobody sees but moves, and each one needs code from two branches of the tree. An ECS does not say what an object is, only what it has:

- An **entity** is an ID. It has no data and no code.
- A **component** is a small structure with data: a position, a velocity, the health.
- A **system** is code that goes through the entities that have some components and changes them.

A car is an entity with a position and a velocity. A parked car is the same entity without the velocity, and the system that moves things no longer finds it.

### Components

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#components -->
```cpp
struct Position {
    float x, y;
};
struct Velocity {
    float x, y;  // For each second
};
struct Health {
    int current, maximum;
    bool is_alive() const { return current > 0; }
};
struct Player {};  // Without data, only to tell some entities from the others
```

A component can have functions that only look at its own data, such as `is_alive()`. What needs other components, or other entities, goes in a system.

ECScope copies components byte by byte, so they have to be types that allow it. `std::string` and `std::vector` do not, and the compiler says so. A text can be an array of characters or the number of a line in a table that the program keeps apart.

### Entities

All the entities of a world are in a registry, which gives them their IDs:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#entities -->
```cpp
Registry registry;
const Entity player = registry.create_entity(Position{100, 100}, Health{100, 100}, Player{});
const Entity bullet = registry.create_entity(Position{100, 100}, Velocity{500, 0});

registry.destroy_entity(bullet);
const Entity enemy = registry.create_entity(Position{300, 100}, Health{50, 50});

const bool same_index = enemy.index == bullet.index;               // true
const bool bullet_exists = registry.is_valid(bullet);              // false
const Position* where = registry.get_component<Position>(bullet);  // null
```

An ID has two numbers: the index, which is used again when the entity is destroyed, and the generation, which grows each time that this happens. That is why the ID of the bullet does not lead to the enemy, and why it can be kept anywhere without knowing if the bullet still exists.

### Systems

This is the system that moves things:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#move -->
```cpp
void move(Registry& registry, float seconds) {
    registry.for_each<Position, Velocity>([seconds](Entity, Position& position, const Velocity& velocity) {
        position.x += velocity.x * seconds;
        position.y += velocity.y * seconds;
    });
}
```

`for_each()` receives the types of component and calls the function with each entity that has all of them. An entity can have others too, so this moves bullets, cars and players alike.

Another system changes the velocity of those that somebody controls:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#steer -->
```cpp
struct Joystick {
    float x, y;  // From -1 to 1
};

void steer(Registry& registry) {
    registry.for_each<Joystick, Velocity>(
        [](Entity, const Joystick& joystick, Velocity& velocity) { velocity = {joystick.x * 100, joystick.y * 100}; });
}
```

None of the two knows the other. What joins them is that one writes `Velocity` and the other reads it.

## Looking for entities

A query can also ask that a component is missing, or accept one of several. In a world with 100 entities that have a position and a velocity, 50 with a position and health, and 10 with the three:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#queries -->
```cpp
const Query<Position, Velocity> moving(registry);                  // They have both: 110
const Query<Position, filters::NOT<Velocity>> still(registry);     // Only the first one: 50
const Query<filters::ANY<Velocity, Health>> either(registry);      // One of them, or both: 160
const Query<Velocity, filters::OPTIONAL<Health>> maybe(registry);  // The second may be missing: 110

int without_health = 0;
maybe.for_each([&without_health](Entity, Velocity*, const Health* health) {
    if (health == nullptr) ++without_health;  // 100 of them
});
```

The function of a query receives pointers, because with `OPTIONAL` there may be nothing to point to. A query does not keep its result, so it can be made once and used in every frame.

## Adding and removing components

The components of an entity can change at any time:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#change -->
```cpp
Registry registry;
const Entity entity = registry.create_entity(Position{0, 0});

registry.add_component(entity, Velocity{10, 0});   // Position and Velocity
registry.add_component(entity, Health{100, 100});  // Position, Velocity and Health
registry.add_component(entity, Health{80, 100});   // The same three, with less health
registry.remove_component<Velocity>(entity);       // Position and Health
```

The registry keeps the entities that have the same types of component together, in a table with one array for each type:

```text
Position, Velocity            Position, Health
  entity    │  7 │  2 │  9 │    entity    │  4 │  1 │
  Position  │ p7 │ p2 │ p9 │    Position  │ p4 │ p1 │
  Velocity  │ v7 │ v2 │ v9 │    Health    │ h4 │ h1 │
```

This is what makes the loops fast. `move()` goes through three arrays in order and does not load the health of anybody, nor asks each entity what it has.

It also has a price: adding or removing a component copies the others to another table. It is a good way to say that an enemy has died or that the player has picked up a weapon. For something that changes in every frame, a value inside a component is better.

## Changing the world inside a loop

Creating or destroying entities, and adding or removing components, moves the tables that a loop is reading. ECScope does not allow it: inside `for_each()` those functions throw `std::logic_error`. The way to do it is to keep the entities and change them when the loop has ended:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#remove_dead -->
```cpp
void remove_dead(Registry& registry) {
    std::vector<Entity> dead;
    registry.for_each<Health>([&dead](Entity entity, const Health& health) {
        if (!health.is_alive()) dead.push_back(entity);
    });
    for (const Entity entity : dead) registry.destroy_entity(entity);
}
```

For the same reason, a pointer to a component is only valid until one of those changes. Keep the entity, and ask for the component again.

## A frame

A program calls its systems in order, and the order matters:

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#frame -->
```cpp
void run_frame(Registry& registry, float seconds) {
    steer(registry);
    move(registry, seconds);
    place_children(registry);
    for (const auto& [entity, other] : find_collisions(registry)) {
        registry.add_component(entity, Damage{10});
        registry.add_component(other, Damage{10});
    }
    apply_damage(registry);
    remove_dead(registry);
}
```

If `move()` went before `steer()`, the player would see each order one frame late. If the children were placed before moving their parents, they would always be behind.

[`ecscope_minimal`](../../src/app/minimal/main.cpp) is a whole program with one system. The rest of this section has the other functions of the frame.

### Collisions

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#collisions -->
```cpp
struct Circle {
    float radius;
};

// The pairs of circles that touch, if one of the two moves
std::vector<std::pair<Entity, Entity>> find_collisions(const Registry& registry) {
    std::vector<std::pair<Entity, Entity>> collisions;
    registry.for_each<Position, Circle, Velocity>(
        [&](Entity entity, const Position& position, const Circle& circle, const Velocity&) {
            registry.for_each<Position, Circle>(
                [&](Entity other, const Position& other_position, const Circle& other_circle) {
                    if (other == entity) return;
                    // Two that move find each other. This keeps the pair only once.
                    if (other < entity && registry.has_component<Velocity>(other)) return;

                    const float x = other_position.x - position.x;
                    const float y = other_position.y - position.y;
                    const float reach = circle.radius + other_circle.radius;
                    if (x * x + y * y < reach * reach) collisions.emplace_back(entity, other);
                });
        });
    return collisions;
}
```

Each entity that moves is compared with all the others. When both move, the first one finds the second and later the second finds the first, and without the comparison of IDs each crash would count twice.

It returns the list, and does not change anything, because it is inside a loop. It also compares every pair, so with many entities it is slow. The second exercise is about that.

### Entities that follow others

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#children -->
```cpp
struct Parent {
    Entity entity;
};
struct Offset {
    float x, y;  // From the parent
};

void place_children(Registry& registry) {
    registry.for_each<Position, Parent, Offset>(
        [&registry](Entity, Position& position, const Parent& parent, const Offset& offset) {
            const Position* origin = registry.get_component<Position>(parent.entity);
            if (origin != nullptr) position = {origin->x + offset.x, origin->y + offset.y};
        });
}
```

The place of the child with respect to its parent is one component, and its place in the world is another one that is calculated in each frame. If there was only one, the position of the parent would be added to it again and again, and the child would fly away.

If the parent is destroyed, the child stays where it was. This is enough for one level: with grandchildren, the loop can place them before their own parent, because it does not follow any order.

### Events

<!-- snippet: tests/ecs/ecs_concepts_guide_test.cpp#damage -->
```cpp
struct Damage {
    int points;
};

void apply_damage(Registry& registry) {
    registry.for_each<Damage, Health>(
        [](Entity, const Damage& damage, Health& health) { health.current -= damage.points; });
    for (const Entity entity : registry.get_entities_with<Damage>()) registry.remove_component<Damage>(entity);
}
```

A component that lasts one frame can say that something has happened. The system that finds the collisions does not know what a crash does, and another one can add damage for a fall. An entity can only have one component of each type, so if it receives two hits in the same frame the second takes the place of the first. If both have to count, add the points to the component that is already there.

## Common mistakes

**Components with behavior.** An `update()` inside a component needs the registry to reach the rest, and then each component depends on all the others.

**Components that are too small.** `X`, `Y` and `Z` as three components are always used together, and it takes more to write, and to find them, than a `Position` with the three. Separate what is used by different systems.

**One that is added and removed all the time.** A `Visible` component that comes and goes in every frame moves all the others with it. A `bool` inside a component does not.

**Two systems that write the same.** If one adds to a position and another one limits it, the result depends on the order and it is difficult to know who is wrong. In this guide only `move()` and `place_children()` write `Position`, and the second only for entities that have a parent.

## How to measure it

This builds the measurements of the registry, with a loop over two vectors that does the same work without it:

```sh
cmake --preset release -DECSCOPE_BUILD_BENCHMARKS=ON
cmake --build --preset release --target ecscope_ecs_benchmarks
./build/release/bin/ecscope_ecs_benchmarks --benchmark_enable_random_interleaving=true
```

Look at `items_per_second`, which is the number of entities for each second. The times depend on the machine, so this guide has none.

## Exercises

**Particles.** Make a system that takes time from the life of each particle, another one that destroys those that have none left, and another one that creates new ones. When a particle is half way, its color should have faded by half.

**A grid for the collisions.** Put each entity in a cell of a grid according to its position, and compare it only with those in its cell and in the eight around it. It has to find the same pairs as `find_collisions()`, and a test can check it with entities placed at random.

**Components that need others.** A `Velocity` is useless without a `Position`. Write a function that receives a registry and returns the entities that have one and not the other, with a query.
