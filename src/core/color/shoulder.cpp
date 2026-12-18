#include "core/color/shoulder.h"

#include <algorithm>

namespace iv {

double shoulder(double value, double white) {
    if (white <= 1 || value <= kShoulderKnee) {
        return value;
    }
    constexpr double kRoom = 1 - kShoulderKnee;
    const double t = (value - kShoulderKnee) / kRoom;
    const double end = (white - kShoulderKnee) / kRoom;
    return kShoulderKnee + kRoom * t * (1 + t / (end * end)) / (1 + t);
}

std::array<double, 3> shouldered(const std::array<double, 3>& rgb, const std::array<double, 3>& luminance, double white) {
    // Mixing never raises the brightest channel, so under the knee there is nothing to press.
    if (white <= 1 || std::max({rgb[0], rgb[1], rgb[2]}) <= kShoulderKnee) {
        return rgb;
    }
    const auto light = [&](const std::array<double, 3>& c) { return luminance[0] * c[0] + luminance[1] * c[1] + luminance[2] * c[2]; };
    const double before = light(rgb);
    std::array<double, 3> out;
    for (std::size_t c = 0; c < 3; ++c) {
        out[c] = shoulder((1 - kShoulderMix) * rgb[c] + kShoulderMix * before, white);
    }
    const double after = light(out);
    for (double& c : out) {
        c = (c - kShoulderMix * after) / (1 - kShoulderMix);
    }
    return out;
}

}  // namespace iv
