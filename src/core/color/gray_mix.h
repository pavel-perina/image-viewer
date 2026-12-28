#pragma once

#include <array>
#include <cstddef>

#include "core/color/white_balance.h"

namespace iv {

// How bright each colour becomes when a picture is turned to gray (adjust-colours.md, Black and
// white). Without any gain it is the gray of the colour's lightness in Oklab, as Grayscale >
// Perceptual Lightness gives.
struct GrayMix {
    enum Colour : std::size_t { Red, Orange, Yellow, Green, Cyan, Blue, Violet, Magenta };
    static constexpr std::size_t kColours = 8;
    // Where each colour lies around the circle of hues in Oklab, in degrees, rising.
    static constexpr std::array<double, kColours> kHues{29, 60, 100, 140, 195, 255, 300, 340};

    // In stops, for the colours above.
    std::array<double, kColours> stops{};

    bool operator==(const GrayMix&) const = default;
};

// How far a colour can be moved, in stops.
inline constexpr double kMaxGrayMixStops = 3;

// The colour filters of black and white photography, as gains that can be changed further.
enum class GrayFilter { None, Yellow, Orange, Red, Green, Blue };
GrayMix grayFilterMix(GrayFilter filter);

// How much of each colour's gain a hue takes, in degrees: shared between the two colours it lies
// between, along a smooth curve, so that together they always make 1.
std::array<double, GrayMix::kColours> grayMixWeights(double hueDegrees);

// The mix that moves a hue by so many stops more, by the sliders it lies between, each by its share.
GrayMix movedAt(const GrayMix& mix, const std::array<double, GrayMix::kColours>& weights, double stops);

// How far a colour counts as one, from 0 for grays to 1, by its chroma against its lightness, so
// that a dark blue is as blue as a light one.
double grayMixPresence(double lightness, double chroma);

// From the linear RGB of a working space, its RGB to XYZ, to linear sRGB.
Matrix3 toLinearSrgb(const Matrix3& workingSpace);

// The gray a colour becomes, in linear light. toSrgb takes the picture's linear RGB to linear
// sRGB, which Oklab is defined on.
double mixedGray(const GrayMix& mix, const Matrix3& toSrgb, const std::array<double, 3>& rgb);

}  // namespace iv
