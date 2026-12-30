#include <ecscope/ecs/query.hpp>

#include <ecscope/ecs/registry.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using ecscope::ecs::Archetype;
using ecscope::ecs::component_id;
using ecscope::ecs::DynamicQuery;
using ecscope::ecs::Entity;
using ecscope::ecs::make_any_query;
using ecscope::ecs::make_query;
using ecscope::ecs::make_query_with_without;
using ecscope::ecs::Query;
using ecscope::ecs::Registry;
using namespace ecscope::ecs::filters;

// Each component of a random entity has the number of the entity.
struct A {
    int number;
};
struct B {
    int number;
};
struct C {
    int number;
};
struct D {
    int number;
};
struct E {
    int number;
};

// A set of components, with one bit for each.
constexpr unsigned a = 1, b = 2, c = 4, d = 8, e = 16, all = 31;

template <typename T>
constexpr unsigned bit_of = std::is_same_v<T, A>   ? a
                            : std::is_same_v<T, B> ? b
                            : std::is_same_v<T, C> ? c
                            : std::is_same_v<T, D> ? d
                                                   : e;

class RandomEntities : public testing::Test {
protected:
    static constexpr unsigned seed = 20250917;

    struct Known {
        int number;
        unsigned components;
    };

    RandomEntities() {
        std::mt19937 random(seed);
        for (int number = 0; number < 1000; ++number) {
            const unsigned components = random() & all;
            known_[create(components, number)] = {number, components};
        }
    }

    // What a query with these conditions has to find, in order.
    std::vector<Entity> filter(unsigned required, unsigned forbidden, const std::vector<unsigned>& any) const {
        std::vector<Entity> result;
        for (const auto& [entity, known] : known_) {
            const unsigned components = known.components;
            const bool has_one_of_each_group =
                std::all_of(any.begin(), any.end(), [&](unsigned group) { return (components & group) != 0; });
            if ((components & required) == required && (components & forbidden) == 0 && has_one_of_each_group) {
                result.push_back(entity);
            }
        }
        return result;
    }

    // Every way of going through a query finds the same entities as the filter,
    // each one once and with its own components.
    template <typename... Filters>
    void expect_same(unsigned required, unsigned forbidden = 0, const std::vector<unsigned>& any = {}) const {
        SCOPED_TRACE("seed " + std::to_string(seed));
        const std::vector<Entity> expected = filter(required, forbidden, any);
        const Query<Filters...> query(registry_);

        EXPECT_EQ(sorted(query.entities()), expected);
        EXPECT_EQ(query.count(), expected.size());
        EXPECT_EQ(query.empty(), expected.empty());

        std::vector<Entity> visited;
        query.for_each([&](Entity entity, const auto*... components) {
            visited.push_back(entity);
            (expect_component_of(entity, components), ...);
        });
        EXPECT_EQ(sorted(visited), expected);

        visited.clear();
        auto position = query.iter();
        for (; position.is_valid(); position.advance()) {
            visited.push_back(position.entity());
            std::apply([&](const auto*... components) { (expect_component_of(visited.back(), components), ...); },
                       position.components());
        }
        EXPECT_EQ(sorted(visited), expected);
    }

    void expect_same(const DynamicQuery& query, unsigned required, unsigned forbidden = 0,
                     const std::vector<unsigned>& any = {}) const {
        SCOPED_TRACE("seed " + std::to_string(seed));
        const std::vector<Entity> expected = filter(required, forbidden, any);
        EXPECT_EQ(sorted(query.entities()), expected);
        EXPECT_EQ(query.count(), expected.size());

        std::vector<Entity> visited;
        query.for_each([&visited](Entity entity, void**) { visited.push_back(entity); });
        EXPECT_EQ(sorted(visited), expected);
    }

    template <typename T>
    void expect_component_of(Entity entity, const T* component) const {
        const Known& known = known_.at(entity);
        ASSERT_EQ(component != nullptr, (known.components & bit_of<T>) != 0) << entity;
        if (component != nullptr) {
            EXPECT_EQ(component->number, known.number) << entity;
        }
    }

    // Adds to `visited` the entities of a chunk of up to 7. Its components can
    // be read one after another from the first.
    void visit_chunk(const auto& chunk, std::vector<Entity>& visited) const {
        ASSERT_GT(chunk.count, 0u);
        ASSERT_LE(chunk.count, 7u);
        ASSERT_EQ(chunk.entities.size(), chunk.count);
        const auto [first_a, first_b] = chunk.component_arrays;
        for (std::size_t i = 0; i < chunk.count; ++i) {
            const Entity entity = chunk.entities[i];
            visited.push_back(entity);
            expect_component_of(entity, first_a + i);
            expect_component_of(entity, first_b == nullptr ? nullptr : first_b + i);
        }
    }

    static std::vector<Entity> sorted(std::vector<Entity> entities) {
        std::sort(entities.begin(), entities.end());
        return entities;
    }

    Registry registry_;
    std::map<Entity, Known> known_;

private:
    // Creates the entity with all its components at once.
    Entity create(unsigned components, int number) {
        Entity entity;
        [&]<unsigned... Set>(std::integer_sequence<unsigned, Set...>) {
            ((components == Set ? void(entity = create_with<Set>(number)) : void()), ...);
        }(std::make_integer_sequence<unsigned, all + 1>());
        return entity;
    }

    template <unsigned Set>
    Entity create_with(int number) {
        const auto pick = [number]<typename T>(T) {
            if constexpr ((Set & bit_of<T>) != 0) {
                return std::tuple<T>(T{number});
            } else {
                return std::tuple<>();
            }
        };
        return std::apply([this](auto... components) { return registry_.create_entity(std::move(components)...); },
                          std::tuple_cat(pick(A{}), pick(B{}), pick(C{}), pick(D{}), pick(E{})));
    }
};

TEST_F(RandomEntities, AQueryFindsWhatItsFiltersAskFor) {
    expect_same<A>(a);
    expect_same<A, B>(a | b);
    expect_same<A, B, C, D, E>(all);
    expect_same<ALL<A, B>, C>(a | b | c);
    expect_same<WITH<A>, WITH<D>>(a | d);
    expect_same<>(0);
}

TEST_F(RandomEntities, AQueryLeavesOutWhatNotForbids) {
    expect_same<A, NOT<B>>(a, b);
    expect_same<NOT<B, C>>(0, b | c);
    expect_same<ALL<A, D>, NOT<B, C>>(a | d, b | c);
    expect_same<WITH<A>, WITHOUT<B>, WITHOUT<C>>(a, b | c);
    expect_same<A, NOT<A>>(a, a);
}

TEST_F(RandomEntities, AQueryNeedsOneOfEachAnyGroup) {
    expect_same<ANY<A, B>>(0, 0, {a | b});
    expect_same<C, ANY<A, B>>(c, 0, {a | b});
    expect_same<ANY<A, B>, ANY<D, E>, NOT<C>>(0, c, {a | b, d | e});
    // None of the entities has one of no components.
    expect_same<A, ANY<>>(a, 0, {0});
}

TEST_F(RandomEntities, AnOptionalComponentIsNullWhereItIsMissing) {
    expect_same<A, OPTIONAL<B>>(a);
    expect_same<OPTIONAL<A>, B, OPTIONAL<C>, NOT<D>>(b, d);
}

TEST_F(RandomEntities, ADynamicQueryFindsTheSame) {
    expect_same(DynamicQuery(registry_), 0);
    expect_same(DynamicQuery(registry_).require<A>().require<B>(), a | b);
    expect_same(DynamicQuery(registry_).require<A>().forbid<B>().forbid<C>(), a, b | c);
    expect_same(DynamicQuery(registry_).any<A, B>(), 0, 0, {a | b});
    expect_same(DynamicQuery(registry_).require<C>().any<A, B>().any<D, E>().forbid<A>(), c, a, {a | b, d | e});
    expect_same(DynamicQuery(registry_).require<A>().any_components({}), a, 0, {0});
    expect_same(DynamicQuery(registry_).require<A>().optional_component(component_id<B>()), a);
}

// The pointers come in the order in which the components were asked for, and
// there is one for each of them, also for those that the entity does not have.
TEST_F(RandomEntities, ADynamicQueryHandsOverTheComponentsInOrder) {
    int visited = 0;
    DynamicQuery(registry_)
        .require<C>()
        .optional_component(component_id<A>())
        .forbid<D>()
        .require<B>()
        .for_each([&](Entity entity, void** components) {
            ++visited;
            expect_component_of(entity, static_cast<const C*>(components[0]));
            expect_component_of(entity, static_cast<const A*>(components[1]));
            expect_component_of(entity, static_cast<const B*>(components[2]));
        });
    EXPECT_EQ(visited, static_cast<int>(filter(b | c, d, {}).size()));
    EXPECT_GT(visited, 0);
}

TEST_F(RandomEntities, TheFactoriesMakeTheSameQueries) {
    EXPECT_EQ(sorted((make_query<A, B>(registry_).entities())), filter(a | b, 0, {}));
    EXPECT_EQ(sorted((make_any_query<A, B>(registry_).entities())), filter(0, 0, {a | b}));
    EXPECT_EQ(sorted((make_query_with_without<ALL<A, B>, NOT<C>>(registry_).entities())), filter(a | b, c, {}));
}

TEST_F(RandomEntities, TheChunksOfAQueryAreConsecutiveComponents) {
    std::vector<Entity> visited;
    Query<A, OPTIONAL<B>>(registry_).chunk_size(7).for_each_chunk(
        [&](const auto& chunk) { visit_chunk(chunk, visited); });
    EXPECT_EQ(sorted(visited), filter(a, 0, {}));
}

// An iterator gives the same chunks, and can go one by one between them.
TEST_F(RandomEntities, AnIteratorMixesChunksWithSingleEntities) {
    std::vector<Entity> visited;
    auto position = Query<A, OPTIONAL<B>>(registry_).chunk_size(7).iter();
    while (const auto chunk = position.next_chunk()) {
        visit_chunk(*chunk, visited);
        if (!position.is_valid()) break;
        visited.push_back(position.entity());
        expect_component_of(position.entity(), position.get<A>());
        expect_component_of(position.entity(), position.get<B>());
        position.advance();
    }
    EXPECT_EQ(sorted(visited), filter(a, 0, {}));
}

// For code that works with the tables, as an inspector does.
TEST_F(RandomEntities, TheFilterOfAQueryFindsItsTables) {
    std::vector<Entity> visited;
    const Query<A, NOT<B>> query(registry_);
    registry_.for_each_archetype(query.filter(), [&visited](const Archetype& archetype) {
        EXPECT_TRUE(archetype.has_component<A>());
        EXPECT_FALSE(archetype.has_component<B>());
        visited.insert(visited.end(), archetype.entities().begin(), archetype.entities().end());
    });
    EXPECT_EQ(sorted(visited), filter(a, b, {}));
}

TEST_F(RandomEntities, AQueryReadsTheRegistryEachTimeItIsUsed) {
    const Query<A, B> query(registry_);
    const std::size_t before = query.count();

    std::vector<Entity> added;
    for (int i = 0; i < 100; ++i) added.push_back(registry_.create_entity(A{i}, B{i}));
    EXPECT_EQ(query.count(), before + 100);

    for (int i = 0; i < 50; ++i) registry_.destroy_entity(added[static_cast<std::size_t>(i)]);
    EXPECT_EQ(query.count(), before + 50);
}

TEST_F(RandomEntities, AskingDoesNotTakeMemoryFromTheRegistry) {
    const std::size_t before = registry_.memory_usage();
    for (int i = 0; i < 100; ++i) {
        EXPECT_GT((Query<A, B>(registry_).count()), 0u);
        EXPECT_GT(DynamicQuery(registry_).require<A>().entities().size(), 0u);
    }
    EXPECT_EQ(registry_.memory_usage(), before);
}

TEST(Query, FindsNothingInAnEmptyRegistry) {
    const Registry registry;

    EXPECT_TRUE(Query<A>(registry).empty());
    EXPECT_EQ((Query<A, B>(registry).count()), 0u);
    EXPECT_TRUE((Query<A, NOT<B>>(registry).entities().empty()));
    EXPECT_FALSE(Query<A>(registry).iter().is_valid());
    EXPECT_FALSE(Query<A>(registry).first().is_valid());
    EXPECT_EQ(DynamicQuery(registry).count(), 0u);
}

TEST(Query, CombinesFiltersOnFourEntities) {
    Registry registry;
    registry.create_entity(A{1});
    const Entity two = registry.create_entity(A{2}, B{20});
    const Entity three = registry.create_entity(A{3}, B{30}, C{0});
    const Entity four = registry.create_entity(B{40}, C{0});

    EXPECT_EQ((Query<A, B, NOT<C>>(registry).entities()), std::vector<Entity>{two});
    EXPECT_EQ(Query<C>(registry).entities(), (std::vector<Entity>{three, four}));
}

TEST(Query, FindsOnlyTheEntitiesThatAreLeft) {
    Registry registry;
    std::vector<Entity> entities;
    for (int i = 0; i < 100; ++i) entities.push_back(registry.create_entity(A{i}));
    for (std::size_t i = 0; i < entities.size(); i += 2) registry.destroy_entity(entities[i]);

    int visited = 0;
    Query<A>(registry).for_each([&](Entity entity, const A* component) {
        ++visited;
        EXPECT_TRUE(registry.is_valid(entity));
        EXPECT_EQ(component->number % 2, 1);
    });
    EXPECT_EQ(visited, 50);
}

TEST(Query, CountsSetsThatOverlap) {
    Registry registry;
    for (int i = 0; i < 1000; ++i) {
        const Entity entity = registry.create_entity(A{i});
        if (i % 2 == 0) registry.add_component(entity, B{i});
        if (i % 3 == 0) registry.add_component(entity, C{i});
    }

    EXPECT_EQ(Query<A>(registry).count(), 1000u);
    EXPECT_EQ((Query<A, B>(registry).count()), 500u);
    EXPECT_EQ((Query<A, C>(registry).count()), 334u);
    EXPECT_EQ((Query<A, B, C>(registry).count()), 167u);
}

TEST(Query, SelectsByTheValueOfAComponentInsideTheLoop) {
    Registry registry;
    for (int health = 0; health < 100; ++health) registry.create_entity(A{health});

    int healthy = 0;
    Query<A>(registry).for_each([&healthy](Entity, const A* health) { healthy += health->number > 50 ? 1 : 0; });
    EXPECT_EQ(healthy, 49);
}

TEST(Query, ChangesTheComponentsThroughItsPointers) {
    Registry registry;
    const Entity entity = registry.create_entity(A{1}, B{10});

    Query<A, B>(registry).for_each([](Entity, A* target, const B* amount) { target->number += amount->number; });
    EXPECT_EQ(registry.get_component<A>(entity)->number, 11);

    auto position = Query<A>(registry).iter();
    position.get<A>()->number = 5;
    EXPECT_EQ(registry.get_component<A>(entity)->number, 5);
}

TEST(Query, SingleIsForWhenThereCanOnlyBeOne) {
    Registry registry;
    const Query<A> query(registry);
    EXPECT_EQ(query.try_single(), std::nullopt);
    EXPECT_THROW(query.single(), std::runtime_error);

    const Entity player = registry.create_entity(A{1});
    EXPECT_EQ(query.first(), player);
    EXPECT_EQ(query.single(), player);
    EXPECT_EQ(query.try_single(), player);

    registry.create_entity(A{2}, B{2});
    EXPECT_EQ(query.first(), player);
    EXPECT_EQ(query.try_single(), std::nullopt);
    EXPECT_THROW(query.single(), std::runtime_error);
}

// Only the types of the components matter, so a query does not build any.
class WithoutDefault {
public:
    explicit WithoutDefault(int number)
        : number_(number) {}
    int number() const { return number_; }

private:
    int number_;
};

TEST(Query, AcceptsComponentsThatCannotBeMadeWithoutArguments) {
    Registry registry;
    registry.create_entity(WithoutDefault(7), A{1});

    Query<WithoutDefault, A>(registry).for_each(
        [](Entity, const WithoutDefault* component, const A*) { EXPECT_EQ(component->number(), 7); });
    EXPECT_EQ((Query<WithoutDefault, A>(registry).count()), 1u);
}

TEST(Query, AChunkHasAtLeastOneEntity) {
    const Registry registry;
    EXPECT_THROW(Query<A>(registry).chunk_size(0), std::invalid_argument);
}

// It ends with its table, because the next entities are in another place.
TEST(Query, AChunkHasAllTheEntitiesThatFit) {
    Registry registry;
    for (int i = 0; i < 16; ++i) registry.create_entity(A{i});
    for (int i = 0; i < 3; ++i) registry.create_entity(A{i}, B{i});
    Query<A> query(registry);
    query.chunk_size(7);

    std::multiset<std::size_t> counts;
    query.for_each_chunk([&counts](const auto& chunk) { counts.insert(chunk.count); });
    EXPECT_EQ(counts, (std::multiset<std::size_t>{2, 3, 7, 7}));

    counts.clear();
    auto position = query.iter();
    while (const auto chunk = position.next_chunk()) counts.insert(chunk->count);
    EXPECT_EQ(counts, (std::multiset<std::size_t>{2, 3, 7, 7}));
}

TEST(Query, AnIteratorThrowsAfterTheLastEntityAndAfterAChange) {
    Registry registry;
    registry.create_entity(A{1});
    const Query<A> query(registry);
    auto finished = query.iter();
    finished.advance();

    EXPECT_FALSE(finished.is_valid());
    EXPECT_FALSE(finished.next_chunk().has_value());
    EXPECT_THROW(finished.entity(), std::logic_error);
    EXPECT_THROW(finished.components(), std::logic_error);
    EXPECT_THROW(finished.get<A>(), std::logic_error);
    EXPECT_THROW(finished.advance(), std::logic_error);

    auto lost = query.iter();
    registry.create_entity(A{2});
    EXPECT_THROW(lost.next_chunk(), std::logic_error);
    EXPECT_THROW(lost.entity(), std::logic_error);
    EXPECT_THROW(lost.components(), std::logic_error);
    EXPECT_THROW(lost.get<A>(), std::logic_error);
    EXPECT_THROW(lost.advance(), std::logic_error);
}

TEST(Query, DescribesItself) {
    const Registry registry;
    const std::string a_id = std::to_string(component_id<A>().value());
    const std::string b_id = std::to_string(component_id<B>().value());

    EXPECT_EQ((Query<A, NOT<B>>(registry, "Movement").get_description()),
              "Query 'Movement': all of Signature[" + a_id + "], none of Signature[" + b_id + "]");
    EXPECT_EQ(Query<A>(registry, "Before").named("After").get_description(),
              "Query 'After': all of Signature[" + a_id + "]");
    EXPECT_EQ(DynamicQuery(registry).any<A>().named("Targets").get_description(),
              "Query 'Targets': any of Signature[" + a_id + "]");
    EXPECT_EQ(Query<>(registry, "All").get_description(), "Query 'All': every entity");
}

}  // namespace

// A function of a template is only compiled when somebody calls it. This
// compiles all of them, except those that are templates themselves.
template class ecscope::ecs::Query<A, OPTIONAL<B>>;
template class ecscope::ecs::QueryIterator<A, B>;
