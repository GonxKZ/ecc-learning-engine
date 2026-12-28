# Build guide

How to build ECScope, test it, check a change and add a new part. The [README](../../README.md) has the shortest way to try it, and [this decision](../decisions/0001-single-cmake-project.md) explains why the build is like this.

## Requirements

- CMake 3.25 and Ninja.
- GCC 13, or Clang 17 with the standard library of GCC 13. The messages use `std::format`, which older versions do not have. Visual Studio 2022 has it too, but nobody has tried Windows or macOS yet.
- Git and a connection to download GoogleTest and Google Benchmark, if the tests or the measurements are built.

`scripts/ubuntu-packages.txt` lists the packages of Ubuntu 24.04 that install all of this. CI builds with GCC 13 and Clang 18 on that system.

## Presets

| Preset | What it is for |
|---|---|
| `release` | Using the programs and measuring. It is optimized |
| `debug` | Changing the code. It is not optimized, and a warning stops the build |
| `asan` | Like `debug`, with AddressSanitizer and UndefinedBehaviorSanitizer |
| `tsan` | Like `debug`, with ThreadSanitizer |

All of them are used in the same way. Each one builds in its own folder, `build/<preset>`, and leaves the programs in `build/<preset>/bin`:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

The compiler is the one in `CXX`. CMake remembers it, so changing it needs `--fresh`:

```sh
CXX=clang++ cmake --preset debug --fresh
```

## Options

They are set when configuring, as in `cmake --preset release -DECSCOPE_BUILD_BENCHMARKS=ON`.

| Option | Default | What it does |
|---|---|---|
| `ECSCOPE_ENABLE_CORE`, `ECSCOPE_ENABLE_MEMORY`, `ECSCOPE_ENABLE_ECS` | `ON` | Build each module. `memory` needs `core`, and `ecs` needs the other two |
| `ECSCOPE_ENABLE_ALL` | `OFF` | Builds every module, also those that are off. Today they are all on. CI sets it, so that a module that is off by default is tested too |
| `ECSCOPE_BUILD_TESTS` | `ON` | Builds the tests. When another project includes this one, the default is `OFF` |
| `ECSCOPE_BUILD_BENCHMARKS` | `OFF` | Builds the measurements |
| `ECSCOPE_BUILD_EXAMPLES` | `OFF` | Builds the examples. Those in `examples/` that use the engine do not compile yet, so today it adds nothing |
| `ECSCOPE_SANITIZERS` | empty | A list, separated by commas, of `address`, `undefined` and `thread`. It applies to everything that is compiled, because GoogleTest needs it as well |

CMake warns about an `ECSCOPE_` variable that is not in this table, so a misspelled option is not lost in silence.

## Tests

`ctest --preset debug` runs all of them. The name of each one begins with its module, and `-R` chooses some:

```sh
ctest --preset debug -R '^ecs\.'
```

The programs with the tests also run on their own and take the options of GoogleTest:

```sh
./build/debug/bin/ecscope_ecs_tests --gtest_filter='Registry.*'
```

The tests that begin with `app.` run the two programs and look at what they write. Those that begin with `build.` check the options, the sanitizers, the licenses and the installed package. They configure and compile small projects, so they take longer. `ctest --preset debug -E '^build\.'` leaves them out.

## Sanitizers

`asan` finds accesses to memory that is not valid, leaks and undefined operations. `tsan` finds two threads that use the same data without a lock. They cannot be used at the same time. With `asan` the program stops at the first error. With `tsan` it goes on, writes each error and ends with a code that is not 0. In both cases the test fails.

With the compilers of Ubuntu 24.04, `tsan` may end every program with `unexpected memory mapping`. The kernel gives addresses that those versions do not expect ([google/sanitizers#1716](https://github.com/google/sanitizers/issues/1716)). This solves it until the next restart:

```sh
sudo sysctl vm.mmap_rnd_bits=28
```

## Measurements

```sh
cmake --preset release -DECSCOPE_BUILD_BENCHMARKS=ON
cmake --build --preset release
./build/release/bin/ecscope_ecs_benchmarks --benchmark_enable_random_interleaving=true
```

It creates, visits and looks up entities, with 1,000 and with 64,000 of them, and `items_per_second` says how many it does in a second. It measures each case ten times, and that option mixes them, so that a slow moment of the machine does not fall on a single one. Two measurements can be compared if they come from the same machine, with the same preset and with nothing else running. CI also measures when somebody launches its workflow by hand, and keeps the results as JSON files.

## What CI checks

Every pull request has to pass all of this before it is merged:

- The build and the tests with `debug`, once with GCC 13 and once with Clang 18, and with `asan` and `tsan`.
- Each public header compiles on its own: `cmake --build --preset debug --target all_verify_interface_header_sets`.
- The format: `scripts/check_format.sh build/debug`. With `--fix` before the folder, it corrects the files.
- The static analysis: `uvx clang-tidy@23.1.8 -p build/debug src/ecs/registry.cpp`, for each source that is compiled.
- The commands of the README: `scripts/run_quick_start.sh`.
- The workflow `security.yml` looks for secrets in the history, for known vulnerabilities in the dependencies and for mistakes in the workflows, and analyzes the code with CodeQL.

The format and the static analysis use `uvx`, which comes with [uv](https://docs.astral.sh/uv/) and downloads the exact version of each tool.

## Adding a part

A folder with a `CMakeLists.txt` in `src/`, `src/app/`, `tests/` or `benchmarks/` joins the build by itself. It contains one call to a function of [`cmake/EcscopeTargets.cmake`](../../cmake/EcscopeTargets.cmake), where all of them are described. For example, a module called `audio` would have its sources and this file in `src/audio/`, and its public headers in `include/ecscope/audio/`:

```cmake
ecscope_add_library(audio
  OFF_BY_DEFAULT
  SOURCES mixer.cpp
  HEADERS audio/mixer.hpp
  MODULES core)
```

That gives the option `ECSCOPE_ENABLE_AUDIO` and the library `ECScope::audio`, which is also installed. Its tests go in `tests/audio/`:

```cmake
ecscope_add_test(audio SOURCES mixer_test.cpp MODULES audio)
```

A new dependency has a file in `cmake/dependencies/`, with the SHA of its commit, and another one in `third_party/licenses/`, with its license. The test `build.licenses` fails if they do not agree.

## Errors

| Message | What to do |
|---|---|
| `CMake 3.25 or higher is required` or `Unrecognized "version" field` | Update CMake. `uv tool install cmake` installs a recent one |
| `CMake was unable to find a build program corresponding to "Ninja"` | Install Ninja (`ninja-build` in Ubuntu) |
| `format: No such file or directory` | The standard library is older than that of GCC 13. Choose another compiler with `CXX` |
| An error that ends in `[-Werror=...]` | A compiler newer than those of CI has new warnings. `cmake --preset debug --compile-no-warning-as-error` lets them pass |
| `No tests were found!!!` | The folder was configured with `ECSCOPE_BUILD_TESTS=OFF` |
| The download of GoogleTest fails | Without a connection, `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=<folder>` uses a copy of its sources |
