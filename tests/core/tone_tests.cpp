#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <gtest/gtest.h>

#include "core/color/color.h"
#include "core/color/color_edit.h"
#include "core/color/oklab.h"

using namespace iv;

namespace {

using Rgb = std::array<double, 3>;

// One float pixel of linear values, encoded as stored.
ImageBuffer floatPixel(const Rgb& linear) {
    const ImageBuffer image = ImageBuffer::create({1, 1}, PixelFormat::Rgba32F);
    auto* p = reinterpret_cast<float*>(image.row(0));
    for (std::size_t c = 0; c < 3; ++c) {
        p[c] = static_cast<float>(srgbEncode(linear[c]));
    }
    p[3] = 1;
    return image;
}

Rgb linearOf(const ImageBuffer& image) {
    const auto* p = reinterpret_cast<const float*>(image.row(0));
    return {srgbDecode(p[0]), srgbDecode(p[1]), srgbDecode(p[2])};
}

ColorEdit toneEdit(const ToneZones& zones) {
    ColorEdit edit;
    edit.zones = zones;
    return edit;
}

// What the curve makes of a gray in linear light.
double toned(const ToneGains& gains, double linear) { return linear * gains(linear); }

}  // namespace

// Why: an untouched section must cost nothing and change nothing. Input: the zones at their
// defaults. The truth: no curve, and the same buffer back, not a copy.
TEST(Tone, AtItsDefaultsLeavesThePictureUntouched) {
    EXPECT_TRUE(toneGains({}).isIdentity());
    const ImageBuffer image = floatPixel({0.2, 0.4, 0.6});
    EXPECT_EQ(applyColor(image, toneEdit({})).data(), image.data());
}

// Why: a tone curve that turns back makes a darker place lighter than a lighter one, which looks
// like a fault in the picture; and black must stay black. Input: every slider at -max, 0 and
// +max, in every combination. The truth: gains finite and not negative, the output rising
// along the whole table wherever it is above black.
TEST(Tone, TheCurveRisesAndKeepsBlackAtEveryCombinationOfTheEnds) {
    const double z[] = {-kMaxZoneStops, 0, kMaxZoneStops};
    const double u[] = {-1, 0, 1};
    int checked = 0;
    for (const double highlights : z) {
        for (const double midtones : z) {
            for (const double shadows : z) {
                for (const double whites : z) {
                    for (const double blacks : u) {
                        for (const double contrast : u) {
                            const ToneGains gains = toneGains({highlights, midtones, shadows, whites, blacks, contrast}, 1025);
                            if (gains.isIdentity()) {
                                continue;
                            }
                            double previous = 0;
                            for (std::size_t i = 0; i < gains.gains.size(); ++i) {
                                const float gain = gains.gains[i];
                                ASSERT_TRUE(std::isfinite(gain) && gain >= 0);
                                const double x = kToneLowStops + (kToneHighStops - kToneLowStops) * static_cast<double>(i) / 1024;
                                const double out = std::exp2(x) * gain;
                                if (out > 0) {
                                    ASSERT_GT(out, previous) << highlights << ' ' << midtones << ' ' << shadows << ' ' << whites << ' '
                                                             << blacks << ' ' << contrast << " at " << x << " EV";
                                }
                                previous = std::max(previous, out);
                            }
                            ++checked;
                        }
                    }
                }
            }
        }
    }
    EXPECT_EQ(checked, 728);
}

// Why: Midtones is a gain about middle gray, what photographers mean by midtones. Input: +1 EV of
// Midtones. The truth: middle gray, 18 %, a stop brighter within a tenth of a stop; white moved
// by under a third of a stop and -8 EV by almost nothing.
TEST(Tone, MidtonesRaiseMiddleGrayByAStopAndTheEndsMuchLess) {
    const ToneGains gains = toneGains({.midtones = 1});
    EXPECT_NEAR(std::log2(toned(gains, 0.18) / 0.18), 1, 0.1);
    EXPECT_LT(std::log2(toned(gains, 1.0)), 0.33);
    EXPECT_LT(std::log2(toned(gains, std::exp2(-8)) / std::exp2(-8)), 0.05);
}

// Why: lowering Whites is how what exposure pushed past white comes back under it, before it is
// clipped. Input: gray float patches at 0.375 and 0.75 raised by +2 EV to 1.5 and 3.0, then
// Whites at -2 EV, and Highlights at -2 EV alone. The truth: with Whites both under white and
// still in order; Highlights, fading out by white, lowers each less than Whites does.
// Why: each slider should move its own tones and leave its neighbours' mostly alone, or two
// sliders do one job and neither can be set apart. Input: each zone at +2 EV, and where it
// takes a tone in the middle of a neighbour. The truth, in stops moved: Whites at the centre of
// Highlights (-1.25 EV) under 0.25; Highlights at +1.5 EV, what Whites pulls back, under 0.5;
// Shadows at 0.3 % of white (-8.4 EV), Blacks' tones, under 0.25; Highlights at the centre of
// Shadows and Shadows at white barely, under 0.05; and each zone moves its own centre by 1.9 or
// more.
TEST(Tone, EachZoneLeavesItsNeighboursTonesMostlyAlone) {
    const auto moved = [](const ToneZones& zones, double stops) { return std::log2(toneGains(zones)(std::exp2(stops))); };
    EXPECT_LT(moved({.whites = 2}, -1.25), 0.25);
    EXPECT_LT(moved({.highlights = 2}, 1.5), 0.5);
    EXPECT_LT(moved({.shadows = 2}, std::log2(0.003)), 0.25);
    EXPECT_LT(moved({.highlights = 2}, -5), 0.05);
    EXPECT_LT(moved({.shadows = 2}, 0), 0.05);
    EXPECT_GE(moved({.whites = 2}, 2), 1.9);
    EXPECT_GE(moved({.highlights = 2}, -1.25), 1.9);
    EXPECT_GE(moved({.midtones = 2}, -2.5), 1.9);
    EXPECT_GE(moved({.shadows = 2}, -5), 1.9);
}

TEST(Tone, WhitesBringWhatExposurePushedPastWhiteBackUnderIt) {
    const auto through = [](const ToneZones& zones, double value) {
        ColorEdit edit = toneEdit(zones);
        edit.exposure = 2;
        return linearOf(applyColor(floatPixel({value, value, value}), edit))[1];
    };
    const double dim = through({.whites = -2}, 0.375);
    const double bright = through({.whites = -2}, 0.75);
    EXPECT_LT(bright, 1);
    EXPECT_GT(bright, dim);
    EXPECT_GT(through({.highlights = -2}, 0.375), dim);
    EXPECT_GT(through({.highlights = -2}, 0.75), bright);
}

// Why: float pictures can hold values far past white, beyond the table's top. Input: grays at
// 2^9 and 2^10 times white, with Whites lowered. The truth: still in order, a stop apart, in
// the curve and through the edit.
TEST(Tone, FloatValuesBeyondTheTableKeepTheirOrder) {
    const ToneGains gains = toneGains({.whites = -1});
    EXPECT_NEAR(toned(gains, 1024) / toned(gains, 512), 2, 1e-6);
    const double low = linearOf(applyColor(floatPixel({512, 512, 512}), toneEdit({.whites = -1})))[0];
    const double high = linearOf(applyColor(floatPixel({1024, 1024, 1024}), toneEdit({.whites = -1})))[0];
    EXPECT_NEAR(high / low, 2, 1e-3);
}

// Why: tone scales a pixel's channels together, so tones change and hue does not; what is still
// past white is then fitted by chroma. Input: a float red lifted by Midtones; an 8-bit red raised
// past white by Whites, and the same red as floats, which are not fitted. The truth: the float
// red keeps its ratios; the 8-bit red has red at 255, and its other channels raised towards its
// gray, above what the floats have there, where clipping would leave them.
TEST(Tone, KeepsTheRatioOfTheChannelsThenFitsWhatPassesWhite) {
    const Rgb red{0.3, 0.04, 0.02};
    const Rgb out = linearOf(applyColor(floatPixel(red), toneEdit({.midtones = 1})));
    EXPECT_GT(out[0], red[0] * 1.2);
    EXPECT_NEAR(out[1] / out[0], red[1] / red[0], 1e-5);
    EXPECT_NEAR(out[2] / out[0], red[2] / red[0], 1e-5);

    const ImageBuffer image = ImageBuffer::create({1, 1}, PixelFormat::Bgrx8);
    auto* p = reinterpret_cast<std::uint8_t*>(image.row(0));
    p[0] = 20;
    p[1] = 30;
    p[2] = 220;
    ColorEdit edit = toneEdit({.whites = 2});
    edit.shoulder = false;  // which would bring it under white first
    const ImageBuffer fitted = applyColor(image, edit);
    const Rgb unfitted = linearOf(applyColor(floatPixel({srgbDecode(220 / 255.0), srgbDecode(30 / 255.0), srgbDecode(20 / 255.0)}), edit));
    const auto* f = reinterpret_cast<const std::uint8_t*>(fitted.row(0));
    EXPECT_EQ(f[2], 255);
    EXPECT_GT(unfitted[0], 1);
    EXPECT_GT(f[1], srgbEncode(unfitted[1]) * 255 + 5);
}

// Why: contrast is an S-curve about middle gray that keeps both ends of its range. Input:
// contrast at +1 and -1. The truth: white and -10 EV where they were, within what the table's
// spacing allows next to the bend at white; middle gray too; the slope there, in stops out per
// stop in, 2 and a half; and the slopes at the ends finite, so the tones next to white are
// neither squeezed flat nor torn apart.
TEST(Tone, ContrastKeepsItsEndsAndHasItsSlopeAtMiddleGray) {
    for (const double contrast : {1.0, -1.0}) {
        const ToneGains gains = toneGains({.contrast = contrast});
        EXPECT_NEAR(toned(gains, 1), 1, 2e-3);
        EXPECT_NEAR(toned(gains, std::exp2(-10)) / std::exp2(-10), 1, 2e-3);
        EXPECT_NEAR(toned(gains, 0.18) / 0.18, 1, 1e-3);
        const double d = 0.05;
        const double slope = (std::log2(toned(gains, 0.18 * std::exp2(d))) - std::log2(toned(gains, 0.18 * std::exp2(-d)))) / (2 * d);
        EXPECT_NEAR(slope, std::exp2(contrast), 0.05) << contrast;
        const double atWhite = (std::log2(toned(gains, std::exp2(-0.02))) - std::log2(toned(gains, std::exp2(-0.07)))) / 0.05;
        EXPECT_GT(atWhite, 0.1) << contrast;
        EXPECT_LT(atWhite, 5) << contrast;
    }
}

// Why: Blacks sets where black begins, or lifts the darkest tones, and leaves white alone.
// Input: Blacks at -1 and +1. The truth: at -1, 1 % of white becomes black and white stays; at
// +1, a deep shadow gains more than a stop and white stays.
TEST(Tone, BlacksSetTheBlackPointOrLiftTheDarkestTones) {
    const ToneGains crushed = toneGains({.blacks = -1});
    EXPECT_EQ(toned(crushed, 0.01), 0);
    EXPECT_NEAR(toned(crushed, 1), 1, 1e-4);
    const ToneGains lifted = toneGains({.blacks = 1});
    EXPECT_GT(toned(lifted, 0.001), 0.002);
    EXPECT_NEAR(toned(lifted, 1), 1, 1e-4);
}

// Why: a gray picture has tones to set. Input: an 8-bit gray pixel and +1 EV of Midtones. The
// truth: one channel still, brighter.
TEST(Tone, AGrayPictureTakesTone) {
    const ImageBuffer gray = ImageBuffer::create({1, 1}, PixelFormat::Gray8);
    *reinterpret_cast<std::uint8_t*>(gray.row(0)) = 100;
    const ImageBuffer out = applyColor(gray, toneEdit({.midtones = 1}));
    EXPECT_EQ(out.format(), PixelFormat::Gray8);
    EXPECT_GT(*reinterpret_cast<const std::uint8_t*>(out.row(0)), 120);
}

// Why: what a pixel's tone is read from decides how saturated colours fare; luminance takes a
// saturated blue for a shadow. Input: a float blue at 0.3, Shadows +2 EV, read by luminance
// and by the brightest channel. The truth: by luminance it is lifted more than twice over; by
// the brightest channel, a midtone, it moves by under a tenth.
TEST(Tone, TheNormDecidesWhetherASaturatedBlueIsAShadow) {
    ColorEdit edit = toneEdit({.shadows = 2});
    edit.toneNorm = ToneNorm::Luminance;
    EXPECT_GT(linearOf(applyColor(floatPixel({0, 0, 0.3}), edit))[2], 0.6);
    edit.toneNorm = ToneNorm::BrightestChannel;
    EXPECT_LT(linearOf(applyColor(floatPixel({0, 0, 0.3}), edit))[2], 0.33);
}

namespace {

double totalOf(const StopsHistogram& histogram) {
    double total = 0;
    for (const double n : histogram.counts) {
        total += n;
    }
    return total;
}

// The bin with the most pixels.
int peakOf(const StopsHistogram& histogram) {
    return static_cast<int>(std::max_element(histogram.counts.begin(), histogram.counts.end()) - histogram.counts.begin());
}

int binOfStops(double stops) {
    return static_cast<int>((stops - StopsHistogram::kLowStops) / (StopsHistogram::kHighStops - StopsHistogram::kLowStops) * StopsHistogram::kBins);
}

}  // namespace

// Why: the graph of Tone draws the picture's tones in stops, read as Tone reads them. Input:
// a float picture of middle gray (18 % of the light) and of black, then a saturated blue at 0.3,
// read by the brightest channel and by luminance. The truth: the gray in the bin of -2.47 EV,
// black in the first bin; the blue at -1.74 EV by its brightest channel, -5.5 EV by luminance.
TEST(ToneGraph, CountsTonesInStopsAsToneReadsThem) {
    const ImageBuffer image = ImageBuffer::create({2, 1}, PixelFormat::Rgba32F);
    auto* p = reinterpret_cast<float*>(image.row(0));
    const auto gray = static_cast<float>(srgbEncode(0.18));
    p[0] = p[1] = p[2] = gray;
    p[3] = 1;
    p[4] = p[5] = p[6] = 0;
    p[7] = 1;
    const StopsHistogram tones = stopsHistogramOf(std::array{image}, ColorEdit{});
    EXPECT_DOUBLE_EQ(tones.counts[static_cast<std::size_t>(binOfStops(std::log2(0.18)))], 1);
    EXPECT_DOUBLE_EQ(tones.counts[0], 1);

    const ImageBuffer blue = floatPixel({0, 0, 0.3});
    EXPECT_EQ(peakOf(stopsHistogramOf(std::array{blue}, ColorEdit{})), binOfStops(std::log2(0.3)));
    ColorEdit byLuminance;
    byLuminance.toneNorm = ToneNorm::Luminance;
    EXPECT_EQ(peakOf(stopsHistogramOf(std::array{blue}, byLuminance)), binOfStops(std::log2(0.3 * 0.0722)));
}

// Why: the tones after Tone are drawn by moving the tones before along its curve, without
// reading the picture again; a stretch must leave no gaps and nothing may be lost. Input: tones
// spread over two stops, moved by a stop, and stretched to twice their width. The truth: the
// total kept both times, the peak a stop up, and no empty bin inside the stretched range.
TEST(ToneGraph, MovesTonesAlongACurveKeepingTheTotal) {
    StopsHistogram before;
    for (int bin = binOfStops(-4); bin < binOfStops(-2); ++bin) {
        before.counts[static_cast<std::size_t>(bin)] = 100 + bin;
    }
    const StopsHistogram shifted = remapped(before, [](double s) { return s + 1; });
    EXPECT_NEAR(totalOf(shifted), totalOf(before), 1e-6);
    EXPECT_NEAR(peakOf(shifted), peakOf(before) + 20, 1);
    const StopsHistogram stretched = remapped(before, [](double s) { return -3 + 2 * (s + 3); });
    EXPECT_NEAR(totalOf(stretched), totalOf(before), 1e-6);
    for (int bin = binOfStops(-5) + 1; bin < binOfStops(-1) - 1; ++bin) {
        EXPECT_GT(stretched.counts[static_cast<std::size_t>(bin)], 0) << bin;
    }
}

// Why: the graph shows exposure and tone together, and with neither it must show the tones as
// they are. Input: middle gray tones, no edit, then +1 EV, then +1 EV of Midtones. The truth: no
// edit gives the identity and the same tones; exposure moves the curve and the tones a stop up;
// the curve agrees with what applying gives a gray.
TEST(ToneGraph, ShowsExposureAndToneTogether) {
    StopsHistogram before;
    before.counts[static_cast<std::size_t>(binOfStops(std::log2(0.18)))] = 1000;
    const ToneGraph none = toneGraph(before, ColorEdit{}, 13);
    EXPECT_EQ(none.after, before);
    for (std::size_t i = 0; i < none.curve.size(); ++i) {
        EXPECT_NEAR(none.curve[i], ToneGraph::kGraphLowStops + static_cast<double>(i), 1e-9);
    }
    ColorEdit exposed;
    exposed.exposure = 1;
    const ToneGraph brighter = toneGraph(before, exposed, 13);
    EXPECT_NEAR(brighter.curve[4], -6 + 1, 1e-6);
    EXPECT_NEAR(peakOf(brighter.after), peakOf(before) + 20, 1);

    const ColorEdit toned = toneEdit({.midtones = 1});
    const ToneGraph graph = toneGraph(before, toned, 241);
    const double applied = linearOf(applyColor(floatPixel({std::exp2(-3.0), std::exp2(-3.0), std::exp2(-3.0)}), toned))[0];
    EXPECT_NEAR(graph.curve[140], std::log2(applied), 1e-3) << "-3 EV is point 140 of 241 from -10 to 2";
}

// Why: in the shadows, neighbouring 8-bit values lie further apart than a bin, and counting
// each at one point drew the graph as a comb with empty bins between the values. Input: an 8-bit
// gray ramp of every value from 0 to 255. The truth: no empty bin from -12 EV (value 1) to white,
// and every pixel counted.
TEST(ToneGraph, EightBitShadowsLeaveNoEmptyBins) {
    const ImageBuffer ramp = ImageBuffer::create({256, 1}, PixelFormat::Gray8);
    auto* p = reinterpret_cast<std::uint8_t*>(ramp.row(0));
    for (int x = 0; x < 256; ++x) {
        p[x] = static_cast<std::uint8_t>(x);
    }
    const StopsHistogram tones = stopsHistogramOf(std::array{ramp}, ColorEdit{});
    EXPECT_NEAR(totalOf(tones), 256, 1e-6);
    for (int bin = binOfStops(-12); bin < binOfStops(0); ++bin) {
        EXPECT_GT(tones.counts[static_cast<std::size_t>(bin)], 0) << StopsHistogram::stopsAt(bin) << " EV";
    }
}
