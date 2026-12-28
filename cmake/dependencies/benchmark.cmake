# Google Benchmark 1.10.0, for the measurements. Its licence is in
# third_party/licenses/benchmark.md.
include(FetchContent)
FetchContent_Declare(benchmark
  GIT_REPOSITORY https://github.com/google/benchmark.git
  GIT_TAG a6b4a9f00b36c19af9997d68a1cf6e0b5b3d032c # v1.10.0
  SYSTEM)

block()
  set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
  set(BENCHMARK_ENABLE_TESTING OFF)
  set(BENCHMARK_ENABLE_INSTALL OFF)
  set(BENCHMARK_INSTALL_DOCS OFF)
  FetchContent_MakeAvailable(benchmark)
endblock()
