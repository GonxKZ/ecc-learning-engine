#pragma once

#include <ecscope/core/id.hpp>
#include <ecscope/core/types.hpp>

namespace ecscope::ecs {

// Entity is just an ID - pure data, no behavior. Each registry gives out its
// own, so it only means something in the one that created it.
using Entity = core::EntityID;

// Entity validation helpers
constexpr bool is_valid_entity(Entity entity) noexcept { return entity.is_valid(); }

constexpr Entity null_entity() noexcept { return core::NULL_ENTITY; }

}  // namespace ecscope::ecs
