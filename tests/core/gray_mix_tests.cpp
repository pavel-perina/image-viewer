// Colours turned to gray by how bright each is to become (adjust-colours.md, Black and white).
// Inputs are made-up colours and pictures; the truth is what the sliders promise, in stops.

#include <cmath>
#include <numbers>

#include <gtest/gtest.h>

#include "core/color/color_edit.h"
#include "core/color/gray_mix.h"
#include "core/color/oklab.h"
#include "core/edit/image_ops.h"

using namespace iv;

namespace {

const Matrix3 kSame = toLinearSrgb(rgbToXyz(kSrgbPrimaries));

std::array<double, 3> colour(double lightness, double chroma, double hue) {
    const double h = hue * std::numbers::pi / 180;
    const LinearRgb c = oklabToLinear({lightness, chroma * std::cos(h), chroma * std::sin(h)});
    return {c.r, c.g, c.b};
}

double stopsMoved(const GrayMix& mix, const std::array<double, 3>& c) {
    return std::log2(mixedGray(mix, kSame, c) / mixedGray({}, kSame, c));
}

// A float picture of two halves, stored encoded as the edit reads it.
ImageBuffer halves(int w, int h, const std::array<double, 3>& left, const std::array<double, 3>& right) {
    const ImageBuffer image = ImageBuffer::create({w, h}, PixelFormat::Rgba32F);
    for (int y = 0; y < h; ++y) {
        auto* p = reinterpret_cast<float*>(image.row(y));
        for (int x = 0; x < w; ++x, p += 4) {
            const auto& c = x < w / 2 ? left : right;
            for (std::size_t i = 0; i < 3; ++i) {
                p[i] = static_cast<float>(srgbEncode(c[i]));
            }
            p[3] = 1;
        }
    }
    return image;
}

double linearAt(const ImageBuffer& image, int x, int y, int channel = 0) {
    return srgbDecode(reinterpret_cast<const float*>(image.row(y))[4 * x + channel]);
}

}  // namespace

// Why: opening Black and White must not surprise anyone who knows the one-click command. Input: an
// 8-bit picture of many colours. The truth: Grayscale >
// Perceptual Lightness, but for one step of 255 in few pixels, as that one rounds through a table.
TEST(GrayMix, WithoutGainsItIsPerceptualLightness) {
    const ImageBuffer image = ImageBuffer::create({256, 64}, PixelFormat::Bgrx8);
    for (int y = 0; y < 64; ++y) {
        auto* p = reinterpret_cast<std::uint8_t*>(image.row(y));
        for (int x = 0; x < 256; ++x, p += 4) {
            p[0] = static_cast<std::uint8_t>(x);
            p[1] = static_cast<std::uint8_t>(y * 4);
            p[2] = static_cast<std::uint8_t>((x * 7 + y * 13) % 256);
            p[3] = 255;
        }
    }
    ColorEdit edit;
    edit.grayMix = GrayMix{};
    const ImageBuffer mixed = applyColor(image, edit);
    const ImageBuffer plain = toGray(image, GrayMethod::Lightness);
    int different = 0;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 256 * 4; ++x) {
            const int off = std::abs(int(reinterpret_cast<const std::uint8_t*>(mixed.row(y))[x]) - int(reinterpret_cast<const std::uint8_t*>(plain.row(y))[x]));
            ASSERT_LE(off, 1) << x << ' ' << y;
            different += off;
        }
    }
    EXPECT_LT(different, 64 * 256 * 4 / 50);
}

// Each slider moves its own colour by what it says, and one two places away not at all.
TEST(GrayMix, ASliderMovesItsOwnColour) {
    for (std::size_t i = 0; i < GrayMix::kColours; ++i) {
        GrayMix mix;
        mix.stops[i] = 1;
        EXPECT_NEAR(stopsMoved(mix, colour(0.6, 0.1, GrayMix::kHues[i])), 1, 1e-6) << i;
        EXPECT_NEAR(stopsMoved(mix, colour(0.6, 0.1, GrayMix::kHues[(i + 2) % GrayMix::kColours])), 0, 1e-6) << i;
    }
}

// Why: a sky is no single hue, and a jump between two sliders would draw a line across it. Input:
// neighbouring sliders far apart, and hues a tenth of a degree from each other, all around. The
// truth: small steps, and with every slider alike the same gain at every hue.
TEST(GrayMix, NeighbouringHuesNeverJump) {
    const GrayMix zigzag{{2, -2, 2, -2, 2, -2, 2, -2}};
    const GrayMix level{{1, 1, 1, 1, 1, 1, 1, 1}};
    double before = stopsMoved(zigzag, colour(0.6, 0.1, -180));
    for (double hue = -179.9; hue <= 180; hue += 0.1) {
        const auto c = colour(0.6, 0.1, hue);
        const double now = stopsMoved(zigzag, c);
        EXPECT_LT(std::abs(now - before), 0.03) << hue;
        EXPECT_NEAR(stopsMoved(level, c), 1, 1e-6) << hue;
        before = now;
    }
}

// Why: gray walls and clouds must hold still while the sky is darkened, and their colour noise must
// not be drawn. Input: grays, and grays off by a trace of colour, under the strongest filter. The
// truth: grays exactly as they were, near-grays within a hundredth of a stop.
TEST(GrayMix, GraysStayWhereTheyAre) {
    const GrayMix red = grayFilterMix(GrayFilter::Red);
    for (const double v : {0.001, 0.05, 0.4, 1.0}) {
        EXPECT_NEAR(mixedGray(red, kSame, {v, v, v}), v, 1e-6 * v) << v;
    }
    for (int hue = 0; hue < 360; hue += 30) {
        EXPECT_LT(std::abs(stopsMoved(red, colour(0.7, 0.008, hue))), 0.01) << hue;
    }
}

// Why: a blue in the shadow holds little chroma, yet it is blue. Input: one blue at falling
// exposure. The truth: the filter darkens it nearly as much, down to 5 stops below.
TEST(GrayMix, ADarkBlueIsStillBlue) {
    const GrayMix red = grayFilterMix(GrayFilter::Red);
    const auto blue = colour(0.6, 0.12, GrayMix::kHues[GrayMix::Blue]);
    const double bright = stopsMoved(red, blue);
    EXPECT_NEAR(bright, -1.8, 0.01);
    for (const double stops : {-1.0, -3.0, -5.0}) {
        const double k = std::exp2(stops);
        EXPECT_NEAR(stopsMoved(red, {blue[0] * k, blue[1] * k, blue[2] * k}), bright, 0.1) << stops;
    }
}

// Why: Clarity read the picture's own luminance, where a sky and leaves may be alike, while a red
// filter sets them far apart: the edge it makes was taken for detail. Input: a blue and a yellow half
// of one lightness, under the red filter, with full Clarity. The truth: the same mixed gray given as
// a gray picture; and well inside each half nothing moves, as there is no detail there.
TEST(GrayMix, ClarityReadsTheMixedGray) {
    const auto blue = colour(0.65, 0.12, 255);
    const auto yellow = colour(0.65, 0.12, 100);
    const ImageBuffer image = halves(400, 120, blue, yellow);
    ColorEdit edit;
    edit.shoulder = false;
    edit.grayMix = grayFilterMix(GrayFilter::Red);
    const ImageBuffer mixed = applyColor(image, edit);
    ASSERT_GT(std::log2(linearAt(mixed, 350, 60) / linearAt(mixed, 50, 60)), 1.5);
    edit.local.clarity = 1;
    const ImageBuffer both = applyColor(image, edit);
    edit.grayMix.reset();
    const ImageBuffer after = applyColor(mixed, edit);
    for (int x = 0; x < 400; x += 7) {
        EXPECT_NEAR(std::log2(linearAt(both, x, 60) / linearAt(after, x, 60)), 0, 1e-3) << x;
        EXPECT_EQ(linearAt(both, x, 60, 0), linearAt(both, x, 60, 2));
    }
    for (const int x : {20, 380}) {
        EXPECT_NEAR(std::log2(linearAt(both, x, 60) / linearAt(mixed, x, 60)), 0, 0.02) << x;
    }
}

// Why: settings that make or change colour have no meaning in gray. Input: all of them at once
// with a mix. The truth: the picture the mix alone gives.
TEST(GrayMix, ColourSettingsAreLeftOut) {
    const ImageBuffer image = halves(64, 32, colour(0.6, 0.1, 30), colour(0.5, 0.1, 250));
    ColorEdit edit;
    edit.grayMix = grayFilterMix(GrayFilter::Yellow);
    const ImageBuffer alone = applyColor(image, edit);
    edit.whiteBalance = {4000, 0};
    edit.chroma = 1.5;
    edit.vibrance = 0.5;
    const ImageBuffer all = applyColor(image, edit);
    for (const int x : {5, 60}) {
        for (int c = 0; c < 3; ++c) {
            EXPECT_EQ(linearAt(all, x, 9, c), linearAt(alone, x, 9, c));
        }
    }
}

// Why: haze is known by its colour, the darkest channel of a place, which the gray no longer has.
// Input: blue and yellow halves with haze laid over, under a red filter. The truth: the same as
// taking the haze from the colours by an edit of its own and mixing the result after.
TEST(GrayMix, HazeIsTakenFromTheColoursBeforeTheMix) {
    auto hazy = [](std::array<double, 3> c) {
        for (double& v : c) {
            v = 0.5 * v + 0.35;
        }
        return c;
    };
    const ImageBuffer image = halves(400, 120, hazy(colour(0.5, 0.1, 255)), hazy(colour(0.6, 0.1, 100)));
    ColorEdit haze;
    haze.shoulder = false;
    haze.haze.amount = 0.8;
    ColorEdit mix;
    mix.shoulder = false;
    mix.grayMix = grayFilterMix(GrayFilter::Red);
    ColorEdit both = haze;
    both.grayMix = mix.grayMix;
    const ImageBuffer inTurn = applyColor(applyColor(image, haze), mix);
    const ImageBuffer atOnce = applyColor(image, both);
    const ImageBuffer without = applyColor(image, mix);
    for (int x = 0; x < 400; x += 7) {
        EXPECT_NEAR(std::log2(linearAt(atOnce, x, 60) / linearAt(inTurn, x, 60)), 0, 1e-3) << x;
    }
    const auto apart = [](const ImageBuffer& gray) { return std::log2(linearAt(gray, 350, 60) / linearAt(gray, 50, 60)); };
    EXPECT_GT(std::abs(apart(atOnce) - apart(without)), 0.1) << "haze changes something here";
}

// Why: a colour dragged on the picture must follow the hand, whichever sliders it lies between.
// Input: hues on a slider and between two, over a filter. The truth: the colour moves by the stops
// asked for, and colours far around the circle stay.
TEST(GrayMix, MovingAHueMovesItByWhatIsAsked) {
    const GrayMix start = grayFilterMix(GrayFilter::Yellow);
    for (const double hue : {29.0, 45.0, 80.0, 225.0, 350.0}) {
        const GrayMix moved = movedAt(start, grayMixWeights(hue), 0.7);
        EXPECT_NEAR(stopsMoved(moved, colour(0.6, 0.1, hue)) - stopsMoved(start, colour(0.6, 0.1, hue)), 0.7, 1e-6) << hue;
        const auto across = colour(0.6, 0.1, hue + 180);
        EXPECT_NEAR(stopsMoved(moved, across), stopsMoved(start, across), 1e-6) << hue;
    }
}
