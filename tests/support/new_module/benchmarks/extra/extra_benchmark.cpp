#include <ecscope/extra/extra.hpp>

#include <benchmark/benchmark.h>

static void BM_Answer(benchmark::State& state) {
    for (auto _ : state) {
        benchmark::DoNotOptimize(ecscope::extra::answer());
    }
}
BENCHMARK(BM_Answer);
