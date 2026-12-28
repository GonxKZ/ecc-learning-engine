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
- The MIT license, which the README mentioned but was not in the repository, and the licenses of the code of others.

### Changed

- The public headers are in one place, `include/ecscope/<module>/`, and are included as `<ecscope/ecs/registry.hpp>`. Those of the core, such as `<ecscope/types.hpp>`, are now `<ecscope/core/types.hpp>`.
- `<ecscope/ecscope.hpp>` includes only the modules that the program links to. It was `<ecscope.hpp>`.
- `ecscope_minimal` uses the engine, and `ecscope_console` prints the figures it obtains.

### Fixed

- The sources of the core were missing, because an ignore rule meant for crash dumps kept every folder called `core` out of the repository.
- `set_logger()` does something: the logger it receives gets every message, from any thread.
- The console program no longer reads freed memory when it ends.
- `Result<T, T>` compiles.

### Removed

- The copies of the headers of the core, the registry and the allocators, which redefined each other.
- `Query::for_each_parallel()`, which never compiled, and the macros `TRACE_LOG` and `DEBUG_LOG`, which wrote nothing because no part of the build turned them on.
