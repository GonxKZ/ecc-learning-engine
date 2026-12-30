#include <ecscope/ecs/registry.hpp>

#include <format>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ecscope::ecs {

Registry::Registry(std::string name, std::pmr::memory_resource* memory)
    : memory_(memory)
    , directory_(&memory_)
    , archetypes_(&memory_)
    , archetype_of_signature_(&memory_)
    , name_(std::move(name)) {}

bool Registry::destroy_entity(Entity entity) {
    const EntityDirectory::Location* location = directory_.find(entity);
    if (location == nullptr) return false;

    begin_change("destroy an entity");
    remove_row(*location);
    directory_.destroy(entity);
    return true;
}

bool Registry::remove(Entity entity, core::ComponentID type) {
    const EntityDirectory::Location* location = directory_.find(entity);
    if (location == nullptr) return false;
    const EntityDirectory::Location from = *location;
    ComponentSignature signature = archetypes_[from.archetype].signature();
    if (!signature.has(type)) return false;

    begin_change("remove a component");
    signature.reset(type);
    const u32 index = archetype_for(signature, {}, from.archetype);
    const Archetype::OldBlocks old_blocks(archetypes_[index]);
    const u32 row = copy_to(index, entity, from);
    leave(from, entity, {index, row});
    return true;
}

void Registry::clear() {
    begin_change("clear the registry");
    // The list of indexes stays: it is what tells an old ID from a new one.
    directory_.clear();
    archetypes_.clear();
    archetype_of_signature_.clear();
    total_entities_created_ = 0;
}

std::vector<std::pair<ComponentSignature, usize>> Registry::get_archetype_stats() const {
    std::vector<std::pair<ComponentSignature, usize>> stats;
    stats.reserve(archetypes_.size());
    for (const Archetype& archetype : archetypes_) {
        stats.emplace_back(archetype.signature(), archetype.entity_count());
    }
    return stats;
}

ECSMemoryStats Registry::get_memory_statistics() const {
    ECSMemoryStats stats;
    stats.total_entities_created = total_entities_created_;
    stats.active_entities = active_entities();
    stats.total_archetypes = archetypes_.size();
    stats.reserved_bytes = memory_usage();
    for (const Archetype& archetype : archetypes_) {
        stats.active_component_arrays += archetype.component_arrays().size();
        for (const ComponentArray& array : archetype.component_arrays()) {
            stats.component_bytes += archetype.entity_count() * array.type().size;
        }
    }
    return stats;
}

std::string Registry::generate_memory_report() const {
    const ECSMemoryStats stats = get_memory_statistics();
    return std::format(
        "Registry '{}'\n"
        "  Entities: {} of the {} created\n"
        "  Archetypes: {}, with {} arrays of components\n"
        "  Components: {} bytes\n"
        "  Reserved: {} bytes, with the entities, their index and the room to grow",
        name_, stats.active_entities, stats.total_entities_created, stats.total_archetypes,
        stats.active_component_arrays, stats.component_bytes, stats.reserved_bytes);
}

void Registry::begin_change(const char* change) {
    if (loops_.load(std::memory_order_relaxed) != 0) {
        throw std::logic_error(
            std::format("Cannot {} while the registry '{}' is being iterated. Do it after the loop", change, name_));
    }
    // Before anything moves: if the memory runs out halfway, some tables are
    // already in another place.
    ++structure_version_;
}

u32 Registry::archetype_for(const ComponentSignature& signature, std::initializer_list<ComponentInfo> new_types,
                            std::optional<u32> other) {
    const auto found = archetype_of_signature_.find(signature);
    if (found != archetype_of_signature_.end()) return found->second;

    std::vector<ComponentInfo> types(new_types);
    if (other) {
        for (const ComponentArray& array : archetypes_[*other].component_arrays()) {
            if (signature.has(array.type().id)) types.push_back(array.type());
        }
    }

    const auto index = static_cast<u32>(archetypes_.size());
    archetypes_.emplace_back(signature, types, &memory_);
    try {
        archetype_of_signature_.emplace(signature, index);
    } catch (...) {
        archetypes_.pop_back();
        throw;
    }
    return index;
}

u32 Registry::copy_to(u32 archetype, Entity entity, EntityDirectory::Location from) {
    Archetype& destination = archetypes_[archetype];
    destination.make_room();
    const auto row = static_cast<u32>(destination.entity_count());
    destination.add_row(entity);
    destination.copy_row(row, archetypes_[from.archetype], from.row);
    return row;
}

void Registry::leave(EntityDirectory::Location from, Entity entity, EntityDirectory::Location to) noexcept {
    remove_row(from);
    directory_.move(entity, to);
}

void Registry::remove_row(EntityDirectory::Location location) noexcept {
    Archetype& archetype = archetypes_[location.archetype];
    archetype.remove_row(location.row);
    // The entity of the last row is in this one now, unless it was the same.
    if (location.row < archetype.entity_count()) directory_.move(archetype.entities()[location.row], location);
}

Registry& get_registry() {
    // The first thread that arrives creates it and the others wait.
    static Registry registry("Global_Registry");
    return registry;
}

}  // namespace ecscope::ecs
