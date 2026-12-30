# Changelog

What changes for those who use ECScope. Until version 1.0.0, a new minor version (0.1 to 0.2) may break what worked with the previous one.

## Unreleased

This will be version 0.1.0, the first one that can be built and installed.

### Added

- The libraries `ECScope::core`, `ECScope::memory` and `ECScope::ecs`, with the programs `ecscope_console` and `ecscope_minimal`, are built and tested from one CMake project.
- `cmake --install` leaves a package that other projects find with `find_package(ECScope 0.1 CONFIG)`.
- The CMake presets `release`, `debug`, `asan` and `tsan`, and one option for each module. CMake warns about an `ECSCOPE_` option that does not exist.
- The messages take any number of arguments and the format specifiers of `std::format`, as in `LOG_INFO("{} of {:.1f} MB", used, total)`. The compiler checks the text against the arguments.
- `LOG_WARNING`, which means the same as `LOG_WARN`.
- A program can use 256 types of component instead of 64, of any size and alignment. The type number 257 throws `std::length_error`, and before the ones after the limit were mixed up.
- A registry takes the memory of its entities and components from the `std::pmr::memory_resource` that it is given, and `memory_usage()` is what it has asked for.
- `Registry::for_each_archetype()` goes through the tables, and `structure_version()` tells if a pointer to a component is still valid.
- The MIT license, which the README mentioned but was not in the repository, and the licenses of the code of others.

### Changed

- The public headers are in one place, `include/ecscope/<module>/`, and are included as `<ecscope/ecs/registry.hpp>`. Those of the core, such as `<ecscope/types.hpp>`, are now `<ecscope/core/types.hpp>`.
- `<ecscope/ecscope.hpp>` includes only the modules that the program links to. It was `<ecscope.hpp>`.
- `ecscope_minimal` uses the engine, and `ecscope_console` prints the figures it obtains.
- Creating, destroying or changing the types of component of an entity inside `for_each()` throws `std::logic_error`. It used to skip entities or read freed memory.
- Each registry gives out its own entity IDs. They came from a counter shared by all, which never used an index again.
- `Registry` is created with a name and a memory resource, and cannot be moved. `AllocatorConfig` is gone.
- `Query` and `DynamicQuery` are created from a registry, without a cache. `SystemContext` no longer has `queries()`.
- `ECSMemoryStats` has only figures that are counted.

### Fixed

- The sources of the core were missing, because an ignore rule meant for crash dumps kept every folder called `core` out of the repository.
- `set_logger()` does something: the logger it receives gets every message, from any thread.
- The console program no longer reads freed memory when it ends.
- `Result<T, T>` compiles.
- `add_component()` keeps the other components of the entity, and changes the value if it already had one of that type. `remove_component()` removes it.
- `Query` finds entities, also in chunks and with iterators, and `DynamicQuery` leaves out those that lack a component. The filters `NOT`, `ANY` and `OPTIONAL` do what they say.
- Finding an entity no longer goes through all the others, and neither does creating one or visiting them.
- `create_entity()` accepts variables and constants, not only temporaries.
- A component of more than 16 KB no longer ends the program.

### Removed

- The copies of the headers of the core, the registry and the allocators, which redefined each other.
- `Query::for_each_parallel()`, which never compiled, and the macros `TRACE_LOG` and `DEBUG_LOG`, which wrote nothing because no part of the build turned them on.
- The arena and the pool that each registry reserved and did not use, with their options, the messages about them, and `compact_memory()` and `benchmark_allocators()`, which measured nothing. The registry writes no messages.
- The cache of the queries, which gave old results, and the filters `CHANGED`, `ADDED` and `REMOVED`, which filtered nothing.
- `EntityIDGenerator` and `entity_id_generator()`. A registry creates the IDs of its entities.
- What was never part of the build. The tag `archive/pre-cleanup` keeps it, and the [roadmap](docs/roadmap.md) says what the parts that somebody could take up would need:
  - Networking, audio, scripts in Lua and Python, plugins, assets, 3D physics, artificial intelligence, the web page and the scripts of the interactive documentation. None of it worked.
  - The second versions of the allocators, the queries, the physics and the renderer, and the job system with fibers and work stealing.
  - Panels, profilers, lessons and demos that showed made-up data, the accessibility headers, which had no code, and a home-made test framework.
  - The copy of Dear ImGui, old versions of the build, compiled programs, sources repeated in two folders, and scripts that approved without checking.
