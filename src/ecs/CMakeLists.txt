ecscope_add_library(ecs
  SOURCES query.cpp registry.cpp system.cpp
  HEADERS
    ecs/archetype.hpp
    ecs/component.hpp
    ecs/components/transform.hpp
    ecs/dependency_resolver.hpp
    ecs/entity.hpp
    ecs/entity_directory.hpp
    ecs/query.hpp
    ecs/registry.hpp
    ecs/signature.hpp
    ecs/system.hpp
  MODULES core memory
  PACKAGES Threads
  LIBRARIES Threads::Threads)
