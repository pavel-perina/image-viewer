#include "core/color/shoulder.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>

#include <gtest/gtest.h>

#include "core/color/color.h"
#include "core/color/color_edit.h"
#include "core/color/oklab.h"

using namespace iv;

namespace {

using Rgb = std::array<double, 3>;
constexpr Rgb kLuminance{0.2126, 0.7152, 0.0722};

// One 8-bit pixel of linear light through an edit, back in linear light.
Rgb applied(const Rgb& linear, const ColorEdit& edit) {
    const ImageBuffer image = ImageBuffer::create({1, 1}, PixelFormat::Bgrx8);
    auto* p = reinterpret_cast<std::uint8_t*>(image.row(0));
    for (std::size_t c = 0; c < 3; ++c) {
        p[2 - c] = static_cast<std::uint8_t>(std::lround(255 * srgbEncode(linear[c])));
    }
    p[3] = 255;
    const ImageBuffer out = applyColor(image, edit);
    const auto* q = reinterpret_cast<const std::uint8_t*>(out.row(0));
    return {srgbDecode(q[2] / 255.0), srgbDecode(q[1] / 255.0), srgbDecode(q[0] / 255.0)};
}

double hueOf(const Rgb& c) {
    const Oklab lab = linearToOklab(c[0], c[1], c[2]);
    return std::atan2(lab.b, lab.a) * 180 / std::numbers::pi;
}

}  // namespace

// Why: the curve must not show: no step or bend at the knee, no tone overtaking a brighter one,
// and the brightest tone exactly white. Input: whites from just over 1 to +3 EV. The truth:
// itself up to the knee, slope 1 just above it, rising to 1 at the white.
TEST(Shoulder, LeavesTheKneeSmoothlyAndRisesToWhite) {
    for (const double white : {1.01, 2.0, 8.0}) {
        EXPECT_DOUBLE_EQ(shoulder(0.3, white), 0.3);
        EXPECT_NEAR((shoulder(kShoulderKnee + 1e-6, white) - kShoulderKnee) / 1e-6, 1, 1e-3) << white;
        EXPECT_NEAR(shoulder(white, white), 1, 1e-12) << white;
        double last = 0;
        for (int i = 1; i <= 1000; ++i) {
            const double v = shoulder(white * i / 1000, white);
            EXPECT_GT(v, last) << white << " at " << i;
            last = v;
        }
    }
    EXPECT_DOUBLE_EQ(shoulder(0.9, 1), 0.9) << "nothing raised, nothing pressed";
}

// Why: mixing the channels must not tint what is not pressed. Input: a strong colour under the
// knee, and grays above it. The truth: the colour exactly as it was; grays still gray.
TEST(Shoulder, ColoursUnderTheKneeAndGraysKeepTheirColour) {
    const Rgb colour{0.45, 0.02, 0.3};
    EXPECT_EQ(shouldered(colour, kLuminance, 4), colour);
    const Rgb gray = shouldered({2, 2, 2}, kLuminance, 4);
    EXPECT_NEAR(gray[0], shoulder(2, 4), 1e-12);
    EXPECT_NEAR(gray[0], gray[1], 1e-12);
    EXPECT_NEAR(gray[1], gray[2], 1e-12);
}

// Why: a sky raised by exposure went flat white over half of it. Input: 8-bit grays at +2 EV,
// where every one above 137 passes white, and the same with the shoulder off. The truth: with it
// the grays stay apart in order, only the top one white; without it they are all white.
TEST(Shoulder, RaisedHighlightsKeepTheirShades) {
    ColorEdit edit;
    edit.exposure = 2;
    double last = 0;
    for (const int level : {100, 140, 170, 200, 230, 255}) {
        const double in = srgbDecode(level / 255.0);
        const double out = applied({in, in, in}, edit)[0];
        EXPECT_GT(out, last) << level;
        last = out;
    }
    EXPECT_DOUBLE_EQ(last, 1);
    edit.shoulder = false;
    const double in = srgbDecode(170 / 255.0);
    EXPECT_DOUBLE_EQ(applied({in, in, in}, edit)[0], 1);
}

// Why: around the sun, orange raised past white went to a light pink and then white, where film
// and eyes used to it expect gold. Input: an orange at +1 and +2 EV. The truth: its hue moves
// towards yellow, not red, by no more than half way to it, and colour is left at +2 EV.
TEST(Shoulder, OrangeGoesToWhiteByWayOfGold) {
    const Rgb orange{0.8, 0.3, 0.06};
    const double yellow = hueOf({1, 1, 0});
    for (const double stops : {1.0, 2.0}) {
        ColorEdit edit;
        edit.exposure = stops;
        const Rgb out = applied(orange, edit);
        EXPECT_GT(hueOf(out), hueOf(orange)) << stops;
        EXPECT_LT(hueOf(out), yellow) << stops;
        EXPECT_LT(out[2], out[1] * 0.6) << stops << ": still gold, not white";
    }
}

// Why: a picture nobody brightened must not change. Input: edits that raise nothing past white,
// darker exposure, contrast, saturation, and ones that do. The truth: a white of 1 for the first,
// which is no shoulder, and the raised white for the others; 1 when it is off.
TEST(Shoulder, ActsOnlyWhenTonesAreRaisedPastWhite) {
    const auto white = [](const ColorEdit& edit) { return shoulderWhite(edit, toneGains(edit.zones)); };
    ColorEdit edit;
    edit.chroma = 2;
    EXPECT_EQ(white(edit), 1);
    edit.zones.contrast = 1;
    EXPECT_EQ(white(edit), 1);
    edit.exposure = -1;
    EXPECT_EQ(white(edit), 1);
    ColorEdit raised;
    raised.exposure = 1.5;
    EXPECT_NEAR(white(raised), std::exp2(1.5), 1e-9);
    raised.shoulder = false;
    EXPECT_EQ(white(raised), 1);
    ColorEdit whites;
    whites.zones.whites = 1;
    EXPECT_GT(white(whites), 1.2);
}

// Why: the graph must show the tones the picture gets. Input: +2 EV; an 8-bit gray at -1 EV, which
// the shoulder presses. The truth: the curve there is what applying gives, below white.
TEST(Shoulder, TheGraphShowsIt) {
    ColorEdit edit;
    edit.exposure = 2;
    const double out = applied({0.5, 0.5, 0.5}, edit)[0];
    const ToneGains gains = toneGains(edit.zones);
    EXPECT_NEAR(tonedStops(edit, gains, shoulderWhite(edit, gains), -1), std::log2(out), 0.02);
    EXPECT_LT(out, 0.95);
}
