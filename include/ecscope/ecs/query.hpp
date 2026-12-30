#pragma once

// Queries find the entities that have some components and lack others.
//
//   Query<Position, filters::NOT<Frozen>> query(registry);
//   query.for_each([](Entity entity, Position* position) { ... });
//
// DynamicQuery does the same when the components are chosen while the program
// runs. Neither keeps a result: each time that a query is used, it looks at the
// signature of each archetype and goes through those that fit.

#include <ecscope/core/id.hpp>
#include <ecscope/core/types.hpp>
#include <ecscope/ecs/archetype.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/ecs/entity.hpp>
#include <ecscope/ecs/registry.hpp>
#include <ecscope/ecs/signature.hpp>

#include <algorithm>
#include <concepts>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace ecscope::ecs {

// What a query can ask of an entity. A component by itself means WITH.
namespace filters {

// It has all of them.
template <Component... Components>
struct ALL {};

// It has one or more of them. They are not handed over, because the query does
// not know which ones.
template <Component... Components>
struct ANY {};

// It has none of them.
template <Component... Components>
struct NOT {};

// It has this one.
template <Component T>
struct WITH {};

// It does not have this one.
template <Component T>
using WITHOUT = NOT<T>;

// It may have this one. The query hands over a null pointer when it does not.
template <Component T>
struct OPTIONAL {};

}  // namespace filters

// The archetypes that a query goes through.
struct ArchetypeFilter {
    ComponentSignature required;          // They have all of these,
    ComponentSignature forbidden;         // none of these
    std::vector<ComponentSignature> any;  // and one or more of each of these groups.

    bool operator()(const ComponentSignature& signature) const noexcept {
        return signature.is_superset_of(required) && !signature.intersects(forbidden) &&
               std::all_of(any.begin(), any.end(),
                           [&signature](const ComponentSignature& group) { return signature.intersects(group); });
    }

    // As in "all of Signature[0,1], none of Signature[2]"
    std::string to_string() const;
};

namespace detail {

// Types without any object of them: a component may have no default constructor.
template <typename... Types>
using TypeList = std::tuple<std::type_identity<Types>...>;

// What a filter adds to the query and the components that the query hands over
// because of it. The general case is a component by itself.
template <typename T>
struct QueryPart {
    using Components = TypeList<T>;
    static void add_to(ArchetypeFilter& filter) { filter.required.set<T>(); }
};
template <typename T>
struct QueryPart<filters::WITH<T>> : QueryPart<T> {};
template <typename... Ts>
struct QueryPart<filters::ALL<Ts...>> {
    using Components = TypeList<Ts...>;
    static void add_to(ArchetypeFilter& filter) { filter.required |= make_signature<Ts...>(); }
};
template <typename... Ts>
struct QueryPart<filters::NOT<Ts...>> {
    using Components = TypeList<>;
    static void add_to(ArchetypeFilter& filter) { filter.forbidden |= make_signature<Ts...>(); }
};
template <typename... Ts>
struct QueryPart<filters::ANY<Ts...>> {
    using Components = TypeList<>;
    static void add_to(ArchetypeFilter& filter) { filter.any.push_back(make_signature<Ts...>()); }
};
template <typename T>
struct QueryPart<filters::OPTIONAL<T>> {
    using Components = TypeList<T>;
    static void add_to(ArchetypeFilter&) {}
};

template <typename T>
constexpr bool is_all = false;
template <typename... Ts>
constexpr bool is_all<filters::ALL<Ts...>> = true;
template <typename T>
constexpr bool is_not = false;
template <typename... Ts>
constexpr bool is_not<filters::NOT<Ts...>> = true;

std::vector<Entity> find_entities(const Registry& registry, const ArchetypeFilter& filter);
usize count_entities(const Registry& registry, const ArchetypeFilter& filter);

}  // namespace detail

// Consecutive entities of an archetype. component_arrays has the address of the
// first component of each type, and those of the other entities come after it.
// It is null if the component is optional and the archetype does not have it.
template <typename... Components>
struct QueryChunk {
    std::span<const Entity> entities;
    std::tuple<Components*...> component_arrays;
    usize count;

    QueryChunk(const Archetype& archetype, usize first, usize size)
        : entities(archetype.entities().subspan(first, size))
        , component_arrays(archetype.component<Components>(first)...)
        , count(size) {}
};

// Goes through the entities of a query one by one, or in chunks, for a loop
// that cannot be a function given to for_each().
//
// It does not keep the registry from changing. After a change of structure it
// has lost its place, and its functions throw std::logic_error, as they do
// after the last entity. is_valid() is for the end and does not see the change.
template <typename... Components>
class QueryIterator {
private:
    const Registry* registry_;
    u64 structure_version_;
    usize chunk_size_;
    std::vector<const Archetype*> archetypes_;  // Only those that have entities
    usize archetype_ = 0;
    usize row_ = 0;

public:
    QueryIterator(const Registry& registry, const ArchetypeFilter& filter, usize chunk_size)
        : registry_(&registry)
        , structure_version_(registry.structure_version())
        , chunk_size_(chunk_size) {
        registry.for_each_archetype(filter, [this](const Archetype& archetype) {
            if (!archetype.empty()) archetypes_.push_back(&archetype);
        });
    }

    // Whether there is an entity
    bool is_valid() const noexcept { return archetype_ < archetypes_.size(); }

    void advance() { skip(1); }

    Entity entity() const { return archetype().entities()[row_]; }

    // A pointer to each component of the entity
    std::tuple<Components*...> components() const { return {archetype().template component<Components>(row_)...}; }

    template <Component T>
    T* get() const {
        static_assert((std::same_as<T, Components> || ...), "The query does not hand over that component");
        return archetype().template component<T>(row_);
    }

    // The following entities, as many as are together in memory up to the size
    // of the chunks, and moves past them. Nothing after the last one.
    std::optional<QueryChunk<Components...>> next_chunk() {
        if (!is_valid()) return std::nullopt;
        const usize count = std::min(chunk_size_, archetype().entity_count() - row_);
        const QueryChunk<Components...> chunk(archetype(), row_, count);
        skip(count);
        return chunk;
    }

private:
    const Archetype& archetype() const {
        if (!is_valid()) throw std::logic_error("The query has no more entities");
        if (registry_->structure_version() != structure_version_) {
            throw std::logic_error("The registry has changed, and the iterator of the query cannot go on");
        }
        return *archetypes_[archetype_];
    }

    void skip(usize entities) {
        const usize end = archetype().entity_count();
        row_ += entities;
        if (row_ < end) return;
        ++archetype_;
        row_ = 0;
    }
};

// The entities that pass all the filters. The components of the filters, except
// those of ANY and NOT, are handed over as pointers in the order in which they
// are written.
template <typename... Filters>
class Query {
private:
    using Components = decltype(std::tuple_cat(typename detail::QueryPart<Filters>::Components{}...));

    const Registry* registry_;
    ArchetypeFilter filter_;
    std::string name_;
    usize chunk_size_ = 256;

public:
    // The name is for get_description().
    explicit Query(const Registry& registry, std::string name = "")
        : registry_(&registry)
        , name_(std::move(name)) {
        (detail::QueryPart<Filters>::add_to(filter_), ...);
    }

    Query& named(std::string name) {
        name_ = std::move(name);
        return *this;
    }

    // The entities that a chunk has at most
    Query& chunk_size(usize size) {
        if (size == 0) throw std::invalid_argument("A chunk has one entity or more");
        chunk_size_ = size;
        return *this;
    }

    std::vector<Entity> entities() const { return detail::find_entities(*registry_, filter_); }
    usize count() const { return detail::count_entities(*registry_, filter_); }
    bool empty() const { return count() == 0; }

    // Calls function(entity, component*...) for each entity.
    void for_each(auto&& function) const { visit_entities(function, Components{}); }

    // Calls function(chunk) with a QueryChunk of the same components.
    void for_each_chunk(auto&& function) const { visit_chunks(function, Components{}); }

    auto iter() const { return make_iterator(Components{}); }

    // Any of the entities, or an ID that is not valid if there is none
    Entity first() const {
        const auto iterator = iter();
        return iterator.is_valid() ? iterator.entity() : Entity::invalid();
    }

    // The entity of a query that can only find one, as the player or the
    // camera. If there is none or more than one, single() throws
    // std::runtime_error and try_single() gives nothing.
    Entity single() const {
        const std::optional<Entity> entity = try_single();
        if (!entity) throw std::runtime_error(get_description() + " does not find exactly one entity");
        return *entity;
    }
    std::optional<Entity> try_single() const { return count() == 1 ? std::optional(first()) : std::nullopt; }

    const ArchetypeFilter& filter() const noexcept { return filter_; }
    std::string get_description() const { return "Query '" + name_ + "': " + filter_.to_string(); }

private:
    template <typename... Ts>
    void visit_entities(auto& function, detail::TypeList<Ts...>) const {
        static_assert(std::is_invocable_v<decltype(function), Entity, Ts*...>,
                      "The function has to accept an Entity and a pointer to each component");
        registry_->for_each_archetype(filter_, [&function](const Archetype& archetype) {
            const std::span<const Entity> entities = archetype.entities();
            [&](Ts*... components) {
                for (usize row = 0; row < entities.size(); ++row) {
                    function(entities[row], (components != nullptr ? components + row : nullptr)...);
                }
            }(archetype.components<Ts>()...);
        });
    }

    template <typename... Ts>
    void visit_chunks(auto& function, detail::TypeList<Ts...>) const {
        registry_->for_each_archetype(filter_, [this, &function](const Archetype& archetype) {
            const usize count = archetype.entity_count();
            for (usize row = 0; row < count; row += chunk_size_) {
                function(QueryChunk<Ts...>(archetype, row, std::min(chunk_size_, count - row)));
            }
        });
    }

    template <typename... Ts>
    QueryIterator<Ts...> make_iterator(detail::TypeList<Ts...>) const {
        return QueryIterator<Ts...>(*registry_, filter_, chunk_size_);
    }
};

// A query whose components are chosen while the program runs.
class DynamicQuery {
private:
    const Registry* registry_;
    ArchetypeFilter filter_;
    std::vector<core::ComponentID> components_;  // Those that it hands over
    std::string name_;

public:
    explicit DynamicQuery(const Registry& registry)
        : registry_(&registry) {}

    // Each one adds a condition to those that there were.
    DynamicQuery& require_component(core::ComponentID component_id);
    DynamicQuery& forbid_component(core::ComponentID component_id);
    DynamicQuery& any_components(const std::vector<core::ComponentID>& component_ids);
    DynamicQuery& optional_component(core::ComponentID component_id);

    template <Component T>
    DynamicQuery& require() {
        return require_component(component_id<T>());
    }

    template <Component T>
    DynamicQuery& forbid() {
        return forbid_component(component_id<T>());
    }

    template <Component... Components>
    DynamicQuery& any() {
        return any_components({component_id<Components>()...});
    }

    DynamicQuery& named(std::string name);

    std::vector<Entity> entities() const { return detail::find_entities(*registry_, filter_); }
    usize count() const { return detail::count_entities(*registry_, filter_); }

    // Calls function(entity, components) for each entity. components[0] points
    // to the first component that was required or optional, components[1] to
    // the second... Those that the entity does not have are null.
    void for_each(const std::function<void(Entity, void**)>& function) const;

    std::string get_description() const { return "Query '" + name_ + "': " + filter_.to_string(); }
};

template <Component... Components>
Query<Components...> make_query(const Registry& registry) {
    return Query<Components...>(registry);
}

// make_query_with_without<filters::ALL<Position>, filters::NOT<Frozen>>(registry)
template <typename Required, typename Forbidden>
    requires detail::is_all<Required> && detail::is_not<Forbidden>
Query<Required, Forbidden> make_query_with_without(const Registry& registry) {
    return Query<Required, Forbidden>(registry);
}

template <Component... Components>
Query<filters::ANY<Components...>> make_any_query(const Registry& registry) {
    return Query<filters::ANY<Components...>>(registry);
}

}  // namespace ecscope::ecs
