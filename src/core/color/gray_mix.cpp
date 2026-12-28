#include "core/color/gray_mix.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/color/color.h"
#include "core/color/oklab.h"

namespace iv {

namespace {

// Chroma against lightness: a gray's noise stays under the first, a pale sky is about 0.1.
constexpr double kPresenceFrom = 0.01;
constexpr double kPresenceFull = 0.12;
// Added to the lightness, so that the noise of near-black does not count as strong colour.
constexpr double kPresenceFloor = 0.05;

}  // namespace

GrayMix grayFilterMix(GrayFilter filter) {
    switch (filter) {
    //                              red  orange yellow green cyan  blue  violet magenta
    case GrayFilter::Yellow: return {{0.1, 0.2, 0.3, 0.1, -0.3, -0.7, -0.6, -0.1}};
    case GrayFilter::Orange: return {{0.5, 0.6, 0.4, -0.1, -0.7, -1.2, -0.9, 0.1}};
    case GrayFilter::Red:    return {{1.0, 0.8, 0.3, -0.6, -1.3, -1.8, -0.8, 0.5}};
    case GrayFilter::Green:  return {{-0.6, -0.2, 0.3, 0.6, 0.1, -0.5, -0.8, -0.7}};
    case GrayFilter::Blue:   return {{-1.2, -1.0, -0.8, -0.4, 0.4, 0.9, 0.8, 0.2}};
    case GrayFilter::None:   break;
    }
    return {};
}

std::array<double, GrayMix::kColours> grayMixWeights(double hueDegrees) {
    constexpr std::size_t n = GrayMix::kColours;
    double hue = std::fmod(hueDegrees, 360.0);
    if (hue < GrayMix::kHues[0]) {
        hue += 360;  // between the last colour and the first
    }
    if (hue < GrayMix::kHues[0]) {
        hue += 360;  // it was negative
    }
    std::size_t i = n - 1;
    while (hue < GrayMix::kHues[i]) {
        --i;
    }
    const std::size_t next = (i + 1) % n;
    const double end = GrayMix::kHues[next] + (next == 0 ? 360 : 0);
    const double t = std::clamp((hue - GrayMix::kHues[i]) / (end - GrayMix::kHues[i]), 0.0, 1.0);
    std::array<double, n> weights{};
    weights[next] = 0.5 * (1 - std::cos(std::numbers::pi * t));
    weights[i] = 1 - weights[next];
    return weights;
}

GrayMix movedAt(const GrayMix& mix, const std::array<double, GrayMix::kColours>& weights, double stops) {
    double squares = 0;
    for (const double w : weights) {
        squares += w * w;
    }
    GrayMix moved = mix;
    if (squares > 0) {
        for (std::size_t i = 0; i < weights.size(); ++i) {
            moved.stops[i] = std::clamp(mix.stops[i] + stops * weights[i] / squares, -kMaxGrayMixStops, kMaxGrayMixStops);
        }
    }
    return moved;
}

double grayMixPresence(double lightness, double chroma) {
    const double t = std::clamp((chroma / (std::max(lightness, 0.0) + kPresenceFloor) - kPresenceFrom) / (kPresenceFull - kPresenceFrom), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

Matrix3 toLinearSrgb(const Matrix3& workingSpace) { return rgbToXyz(kSrgbPrimaries).inverse() * workingSpace; }

double mixedGray(const GrayMix& mix, const Matrix3& toSrgb, const std::array<double, 3>& rgb) {
    const std::array<double, 3> srgb = toSrgb * rgb;
    const Oklab lab = linearToOklab(srgb[0], srgb[1], srgb[2]);
    const double gray = lab.L * lab.L * lab.L;
    const double presence = grayMixPresence(lab.L, std::hypot(lab.a, lab.b));
    if (presence == 0 || mix == GrayMix{}) {
        return gray;
    }
    const auto weights = grayMixWeights(std::atan2(lab.b, lab.a) * 180 / std::numbers::pi);
    double stops = 0;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        stops += weights[i] * mix.stops[i];
    }
    return gray * std::exp2(stops * presence);
}

}  // namespace iv
