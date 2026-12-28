# Stands in for Google Benchmark in check_options.cmake, which only configures.
add_library(benchmark_stub INTERFACE)
add_library(benchmark::benchmark_main ALIAS benchmark_stub)
