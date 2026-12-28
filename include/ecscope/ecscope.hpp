#pragma once

// Every public header of the modules that the program links to. The target
// ECScope::<module> defines ECSCOPE_HAS_<MODULE>.

#include <ecscope/core/id.hpp>
#include <ecscope/core/log.hpp>
#include <ecscope/core/result.hpp>
#include <ecscope/core/string_utils.hpp>
#include <ecscope/core/time.hpp>
#include <ecscope/core/types.hpp>

#ifdef ECSCOPE_HAS_MEMORY
#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>
#endif

#ifdef ECSCOPE_HAS_ECS
#include <ecscope/ecs/archetype.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/ecs/components/transform.hpp>
#include <ecscope/ecs/dependency_resolver.hpp>
#include <ecscope/ecs/entity.hpp>
#include <ecscope/ecs/query.hpp>
#include <ecscope/ecs/registry.hpp>
#include <ecscope/ecs/signature.hpp>
#include <ecscope/ecs/system.hpp>
#endif
