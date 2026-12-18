// Making one tile's texture from its decoded pixels, as the viewer's workers do for every tile
// that comes into view: 256 x 256, the tile size of the levels. Three paths: 8 bits in display
// encoding (software renderer), the wide path in 16 bits, and the linear path in floats
// (adjustments-draft.md, build order 1). Without colour conversion, and from Adobe RGB to sRGB.

#include <cstdint>
#include <cstring>
#include <memory>
#include <random>

#include <benchmark/benchmark.h>

#include "core/color/color.h"
#include "core/edit/image_ops.h"
#include "core/model/image_source.h"

namespace iv {
namespace {

constexpr Size kTileSize{256, 256};

// Random values over the whole range, so that no table or branch is luckier than on a photo.
ImageBuffer grainyTile(PixelFormat format) {
    const ImageBuffer tile = ImageBuffer::create(kTileSize, format);
    std::mt19937 random(7);
    std::uniform_real_distribution<float> unit(0.0F, 1.0F);
    for (int y = 0; y < tile.height(); ++y) {
        std::byte* row = tile.row(y);
        for (int x = 0; x < tile.width() * 4; ++x) {
            const float v = unit(random);
            switch (format) {
            case PixelFormat::Bgrx8:   reinterpret_cast<std::uint8_t*>(row)[x] = static_cast<std::uint8_t>(v * 255); break;
            case PixelFormat::Rgba16:  reinterpret_cast<std::uint16_t*>(row)[x] = static_cast<std::uint16_t>(v * 65535); break;
            case PixelFormat::Rgba32F: reinterpret_cast<float*>(row)[x] = x % 4 == 3 ? 1.0F : v; break;
            default:                   break;
            }
        }
    }
    return tile;
}

enum class Path { Eight, Wide, Linear };

void tile(benchmark::State& state, PixelFormat format, bool adobe, Path path) {
    const ImageBuffer pixels = grainyTile(format);
    SubimageInfo info;
    info.format = format;
    info.stored.colorModel = "RGB";
    if (adobe) {
        info.iccProfile = adobeRgbProfile();
    }
    const std::shared_ptr<const ColorTransform> transform = displayTransform(info, {});
    const DisplayRange range = fullRange(format);
    for (auto _ : state) {
        switch (path) {
        case Path::Eight:  benchmark::DoNotOptimize(toDisplay(pixels, range, transform.get())); break;
        case Path::Wide:   benchmark::DoNotOptimize(toDisplayWide(pixels, range, transform.get())); break;
        case Path::Linear: benchmark::DoNotOptimize(toPreviewLinear(pixels, range, transform.get())); break;
        }
    }
}

#define IV_TILE_BENCHMARKS(name, format)                                                                    \
    BENCHMARK_CAPTURE(tile, name##_srgb_eight, format, false, Path::Eight)->Unit(benchmark::kMicrosecond);   \
    BENCHMARK_CAPTURE(tile, name##_srgb_wide, format, false, Path::Wide)->Unit(benchmark::kMicrosecond);     \
    BENCHMARK_CAPTURE(tile, name##_srgb_linear, format, false, Path::Linear)->Unit(benchmark::kMicrosecond); \
    BENCHMARK_CAPTURE(tile, name##_adobe_eight, format, true, Path::Eight)->Unit(benchmark::kMicrosecond);   \
    BENCHMARK_CAPTURE(tile, name##_adobe_wide, format, true, Path::Wide)->Unit(benchmark::kMicrosecond);     \
    BENCHMARK_CAPTURE(tile, name##_adobe_linear, format, true, Path::Linear)->Unit(benchmark::kMicrosecond)

IV_TILE_BENCHMARKS(bgrx8, PixelFormat::Bgrx8);
IV_TILE_BENCHMARKS(rgba16, PixelFormat::Rgba16);
IV_TILE_BENCHMARKS(rgba32f, PixelFormat::Rgba32F);

}  // namespace
}  // namespace iv
