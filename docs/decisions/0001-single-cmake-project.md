# 1. One CMake project that finds its parts by folder

Accepted on 28 December 2026.

## Context

The repository had eleven versions of its `CMakeLists.txt`, and the one in use could not be configured. Of the 306 source files, 229 stopped at an `#include` that did not exist. The same types were defined in up to three headers, some in `src/` and some in `include/`, and six of the eleven build options did nothing.

The engine cannot be repaired in one step. Physics, rendering, the interface and the examples will come back one by one, some of them at the same time, and each one has to be tested from the day it joins.

## Decision

There is one CMake project, with these rules:

- **A folder joins the build by having a `CMakeLists.txt`.** The root looks for them in `src/`, `src/app/`, `tests/`, `benchmarks/`, `examples/` and `lessons/`, and does not name any module. Code that does not compile yet stays in its folder without that file.
- **Each kind of part is declared with one function**: `ecscope_add_library()`, `ecscope_add_app()`, `ecscope_add_test()`, `ecscope_add_benchmark()` and `ecscope_add_example()`. They are in `cmake/EcscopeTargets.cmake`. The language version, the warnings and the installation are the same for all.
- **A module is a library.** `ecs` has its code in `src/ecs/`, its public headers in `include/ecscope/ecs/`, the option `ECSCOPE_ENABLE_ECS` and the target `ECScope::ecs`. A header has one path, `<ecscope/ecs/registry.hpp>`.
- **An option changes what is built, or it does not exist.** A test turns each one on and off and looks at the result.
- **Dependencies are downloaded with `FetchContent`**, only when they are needed and by the SHA of a commit. Each one brings its license to `third_party/licenses/`.
- **Warnings are errors in the presets for development and in CI**, but not in `release`: a newer compiler with new warnings must not stop someone who only wants to use the engine. Nothing is compiled with `-march=native`, because the program could not run on another machine and two machines would not run the same code.

CMake 3.25 is the oldest version that has all of this: sets of public headers that can be compiled one by one, and dependencies whose warnings are ignored. Ubuntu 24.04 has 3.28.

## What was discarded

- **Repairing the previous `CMakeLists.txt`.** It built two examples with their own engine inside and a graphical interface that did not compile. None of the three libraries was there.
- **Compiling everything from the first day, with the broken modules behind options.** An option that cannot be turned on is a promise that nobody checks.
- **A list of modules in the root.** Every repaired module would have to change the same lines.
- **GoogleTest from the system.** It would be a different version in each machine, and AddressSanitizer needs it compiled with the same options as the tests.
- **Git submodules, vcpkg or Conan.** Two libraries that only the tests and the measurements need do not justify another step before the first build.

## Consequences

- Repairing a module does not touch the root, so several can be repaired at the same time without conflicts.
- The first build with tests needs the network. `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=<folder>` uses a copy instead.
- The repository has code that no tool looks at. The build writes the list of what it does compile in `ecscope_files.txt`, and the format and the static analysis start from there.
