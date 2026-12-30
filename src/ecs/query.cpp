#include <ecscope/ecs/query.hpp>

namespace ecscope::ecs {

std::string ArchetypeFilter::to_string() const {
    std::string text;
    const auto add = [&text](const char* condition, const ComponentSignature& signature) {
        if (!text.empty()) text += ", ";
        text += condition + signature.to_string();
    };
    if (!required.empty()) add("all of ", required);
    if (!forbidden.empty()) add("none of ", forbidden);
    for (const ComponentSignature& group : any) add("any of ", group);
    return text.empty() ? "every entity" : text;
}

namespace detail {

std::vector<Entity> find_entities(const Registry& registry, const ArchetypeFilter& filter) {
    std::vector<Entity> found;
    registry.for_each_archetype(filter, [&found](const Archetype& archetype) {
        const std::span<const Entity> entities = archetype.entities();
        found.insert(found.end(), entities.begin(), entities.end());
    });
    return found;
}

usize count_entities(const Registry& registry, const ArchetypeFilter& filter) {
    usize count = 0;
    registry.for_each_archetype(filter, [&count](const Archetype& archetype) { count += archetype.entity_count(); });
    return count;
}

}  // namespace detail

DynamicQuery& DynamicQuery::require_component(core::ComponentID component_id) {
    filter_.required.set(component_id);
    components_.push_back(component_id);
    return *this;
}

DynamicQuery& DynamicQuery::forbid_component(core::ComponentID component_id) {
    filter_.forbidden.set(component_id);
    return *this;
}

DynamicQuery& DynamicQuery::any_components(const std::vector<core::ComponentID>& component_ids) {
    ComponentSignature group;
    for (const core::ComponentID id : component_ids) group.set(id);
    filter_.any.push_back(group);
    return *this;
}

DynamicQuery& DynamicQuery::optional_component(core::ComponentID component_id) {
    components_.push_back(component_id);
    return *this;
}

DynamicQuery& DynamicQuery::named(std::string name) {
    name_ = std::move(name);
    return *this;
}

void DynamicQuery::for_each(const std::function<void(Entity, void**)>& function) const {
    std::vector<void*> components(components_.size());
    registry_->for_each_archetype(filter_, [&](const Archetype& archetype) {
        for (usize row = 0; row < archetype.entity_count(); ++row) {
            std::transform(components_.begin(), components_.end(), components.begin(),
                           [&](core::ComponentID id) { return archetype.component(id, row); });
            function(archetype.entities()[row], components.data());
        }
    });
}

}  // namespace ecscope::ecs
