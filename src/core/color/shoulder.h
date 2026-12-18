#pragma once

#include <array>

namespace iv {

// How light raised past white is brought back under it: instead of being cut off, it is pressed
// together above a knee, so that a sky keeps its shades. Each channel goes along the curve by
// itself, as film does it, which takes orange towards yellow on its way to white rather than
// towards pink; a little of the luminance is mixed into each channel before and taken out after,
// the idea of AgX, so that strong colours do not end at pure yellow and cyan. Where nothing is
// pressed, taking it out undoes mixing it in, so everything under the knee stays as it was.

// In linear light: about 188 of 255.
inline constexpr double kShoulderKnee = 0.5;
inline constexpr double kShoulderMix = 0.15;

// The curve on one value: itself up to the knee, leaving it at slope 1, and `white` at 1. Rising
// throughout. A white of 1 or less changes nothing.
double shoulder(double value, double white);

// A colour in linear light through the curve. It may leave the range a little, as strong colours do.
std::array<double, 3> shouldered(const std::array<double, 3>& rgb, const std::array<double, 3>& luminance, double white);

}  // namespace iv
