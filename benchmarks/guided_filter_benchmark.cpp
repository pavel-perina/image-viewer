// The guided filter of Clarity and Local tone, on the reduced plane it runs on (adjustments-
// draft.md): a long edge of 1500 or 3000 for a 24 MP photo reduced four or two times, with the
// radius of 1/40 of the long edge, which the running sums make cost the same as any other.

#include <cstdint>
#include <random>

#include <benchmark/benchmark.h>

#include "core/color/color_edit.h"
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

namespace iv {
namespace {

// Apply on a 24 MP 8-bit picture: the global edit, and with Clarity, which adds the base.
void applyLocal(benchmark::State& state) {
    const ImageBuffer image = ImageBuffer::create({6000, 4000}, PixelFormat::Bgrx8);
    std::mt19937 random(7);
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<std::uint8_t*>(image.row(y));
        for (int x = 0; x < image.width() * 4; ++x) {
            row[x] = static_cast<std::uint8_t>(random());
        }
    }
    ColorEdit edit;
    edit.zones.shadows = 1;
    edit.local.clarity = state.range(0) != 0 ? 0.5 : 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(applyColor(image, edit));
    }
}

BENCHMARK(applyLocal)->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);

}  // namespace
}  // namespace iv
