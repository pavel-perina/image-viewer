#include "core/color/haze.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace iv {

namespace {

// The dark channel's patch, and the radius it is smoothed with, as parts of the grid's long edge:
// the prototype's 120 pixels of a 5776 wide picture, and four times that.
constexpr double kHazePatch = 1.0 / 48;
constexpr double kHazeSmoothing = 4.0;
constexpr float kHazeEps = 1e-3F;
// The haziest share of places, whose colour is taken for the airlight.
constexpr double kAirlightShare = 0.001;
// How near the airlight's colour, in linear light, a colour counts as sky: the width of a bell.
constexpr double kSkyTolerance = 0.4;
constexpr int kGainSamples = 4096;

// The minimum over a square of half-width radius, by a running window along rows then columns.
FloatPlane minimumFilter(const FloatPlane& plane, int radius) {
    const int w = plane.width;
    const int h = plane.height;
    const auto along = [radius](const float* in, float* out, int n, int stride) {
        std::deque<int> window;  // places of rising values
        for (int i = 0, next = 0; i < n; ++i) {
            for (; next < n && next <= i + radius; ++next) {
                while (!window.empty() && in[window.back() * stride] >= in[next * stride]) {
                    window.pop_back();
                }
                window.push_back(next);
            }
            while (window.front() < i - radius) {
                window.pop_front();
            }
            out[i * stride] = in[window.front() * stride];
        }
    };
    FloatPlane rows(w, h);
    for (int y = 0; y < h; ++y) {
        along(&plane.values[static_cast<std::size_t>(y) * static_cast<std::size_t>(w)], &rows.values[static_cast<std::size_t>(y) * static_cast<std::size_t>(w)], w, 1);
    }
    FloatPlane result(w, h);
    for (int x = 0; x < w; ++x) {
        along(&rows.values[static_cast<std::size_t>(x)], &result.values[static_cast<std::size_t>(x)], h, w);
    }
    return result;
}

}  // namespace

HazeMap hazeMapOf(const PictureGrid& grid, const ToneBase& base) {
    HazeMap map;
    map.darkness.width = grid.width;
    map.darkness.height = grid.height;
    const int w = grid.red.width;
    const int h = grid.red.height;
    if (w == 0 || h == 0) {
        return map;
    }
    const std::size_t n = grid.red.values.size();
    const int patch = std::max(1, static_cast<int>(std::lround(std::max(w, h) * kHazePatch / 2)));

    // The airlight: the mean colour of the haziest places, by the dark channel.
    FloatPlane darkest(w, h);
    for (std::size_t i = 0; i < n; ++i) {
        darkest.values[i] = std::min({grid.red.values[i], grid.green.values[i], grid.blue.values[i]});
    }
    const FloatPlane dark = minimumFilter(darkest, patch);
    std::vector<float> sorted = dark.values;
    const auto top = std::max<std::size_t>(1, static_cast<std::size_t>(static_cast<double>(n) * kAirlightShare));
    std::nth_element(sorted.begin(), sorted.end() - static_cast<std::ptrdiff_t>(top), sorted.end());
    const float threshold = *(sorted.end() - static_cast<std::ptrdiff_t>(top));
    std::array<double, 3> sum{};
    int count = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (dark.values[i] >= threshold) {
            sum[0] += grid.red.values[i];
            sum[1] += grid.green.values[i];
            sum[2] += grid.blue.values[i];
            ++count;
        }
    }
    for (std::size_t c = 0; c < 3; ++c) {
        map.airlight[c] = static_cast<float>(std::max(sum[c] / count, 1e-3));
    }

    // How hazy each place is: the dark channel of the picture over the airlight, smoothed along
    // the picture's edges.
    for (std::size_t i = 0; i < n; ++i) {
        darkest.values[i] = std::min({grid.red.values[i] / map.airlight[0], grid.green.values[i] / map.airlight[1],
                                      grid.blue.values[i] / map.airlight[2]});
    }
    const FloatPlane raw = minimumFilter(darkest, patch);
    // Guided by the base on the grid, as it is read through the base at each pixel.
    FloatPlane smooth(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            smooth.at(x, y) = base.coefficients.a.at(x, y) * grid.logLuminance.at(x, y) + base.coefficients.b.at(x, y);
        }
    }
    map.darkness.coefficients = guidedCoefficients(smooth, raw, static_cast<int>(kHazeSmoothing * patch), kHazeEps);

    // Samples evenly across the grid, for the gain that keeps the brightness.
    const int stride = std::max(1, static_cast<int>(std::sqrt(static_cast<double>(n) / kGainSamples)));
    for (int y = stride / 2; y < h; y += stride) {
        for (int x = stride / 2; x < w; x += stride) {
            const float d = map.darkness.coefficients.a.at(x, y) * smooth.at(x, y) + map.darkness.coefficients.b.at(x, y);
            map.samples.push_back({grid.red.at(x, y), grid.green.at(x, y), grid.blue.at(x, y), d});
        }
    }
    return map;
}

std::array<double, 3> dehazed(const Haze& haze, const HazeMap& map, const std::array<double, 3>& rgb, float darkness, double gain) {
    const double strength = kHazeStrength * std::clamp(haze.amount, -1.0, 1.0);
    const double floor = 1 / std::clamp(haze.limit, kHazeLimitLeast, kHazeLimitMost);
    // The smoothed map runs past the dark channel's range in deep shadow, read through a base darker
    // than the grid's; below 0 it would add haze where it is taken away, lifting the shadows of
    // foliage to a flat middle, and the other way round.
    const double d = std::clamp(static_cast<double>(darkness), 0.0, 1.0);
    double t = std::clamp(1 - strength * d, floor, 1 / floor);
    if (strength > 0 && haze.sky > 0) {
        // Colours near the airlight's are mostly sky, which the dark channel takes for thick haze:
        // they keep more of it the nearer they are.
        const double dr = rgb[0] - map.airlight[0];
        const double dg = rgb[1] - map.airlight[1];
        const double db = rgb[2] - map.airlight[2];
        const double near = (dr * dr + dg * dg + db * db) / (2 * kSkyTolerance * kSkyTolerance);
        t += (1 - t) * std::min(haze.sky, 1.0) * std::exp(-near);
    }
    std::array<double, 3> out;
    for (std::size_t c = 0; c < 3; ++c) {
        out[c] = std::max(0.0, ((rgb[c] - map.airlight[c]) / t + map.airlight[c]) * gain);
    }
    return out;
}

double hazeGain(const Haze& haze, const HazeMap& map, const std::array<double, 3>& luminance) {
    if (haze.isIdentity() || map.samples.empty()) {
        return 1;
    }
    double shift = 0;
    int count = 0;
    for (const auto& s : map.samples) {
        const std::array<double, 3> rgb{s[0], s[1], s[2]};
        const double before = luminance[0] * rgb[0] + luminance[1] * rgb[1] + luminance[2] * rgb[2];
        if (before < 1e-4) {
            continue;
        }
        const auto out = dehazed(haze, map, rgb, s[3], 1);
        const double after = luminance[0] * out[0] + luminance[1] * out[1] + luminance[2] * out[2];
        shift += std::log2(before) - std::log2(std::max(after, 1e-6));
        ++count;
    }
    return count == 0 ? 1 : std::clamp(std::exp2(shift / count), 0.25, 4.0);
}

}  // namespace iv
