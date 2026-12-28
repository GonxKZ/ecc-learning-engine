# ECScope

[![CI](https://github.com/GonxKZ/ecc-learning-engine/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/GonxKZ/ecc-learning-engine/actions/workflows/ci.yml)

ECScope is an entity-component-system engine in C++20, written to read it, run it and measure it. An entity is only an ID. Its data are components, plain structures that the registry keeps in arrays, and the entities that have the same components share the same arrays.

Most of this repository does not compile yet. What does, and is tested, is in the next section. The code for physics, rendering, the graphical interface, the web version, the examples and the lessons stays in its folders, out of the build, until each part is repaired or removed.

## What works

| Library | What it has |
|---|---|
| `ECScope::core` | IDs of entities and components, `Result` for errors without exceptions, timers and log messages |
| `ECScope::memory` | Arena and pool allocators, and a tracker that counts allocations by category |
| `ECScope::ecs` | The registry, which creates entities with their components, reads them, goes through them and destroys them |

Two programs use them. [`ecscope_console`](src/app/console/main.cpp) goes through all of it, and [`ecscope_minimal`](src/app/minimal/main.cpp) moves three entities for one second.

## Quick start

It needs Linux, CMake 3.25 and GCC 13 or Clang 17, or later versions. In Ubuntu 24.04:

```sh
git clone https://github.com/GonxKZ/ecc-learning-engine.git
cd ecc-learning-engine
sudo apt-get update
xargs -a scripts/ubuntu-packages.txt sudo apt-get install --yes
cmake --preset release
cmake --build --preset release
ctest --preset release
./build/release/bin/ecscope_console
```

CI runs these commands as they are written here. It also builds with GCC 13 and Clang 18, always with the standard library of GCC. Nobody has tried Windows or macOS yet.

## Use it from another project

```sh
cmake --install build/release --prefix ~/ecscope
```

The project finds the installed copy with `-DCMAKE_PREFIX_PATH=$HOME/ecscope` and links to the libraries it uses:

```cmake
find_package(ECScope 0.1 CONFIG REQUIRED)
target_link_libraries(my_program PRIVATE ECScope::ecs)
```

[`tests/package`](tests/package) is a small project that does this. The tests build it against an installed copy.

## Options

| Option | Default | What it changes |
|---|---|---|
| `ECSCOPE_ENABLE_MEMORY` | `ON` | Builds `ECScope::memory` |
| `ECSCOPE_ENABLE_ECS` | `ON` | Builds `ECScope::ecs` and the two programs |
| `ECSCOPE_BUILD_TESTS` | `ON` | Builds the tests and downloads GoogleTest |
| `ECSCOPE_BUILD_BENCHMARKS` | `OFF` | Builds `ecscope_ecs_benchmarks` and downloads Google Benchmark |
| `ECSCOPE_SANITIZERS` | empty | Compiles with `address`, `undefined` or `thread`. The presets `asan` and `tsan` set it |

CMake warns about an `ECSCOPE_` option that does not exist. The [build guide](docs/build-system/BUILD_AND_SETUP.md) has the presets, the sanitizers, the checks of CI and the most common errors.

## Known problems

In the registry:

- `add_component()` leaves an entity without any component. Create each entity with all the ones it needs.
- `add_component()` does not change a component that the entity already has, and gives wrong values to the entities that are created later. Change it through the pointer that `get_component()` returns.
- `remove_component()` removes nothing. It writes a warning and returns `false`.
- Finding the component of an entity takes a time that grows with the number of entities. Creating them and going through them does it once for each one, so with twice as many entities both take about four times as long.
- Creating an entity can move the components of the others. Do not keep a pointer to a component, and do not create entities inside `for_each()`.
- Only the first 64 types of component that a program uses are told apart, and one that takes more than 16 KB ends the program.
- The cache hit ratio and the pattern score of the memory report are fixed numbers and not measurements. The arena and the pool that the registry reserves hold no data.

In the rest:

- A `Query` finds no entities, and a `DynamicQuery` returns also those that lack the components it asks for. Use `for_each()` or `get_entities_with()`.
- `SystemManager` runs no system. [A test](tests/ecs/system_test.cpp) shows how to run one by hand.
- The allocators and the tracker are not ready for several threads.
- `shrink_pool()` and freeing a block twice break a pool. The arena does not honor alignments above 64 bytes, and a size close to the maximum of `std::size_t` makes it write out of its memory.

## Documentation

- [Build guide](docs/build-system/BUILD_AND_SETUP.md)
- [Changes of each version](CHANGELOG.md)
- [Why the build is like this](docs/decisions/0001-single-cmake-project.md)

The other pages in `docs/` come from an earlier stage of the project. The first line of each one says whether it is waiting to be checked against the code or is kept only for its history.

## License

ECScope has the [MIT license](LICENSE). [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists the code of others that it uses, with their licenses.
