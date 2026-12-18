#pragma once

#include <array>
#include <vector>

#include "core/color/local_tone.h"

namespace iv {

// Haze (adjust-colours.md): the dark channel prior of He, Sun and Tang (2009). In linear light a
// hazy picture is I = J t + A (1 - t): the scene J seen through haze of the colour A, the
// airlight, of which a fraction 1 - t is added where the scene is far. The darkest channel of a
// patch of a clear scene is near black, so what lifts it is haze: t is read from it, smoothed by
// the guided filter, and J = (I - A) / t + A brings the scene back.
struct Haze {
    // -1 to 1: how much haze is taken away; below 0 it is added.
    double amount = 0;
    // The most the contrast of the haziest places is raised, from kHazeLimitLeast to
    // kHazeLimitMost times: what keeps the effect from being too strong.
    double limit = 2;
    // 0 to 1: how much colours near the airlight's, mostly sky, are spared.
    double sky = 0.5;

    bool isIdentity() const { return amount == 0; }
    bool operator==(const Haze&) const = default;
};

// At amount 1, the share of the haze taken away where the dark channel says all of it is haze, as
// He, Sun and Tang leave a little. The prototype stretched the haziest places up to 4 times and
// darkened sky and distance heavily; the limit holds them to 2 times unless set higher.
inline constexpr double kHazeStrength = 0.95;
// The range of the limit, where it does something: at 1.2 it holds back haze over 18 % thick, at 2.5
// only over 63 %, so a higher one would look the same.
inline constexpr double kHazeLimitLeast = 1.2;
inline constexpr double kHazeLimitMost = 2.5;

// What Haze reads of a picture: how hazy each place is, the dark channel of I / A smoothed and read
// through the base of the picture's tone, the airlight, and a few samples of the picture to keep
// its brightness by. Through the base rather than the pixel's own luminance: within foliage the
// filter learnt that lighter means hazier, so lit leaves were darkened down to their shadows and
// the texture went flat. The base has big edges, as trees against the sky, but no texture.
struct HazeMap {
    GuidedMap darkness;
    std::array<float, 3> airlight{1, 1, 1};
    std::vector<std::array<float, 4>> samples;  // linear R, G, B and darkness, across the grid

    bool empty() const { return darkness.empty(); }
};
HazeMap hazeMapOf(const PictureGrid& grid, const ToneBase& base);

// A pixel's linear RGB with the haze taken away or added, given its darkness from the map; then
// times gain, which keeps the picture's brightness.
std::array<double, 3> dehazed(const Haze& haze, const HazeMap& map, const std::array<double, 3>& rgb, float darkness, double gain);

// The gain that keeps the mean of the samples' log luminance where it was, so that Haze changes
// contrast and colour rather than exposure.
double hazeGain(const Haze& haze, const HazeMap& map, const std::array<double, 3>& luminance);

}  // namespace iv
