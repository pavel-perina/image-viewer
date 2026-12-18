// Haze (adjust-colours.md): the dark channel prior. Inputs are made-up scenes put behind haze by
// its model, I = J t + A (1 - t), in linear light, so the truth is the scene J, its haze t and the
// airlight A. A clear scene here has a channel near black in every patch, as the prior assumes.

#include <cmath>
#include <functional>

#include <gtest/gtest.h>

#include "core/color/color_edit.h"
#include "core/color/haze.h"
#include "core/color/oklab.h"

using namespace iv;

namespace {

const std::array<double, 3> kAir{0.85, 0.9, 0.95};

// Patches of strong colours, each with one channel at 2 % of white.
std::array<double, 3> scene(int x, int y) {
    static const std::array<std::array<double, 3>, 4> colours{{{0.6, 0.3, 0.02}, {0.02, 0.4, 0.2}, {0.3, 0.02, 0.5}, {0.5, 0.5, 0.02}}};
    return colours[static_cast<std::size_t>((x / 10 + y / 10) % 4)];
}

// Clear at the left, the haze growing to the right, t from 1 to 0.4.
double clearness(int x, int width) { return 1 - 0.6 * x / (width - 1.0); }

// Above, a band of nothing but haze, as a horizon gives, whose colour is the airlight.
constexpr int kHorizon = 12;

ImageBuffer hazyPicture(int w, int h) {
    const ImageBuffer image = ImageBuffer::create({w, h}, PixelFormat::Rgba32F);
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<float*>(image.row(y));
        for (int x = 0; x < w; ++x) {
            const auto j = scene(x, y);
            const double t = y < kHorizon ? 0.0 : clearness(x, w);
            for (std::size_t c = 0; c < 3; ++c) {
                row[4 * x + static_cast<int>(c)] = static_cast<float>(srgbEncode(j[c] * t + kAir[c] * (1 - t)));
            }
            row[4 * x + 3] = 1;
        }
    }
    return image;
}

std::array<double, 3> linearAt(const ImageBuffer& image, int x, int y) {
    const auto* p = reinterpret_cast<const float*>(image.row(y)) + 4 * x;
    return {srgbDecode(p[0]), srgbDecode(p[1]), srgbDecode(p[2])};
}

// Oklab chroma, as how colourful a place looks.
double chromaAt(const ImageBuffer& image, int x, int y) {
    const auto c = linearAt(image, x, y);
    const Oklab lab = linearToOklab(c[0], c[1], c[2]);
    return std::hypot(lab.a, lab.b);
}

}  // namespace

// The formula alone: a pixel put behind haze of known darkness comes back as the scene, when the
// strength takes exactly that haze away and neither the limit nor the sky holds it back.
TEST(Haze, TheModelIsInvertedExactly) {
    HazeMap map;
    map.airlight = {0.8F, 0.85F, 0.9F};
    const std::array<double, 3> scene{0.4, 0.1, 0.05};
    const double darkness = 0.5;
    const double t = 1 - kHazeStrength * darkness;
    std::array<double, 3> hazy;
    for (std::size_t c = 0; c < 3; ++c) {
        hazy[c] = scene[c] * t + map.airlight[c] * (1 - t);
    }
    const auto out = dehazed(Haze{.amount = 1, .limit = 2.5, .sky = 0}, map, hazy, static_cast<float>(darkness), 1);
    for (std::size_t c = 0; c < 3; ++c) {
        EXPECT_NEAR(out[c], scene[c], 1e-9);
    }
}

// On the whole picture: the haziest side gains the most colour, the clear side keeps its own, the
// airlight is found near the haze's colour, and the brightness stays.
TEST(Haze, TakingHazeAwayBringsBackColourWhereItWasHazy) {
    const ImageBuffer image = hazyPicture(240, 120);
    ColorEdit edit;
    edit.haze.amount = 1;
    edit.haze.sky = 0;
    const ImageBuffer out = applyColor(image, edit);

    const HazeMap map = hazeMapOf(pictureGridOf(image, {0.2126, 0.7152, 0.0722}), toneBaseOf(pictureGridOf(image, {0.2126, 0.7152, 0.0722})));
    for (std::size_t c = 0; c < 3; ++c) {
        EXPECT_NEAR(map.airlight[c], kAir[c], 0.05) << "channel " << c;
    }
    const double hazyGain = chromaAt(out, 225, 55) / chromaAt(image, 225, 55);
    const double clearGain = chromaAt(out, 15, 55) / chromaAt(image, 15, 55);
    EXPECT_GT(hazyGain, 1.4);
    EXPECT_LT(clearGain, hazyGain * 0.8);

    double before = 0;
    double after = 0;
    int n = 0;
    for (int y = kHorizon + 5; y < 120; y += 10) {
        for (int x = 5; x < 240; x += 10) {
            const auto a = linearAt(image, x, y);
            const auto b = linearAt(out, x, y);
            before += std::log2(0.2126 * a[0] + 0.7152 * a[1] + 0.0722 * a[2]);
            after += std::log2(std::max(0.2126 * b[0] + 0.7152 * b[1] + 0.0722 * b[2], 1e-6));
            ++n;
        }
    }
    EXPECT_NEAR(after / n, before / n, 0.15) << "the brightness kept, in stops";
}

// Below 0 haze is added: colour is taken away, most where there was haze already.
TEST(Haze, NegativeAmountsAddHaze) {
    const ImageBuffer image = hazyPicture(240, 120);
    ColorEdit edit;
    edit.haze.amount = -1;
    const ImageBuffer out = applyColor(image, edit);
    EXPECT_LT(chromaAt(out, 120, 55), chromaAt(image, 120, 55) * 0.9);
}

// The limit holds back how far the haziest places are stretched: a lower limit, less colour.
TEST(Haze, TheLimitHoldsBackTheHaziestPlaces) {
    const ImageBuffer image = hazyPicture(240, 120);
    ColorEdit strong;
    strong.haze = {.amount = 1, .limit = 2.5, .sky = 0};
    ColorEdit held = strong;
    held.haze.limit = 1.2;
    EXPECT_GT(chromaAt(applyColor(image, strong), 230, 55), chromaAt(applyColor(image, held), 230, 55) * 1.2);
    // Past the range it is the most the range has, as the panel offers no more.
    HazeMap map;
    map.airlight = {0.8F, 0.85F, 0.9F};
    const std::array<double, 3> hazy{0.7, 0.75, 0.8};
    EXPECT_EQ(dehazed({.amount = 1, .limit = 5, .sky = 0}, map, hazy, 1, 1), dehazed({.amount = 1, .limit = 2.5, .sky = 0}, map, hazy, 1, 1));
}

// Above the horizon, a blue sky darker than the airlight has no dark channel either and is taken
// for thick haze, so taking it away darkens it hard; spared, it keeps more of its light.
TEST(Haze, TheSkyIsSpared) {
    const int w = 200;
    const int h = 120;
    const ImageBuffer image = ImageBuffer::create({w, h}, PixelFormat::Rgba32F);
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<float*>(image.row(y));
        for (int x = 0; x < w; ++x) {
            std::array<double, 3> c{0.55, 0.68, 0.9};  // sky
            if (y >= 30 && y < 40) {
                c = kAir;  // horizon
            } else if (y >= 40) {
                const auto j = scene(x, y);
                for (std::size_t k = 0; k < 3; ++k) {
                    c[k] = j[k] * 0.6 + kAir[k] * 0.4;
                }
            }
            for (int k = 0; k < 3; ++k) {
                row[4 * x + k] = static_cast<float>(srgbEncode(c[static_cast<std::size_t>(k)]));
            }
            row[4 * x + 3] = 1;
        }
    }
    // The sky against the horizon, as keeping the brightness lifts the whole picture alike.
    const auto stops = [](const ImageBuffer& picture, int y) {
        const auto c = linearAt(picture, 100, y);
        return std::log2(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]);
    };
    const auto skyDarkened = [&](double sky) {
        ColorEdit edit;
        edit.haze = {.amount = 1, .limit = 2, .sky = sky};
        const ImageBuffer out = applyColor(image, edit);
        return (stops(image, 10) - stops(image, 35)) - (stops(out, 10) - stops(out, 35));
    };
    const double unspared = skyDarkened(0);
    const double spared = skyDarkened(1);
    EXPECT_GT(unspared, 0.3) << "darkened, in stops against the horizon";
    EXPECT_LT(spared, unspared * 0.7);
}

// Haze 0 is no edit.
TEST(Haze, ZeroIsTheIdentity) {
    ColorEdit edit;
    edit.haze.limit = 2.5;
    edit.haze.sky = 1;
    EXPECT_TRUE(edit.isIdentity());
    edit.haze.amount = 0.1;
    EXPECT_FALSE(edit.isIdentity());
}

// Why: distant trees went to a flat middle gray with Haze, and gained texture below 0. The haze
// map must be smooth at the scale of foliage: if it followed the texture, lighter leaves, nearer
// the airlight's colour, were taken for hazier and darkened more than the dark ones, most where
// the filter learnt from the edge against the sky that light means haze. Input: a textured dark
// green behind half its light of haze, just under a blue sky and a horizon of pure haze. The truth:
// the texture keeps its order and gains depth in stops, as the haze that flattened it goes.
TEST(Haze, TextureBehindHazeGainsDepthAndKeepsItsOrder) {
    const int w = 200;
    const int h = 120;
    const ImageBuffer image = ImageBuffer::create({w, h}, PixelFormat::Rgba32F);
    const auto leaf = [](int x, int y) { return ((x / 2 + y / 2) % 2) ? 1.6 : 0.6; };
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<float*>(image.row(y));
        for (int x = 0; x < w; ++x) {
            // Sky down to the treeline at row 50, as distant trees stand against it.
            std::array<double, 3> c = y < kHorizon ? kAir : std::array<double, 3>{0.55, 0.68, 0.9};
            if (y >= 50) {
                const double l = leaf(x, y);
                const std::array<double, 3> j{0.04 * l, 0.09 * l, 0.03 * l};
                for (std::size_t k = 0; k < 3; ++k) {
                    c[k] = j[k] * 0.5 + kAir[k] * 0.5;
                }
            }
            for (int k = 0; k < 3; ++k) {
                row[4 * x + k] = static_cast<float>(srgbEncode(c[static_cast<std::size_t>(k)]));
            }
            row[4 * x + 3] = 1;
        }
    }
    const auto depth = [&](const ImageBuffer& picture) {
        double light = 0;
        double dark = 0;
        int n = 0;
        for (int y = 52; y < 64; ++y) {
            for (int x = 90; x < 110; ++x) {
                const auto c = linearAt(picture, x, y);
                const double stops = std::log2(std::max(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2], 1e-6));
                (leaf(x, y) > 1 ? light : dark) += stops;
                ++n;
            }
        }
        return (light - dark) / (n / 2);
    };
    const double before = depth(image);
    for (const double amount : {0.5, 1.0}) {
        ColorEdit edit;
        edit.haze.amount = amount;
        EXPECT_GT(depth(applyColor(image, edit)), before * 1.2) << "at " << amount;
    }
    ColorEdit added;
    added.haze.amount = -1;
    const double flattened = depth(applyColor(image, added));
    EXPECT_GT(flattened, 0) << "the order kept";
    EXPECT_LT(flattened, before) << "adding haze takes depth away";
}

// Why: on a photo of distant trees, Haze lifted the shadows of foliage to a flat middle green and
// below 0 deepened them: the smoothed map ran below 0 in deep shadow, where t then passed 1 and
// added haze instead of taking it away. The truth: a place the map reads as clearer than clear is
// left as it is, either way.
TEST(Haze, AMapBelowZeroLeavesThePixelAlone) {
    HazeMap map;
    map.airlight = {0.45F, 0.55F, 0.6F};
    const std::array<double, 3> shadow{0.01, 0.03, 0.005};
    for (const double amount : {1.0, -1.0}) {
        const auto out = dehazed(Haze{.amount = amount, .limit = 2, .sky = 0}, map, shadow, -0.4F, 1);
        for (std::size_t c = 0; c < 3; ++c) {
            EXPECT_NEAR(out[c], shadow[c], 1e-12) << "amount " << amount << ", channel " << c;
        }
    }
}
