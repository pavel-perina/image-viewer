// The guided filter of Clarity and Local tone, on the reduced plane it runs on (adjustments-
// draft.md): a long edge of 1500 or 3000 for a 24 MP photo reduced four or two times, with the
// radius of 1/40 of the long edge, which the running sums make cost the same as any other.

#include <random>

#include <benchmark/benchmark.h>

#include "core/edit/guided_filter.h"

namespace iv {
namespace {

FloatPlane noisyPlane(int w, int h) {
    FloatPlane plane(w, h);
    std::mt19937 random(5);
    std::uniform_real_distribution<float> value(0.0F, 1.0F);
    for (float& v : plane.values) {
        v = value(random);
    }
    return plane;
}

void guided(benchmark::State& state) {
    const auto w = static_cast<int>(state.range(0));
    const FloatPlane plane = noisyPlane(w, w * 3 / 4);
    for (auto _ : state) {
        benchmark::DoNotOptimize(guidedCoefficients(plane, plane, w / 40, 0.01F));
    }
}

void box(benchmark::State& state) {
    const auto w = static_cast<int>(state.range(0));
    const FloatPlane plane = noisyPlane(w, w * 3 / 4);
    for (auto _ : state) {
        benchmark::DoNotOptimize(boxMean(plane, w / 40));
    }
}

BENCHMARK(guided)->Arg(1500)->Arg(3000)->Unit(benchmark::kMillisecond);
BENCHMARK(box)->Arg(1500)->Arg(3000)->Unit(benchmark::kMillisecond);

}  // namespace
}  // namespace iv
