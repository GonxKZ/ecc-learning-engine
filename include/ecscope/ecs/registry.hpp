#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/ecs/archetype.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/ecs/entity.hpp>
#include <ecscope/ecs/entity_directory.hpp>
#include <ecscope/ecs/signature.hpp>

#include <atomic>
#include <concepts>
#include <cstring>
#include <initializer_list>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ecscope::ecs {

// What a registry holds and the memory it takes. Everything is counted.
struct ECSMemoryStats {
    usize total_entities_created{0};   // Since the registry was created or cleared
    usize active_entities{0};          // Those that have not been destroyed
    usize total_archetypes{0};         // Different sets of components, also those without entities now
    usize active_component_arrays{0};  // One for each type of each archetype
    usize component_bytes{0};          // What the components of the entities take
    usize reserved_bytes{0};           // Those, the entities, their index and the room to grow
};

namespace detail {

// A memory resource that passes every request on to another one and counts the
// bytes in use.
class CountingResource final : public std::pmr::memory_resource {
private:
    std::pmr::memory_resource* upstream_;
    usize bytes_in_use_ = 0;

public:
    explicit CountingResource(std::pmr::memory_resource* upstream) noexcept
        : upstream_(upstream) {}

    usize bytes_in_use() const noexcept { return bytes_in_use_; }

private:
    void* do_allocate(usize bytes, usize alignment) override {
        void* block = upstream_->allocate(bytes, alignment);
        bytes_in_use_ += bytes;
        return block;
    }
    void do_deallocate(void* block, usize bytes, usize alignment) override {
        upstream_->deallocate(block, bytes, alignment);
        bytes_in_use_ -= bytes;
    }
    bool do_is_equal(const memory_resource& other) const noexcept override { return this == &other; }
};

// Whether no type is repeated
template <typename... Types>
constexpr bool all_different = true;
template <typename First, typename... Rest>
constexpr bool all_different<First, Rest...> = (!std::same_as<First, Rest> && ...) && all_different<Rest...>;

}  // namespace detail

// The entities of a world and their components.
//
// The entities with the same types of component are in the same archetype, a
// table with a row for each entity. Adding or removing a component moves the
// entity to another table.
//
// The structure of a registry is which entities there are and which types of
// component each one has. create_entity(), destroy_entity(), add_component(),
// remove_component() and clear() change it, and then:
//
// - The pointers and references to components are no longer valid, not even
//   those of other entities: a table that grows moves to another block, and its
//   last row fills the place of the one that leaves. The same goes for the
//   archetypes and for their lists of entities, Archetype::entities() and
//   QueryChunk::entities. An Entity can be kept.
// - Inside for_each(), here or in a query, they throw std::logic_error and
//   change nothing. Keep the entities in a vector and change them after the
//   loop. Giving another value to a component is not a change of structure.
//
// Any number of threads can read, go through the entities and write to
// different components at the same time. Changing the structure needs that no
// other thread uses the registry meanwhile.
class Registry {
private:
    detail::CountingResource memory_;
    EntityDirectory directory_;
    std::pmr::vector<Archetype> archetypes_;
    std::pmr::unordered_map<ComponentSignature, u32> archetype_of_signature_;
    std::string name_;
    usize total_entities_created_ = 0;
    u64 structure_version_ = 0;
    mutable std::atomic<u32> loops_{0};  // How many for_each() are running

public:
    // The memory of the entities and their components comes from `memory`,
    // which has to outlive the registry.
    explicit Registry(std::string name = "ECS_Registry",
                      std::pmr::memory_resource* memory = std::pmr::get_default_resource());

    // Queries, systems and the tables keep its address.
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    Registry(Registry&&) = delete;
    Registry& operator=(Registry&&) = delete;

    // Creates an entity with a copy of each component. If there is no memory it
    // throws std::bad_alloc and, like the functions that follow, leaves the
    // entities as they were.
    template <typename... Components>
        requires(Component<std::remove_cvref_t<Components>> && ...)
    Entity create_entity(Components&&... components) {
        static_assert(detail::all_different<std::remove_cvref_t<Components>...>,
                      "An entity cannot have two components of the same type");
        begin_change("create an entity");
        const u32 index = archetype_for(make_signature<std::remove_cvref_t<Components>...>(),
                                        {ComponentInfo::create<std::remove_cvref_t<Components>>()...});
        Archetype& archetype = archetypes_[index];
        const Archetype::OldBlocks old_blocks(archetype);
        directory_.reserve_one();
        archetype.make_room();

        // Nothing can fail from here on.
        const auto row = static_cast<u32>(archetype.entity_count());
        const Entity entity = directory_.create({index, row});
        archetype.add_row(entity);
        (archetype.write<std::remove_cvref_t<Components>>(row, components), ...);
        ++total_entities_created_;
        return entity;
    }

    // Destroys the entity and its components. False if it did not exist.
    bool destroy_entity(Entity entity);

    // Whether the entity exists. An ID stops being valid when its entity is
    // destroyed, also if another one uses its index later.
    bool is_valid(Entity entity) const noexcept { return directory_.find(entity) != nullptr; }

    // Gives the entity a copy of the component, in the place of the one of that
    // type that it had, if any. False if the entity does not exist.
    template <Component T>
    bool add_component(Entity entity, const T& component) {
        const EntityDirectory::Location* location = directory_.find(entity);
        if (location == nullptr) return false;
        const EntityDirectory::Location from = *location;
        if (T* current = archetypes_[from.archetype].component<T>(from.row)) {
            // memmove, because the value to copy may be the one that is there.
            std::memmove(current, &component, sizeof(T));
            return true;
        }

        begin_change("add a component");
        ComponentSignature signature = archetypes_[from.archetype].signature();
        signature.set<T>();
        const u32 index = archetype_for(signature, {ComponentInfo::create<T>()}, from.archetype);
        const Archetype::OldBlocks old_blocks(archetypes_[index]);
        const u32 row = copy_to(index, entity, from);
        // Before its old row goes, because the value to copy may be in it.
        archetypes_[index].write(row, component);
        leave(from, entity, {index, row});
        return true;
    }

    // Takes the component from the entity. False if it did not have it.
    template <Component T>
    bool remove_component(Entity entity) {
        return remove(entity, component_id<T>());
    }

    // The component of the entity, or null if it does not have it. The pointer
    // is valid until the structure changes.
    template <Component T>
    T* get_component(Entity entity) noexcept {
        return find_component<T>(entity);
    }

    template <Component T>
    const T* get_component(Entity entity) const noexcept {
        return find_component<T>(entity);
    }

    template <Component T>
    bool has_component(Entity entity) const noexcept {
        return find_component<T>(entity) != nullptr;
    }

    std::vector<Entity> get_all_entities() const { return get_entities_with<>(); }

    // The entities that have all those components, and maybe others
    template <Component... Components>
    std::vector<Entity> get_entities_with() const {
        std::vector<Entity> result;
        for_each_archetype(signature_has_all<Components...>(), [&result](const Archetype& archetype) {
            const std::span<const Entity> entities = archetype.entities();
            result.insert(result.end(), entities.begin(), entities.end());
        });
        return result;
    }

    // Calls function(entity, component&...) for each entity that has all those
    // components, in no particular order. It is const because the structure does
    // not change. The components can be written.
    template <Component... Components>
    void for_each(auto&& function) const {
        for_each_archetype(signature_has_all<Components...>(), [&function](const Archetype& archetype) {
            const std::span<const Entity> entities = archetype.entities();
            [&](Components*... components) {
                for (usize row = 0; row < entities.size(); ++row) function(entities[row], components[row]...);
            }(archetype.components<Components>()...);
        });
    }

    // Calls visit(archetype) for each one whose signature passes the filter.
    // for_each() and the queries are made with it.
    template <typename Filter, typename Visit>
        requires std::predicate<const Filter&, const ComponentSignature&>
    void for_each_archetype(const Filter& filter, Visit&& visit) const {
        const Loop loop(*this);
        for (const Archetype& archetype : archetypes_) {
            if (filter(archetype.signature())) visit(archetype);
        }
    }

    // Another number after each change of structure, also after one that found no
    // memory. Whoever keeps a pointer to a component can know with it if the
    // pointer is still valid.
    u64 structure_version() const noexcept { return structure_version_; }

    usize total_entities_created() const noexcept { return total_entities_created_; }
    usize active_entities() const noexcept { return directory_.size(); }
    usize archetype_count() const noexcept { return archetypes_.size(); }

    // The signature of each archetype and how many entities it has
    std::vector<std::pair<ComponentSignature, usize>> get_archetype_stats() const;

    // The bytes that the registry has asked for and not given back. They grow
    // with the entities and do not go down until clear().
    usize memory_usage() const noexcept { return memory_.bytes_in_use(); }
    ECSMemoryStats get_memory_statistics() const;

    // The same figures as a text of several lines
    std::string generate_memory_report() const;

    const std::string& name() const noexcept { return name_; }

    // Destroys all the entities and gives back the memory of their components.
    void clear();

private:
    // While there is one, the structure cannot change.
    class Loop {
    private:
        std::atomic<u32>& loops_;

    public:
        explicit Loop(const Registry& registry) noexcept
            : loops_(registry.loops_) {
            loops_.fetch_add(1, std::memory_order_relaxed);
        }
        ~Loop() { loops_.fetch_sub(1, std::memory_order_relaxed); }
        Loop(const Loop&) = delete;
        Loop& operator=(const Loop&) = delete;
    };

    template <Component... Components>
    static auto signature_has_all() {
        return [required = make_signature<Components...>()](const ComponentSignature& signature) {
            return signature.is_superset_of(required);
        };
    }

    template <Component T>
    T* find_component(Entity entity) const noexcept {
        const EntityDirectory::Location* location = directory_.find(entity);
        return location != nullptr ? archetypes_[location->archetype].component<T>(location->row) : nullptr;
    }

    // Every change of structure starts here. Inside a loop it throws
    // std::logic_error, and `change` completes the message.
    void begin_change(const char* change);

    bool remove(Entity entity, core::ComponentID type);

    // The archetype with that signature. If there is none, it creates it: its
    // types are the new ones and those of `other` that the signature has.
    u32 archetype_for(const ComponentSignature& signature, std::initializer_list<ComponentInfo> new_types,
                      std::optional<u32> other = std::nullopt);

    // The two halves of moving an entity to another archetype. Only the first
    // can fail: it copies the components, and gives the new row. Until the
    // second, the registry goes on looking for the entity where it was.
    u32 copy_to(u32 archetype, Entity entity, EntityDirectory::Location from);
    void leave(EntityDirectory::Location from, Entity entity, EntityDirectory::Location to) noexcept;

    void remove_row(EntityDirectory::Location location) noexcept;
};

// A registry for the whole program, for those who do not want to pass one
// around. It is created the first time that it is asked for.
Registry& get_registry();

}  // namespace ecscope::ecs
