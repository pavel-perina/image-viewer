// Clarity and Local tone in Apply (adjust-colours.md): the parts of the edit
// that read a pixel's surroundings. Inputs are made-up gray float pictures, stored encoded as the
// edit reads them, with tones set in stops below white; the truth is what each control promises,
// measured in stops: texture kept or raised, flat areas and the global curve left as they were.

#include <cmath>
#include <functional>

#include <gtest/gtest.h>

#include "core/color/color_edit.h"
#include "core/color/oklab.h"

using namespace iv;

namespace {

// A gray float picture whose linear light at each pixel is 2 to stops(x, y).
ImageBuffer picture(int w, int h, const std::function<double(int, int)>& stops) {
    const ImageBuffer image = ImageBuffer::create({w, h}, PixelFormat::Gray32F);
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<float*>(image.row(y));
        for (int x = 0; x < w; ++x) {
            row[x] = static_cast<float>(srgbEncode(std::exp2(stops(x, y))));
        }
    }
    return image;
}

double stopsAt(const ImageBuffer& image, int x, int y) {
    return std::log2(srgbDecode(reinterpret_cast<const float*>(image.row(y))[x]));
}

// A checker of cells of 4 pixels, half its depth above and half below the tone.
double checker(int x, int y, double tone, double depth) { return tone + (((x / 4 + y / 4) % 2) ? depth / 2 : -depth / 2); }

// The texture's depth in stops, around a place: the mean of the light cells less that of the dark.
double depthAround(const ImageBuffer& image, int cx, int cy) {
    double light = 0;
    double dark = 0;
    int n = 0;
    for (int y = cy - 8; y < cy + 8; ++y) {
        for (int x = cx - 8; x < cx + 8; ++x) {
            ((x / 4 + y / 4) % 2 ? light : dark) += stopsAt(image, x, y);
            ++n;
        }
    }
    return (light - dark) / (n / 2);
}

}  // namespace

// Shadows raised two stops, on a dark textured half beside a bright one: read by the base, every
// pixel of the shadow takes the same gain, so its texture keeps its depth exactly; the shadow is
// still lifted. The global curve is the same as before Local existed: Local 0 changes no pixel.
TEST(LocalTone, LocalShadowsKeepTheTextureInside) {
    const ImageBuffer image = picture(240, 160, [](int x, int y) { return x < 120 ? checker(x, y, -6, 0.6) : -1.0; });
    ColorEdit global;
    global.zones.shadows = 2;
    ColorEdit local = global;
    local.local.local = 1;
    const ImageBuffer before = applyColor(image, global);
    const ImageBuffer after = applyColor(image, local);
    EXPECT_NEAR(depthAround(after, 48, 80), 0.6, 0.03);
    const double lift = (stopsAt(after, 48, 80) + stopsAt(after, 52, 80)) / 2 - (stopsAt(image, 48, 80) + stopsAt(image, 52, 80)) / 2;
    EXPECT_GT(lift, 1.0);
    EXPECT_NE(depthAround(before, 48, 80), depthAround(after, 48, 80));
}

// Where there is no texture, the base is the pixel, so Local changes nothing against the global
// curve, the black point included.
TEST(LocalTone, OnFlatAreasLocalIsTheGlobalCurve) {
    const ImageBuffer image = picture(200, 100, [](int x, int) { return x < 100 ? -5.0 : -1.5; });
    ColorEdit global;
    global.zones.shadows = 1.5;
    global.zones.highlights = -1;
    global.zones.contrast = 0.4;
    global.zones.blacks = -0.5;
    ColorEdit local = global;
    local.local.local = 1;
    const ImageBuffer a = applyColor(image, global);
    const ImageBuffer b = applyColor(image, local);
    for (const int x : {20, 150}) {
        EXPECT_NEAR(stopsAt(a, x, 50), stopsAt(b, x, 50), 0.01) << "at " << x;
    }
}

// Clarity 1 doubles the stops of detail at middle gray, -1 takes them away; the tone the texture
// sits at stays.
TEST(LocalTone, ClarityScalesTheDetailAtMiddleTones) {
    const ImageBuffer image = picture(160, 160, [](int x, int y) { return checker(x, y, -2.5, 0.3); });
    ColorEdit more;
    more.local.clarity = 1;
    ColorEdit less;
    less.local.clarity = -1;
    const ImageBuffer raised = applyColor(image, more);
    const ImageBuffer lowered = applyColor(image, less);
    EXPECT_NEAR(depthAround(raised, 80, 80), 0.6, 0.05);
    EXPECT_NEAR(depthAround(lowered, 80, 80), 0.0, 0.05);
    EXPECT_NEAR((stopsAt(raised, 78, 80) + stopsAt(raised, 82, 80)) / 2, -2.5, 0.1);
}

// A flat picture has no detail, and an edge of five stops is kept by the base: Clarity leaves
// the flat sides as they were and moves the pixels right beside the edge by a quarter of a stop
// at most, where an unsharp mask of the same radius would make a halo of stops. What remains comes
// from the filter averaging its lines over the windows that cover the edge.
TEST(LocalTone, ClarityLeavesFlatAreasAndStrongEdgesAlone) {
    const ImageBuffer image = picture(200, 60, [](int x, int) { return x < 100 ? -6.0 : -1.0; });
    ColorEdit edit;
    edit.local.clarity = 1;
    const ImageBuffer out = applyColor(image, edit);
    for (const int x : {10, 60, 90, 110, 140, 190}) {
        EXPECT_NEAR(stopsAt(out, x, 30), stopsAt(image, x, 30), 0.02) << "at " << x;
    }
    for (const int x : {96, 98, 99, 100, 101, 104}) {
        EXPECT_NEAR(stopsAt(out, x, 30), stopsAt(image, x, 30), 0.25) << "at " << x;
    }
}

// Local without any zone to read changes nothing, so the edit is still the identity.
TEST(LocalTone, LocalAloneChangesNothing) {
    ColorEdit edit;
    edit.local.local = 1;
    EXPECT_TRUE(edit.isIdentity());
    edit.local.clarity = 0.5;
    EXPECT_FALSE(edit.isIdentity());
}

// Why: hills, fog and clouds differ by up to a stop or two over large parts of the picture, which
// Clarity's base follows and so does not raise. A first version raised only the faintest of them, and
// was hardly seen on photos. Input: waves, faint and deep, with fine texture at middle gray. The truth:
// at 1 both at least 1.8 times as deep and the texture as it was; at -1 shallower and never turned over.
TEST(LocalTone, AreaContrastRaisesAreasAndLeavesTexture) {
    for (const double depth : {0.3, 1.0}) {
        const auto wave = [depth](int x) { return depth * std::sin(2 * 3.14159265 * x / 200.0); };
        const ImageBuffer image = picture(600, 400, [&](int x, int y) { return checker(x, y, -2.5 + wave(x), 0.2); });
        const auto areas = [](const ImageBuffer& p) {
            const auto mean = [&](int cx) {
                double sum = 0;
                for (int y = 192; y < 208; ++y) {
                    for (int x = cx - 8; x < cx + 8; ++x) {
                        sum += stopsAt(p, x, y);
                    }
                }
                return sum / 256;
            };
            return mean(248) - mean(352);
        };
        ColorEdit more;
        more.local.area = 1;
        more.shoulder = false;
        ColorEdit less;
        less.local.area = -1;
        const ImageBuffer raised = applyColor(image, more);
        EXPECT_GT(areas(raised), 1.8 * areas(image)) << depth;
        EXPECT_NEAR(depthAround(raised, 248, 200), depthAround(image, 248, 200), 0.05) << depth;
        const double lowered = areas(applyColor(image, less));
        EXPECT_LT(lowered, 0.6 * areas(image)) << depth;
        EXPECT_GT(lowered, 0) << depth;
    }
}

// Why: so wide a filter glows widely beside a skyline, which is seen at once. Input: an edge of four
// stops between flat sides about middle gray, at full strength. The truth: past the pixels at the
// edge neither side moves by more than 0.35 stops, where a blur as strong moves it by three.
TEST(LocalTone, AreaContrastHardlyGlowsBesideAStrongEdge) {
    const ImageBuffer image = picture(600, 400, [](int x, int) { return x < 300 ? -4.5 : -0.5; });
    ColorEdit edit;
    edit.local.area = 1;
    edit.shoulder = false;
    const ImageBuffer out = applyColor(image, edit);
    for (int x = 4; x < 600; x += 8) {
        if (std::abs(x - 300) > 4) {
            EXPECT_NEAR(stopsAt(out, x, 200), stopsAt(image, x, 200), 0.35) << "at " << x;
        }
    }
}

// Why: on a photo of a street, a bright cloudy sky over darker houses was lifted into plain white.
// Input: a sky from a twentieth to a third of a stop under white, over a half two stops down, at full
// strength with the shoulder off, so that nothing else saves it. The truth: all of the sky stays under
// white and in its order, while the darker half is darkened.
TEST(LocalTone, AreaContrastKeepsABrightSkyUnderWhite) {
    const ImageBuffer image = picture(400, 600, [](int x, int y) { return y < 250 ? -0.05 - 0.3 * x / 400 : -2.5; });
    ColorEdit edit;
    edit.local.area = 1;
    edit.shoulder = false;
    const ImageBuffer out = applyColor(image, edit);
    double before = 0;
    for (int x = 4; x < 400; x += 12) {
        const double stops = stopsAt(out, x, 100);
        EXPECT_LT(stops, before) << "at " << x;
        before = stops;
    }
    EXPECT_LT(stopsAt(out, 200, 300), -2.5);
}

// Why: at -1 the sky beside a tall dark house got a dark smudge, and at 1 white signs on a road burnt out. Input: a sky
// half a stop under white beside a house, and a small light sign on a dark road, each at both ends. The truth: the
// sky darkens by under 0.35 stops, and the sign stays under white, still lighter than it was.
TEST(LocalTone, AreaContrastIsGentleNearWhite) {
    ColorEdit edit;
    edit.shoulder = false;
    edit.local.area = -1;
    const ImageBuffer house = picture(600, 400, [](int x, int) { return x < 300 ? -4.5 : -0.5; });
    const ImageBuffer evened = applyColor(house, edit);
    for (int x = 308; x < 600; x += 8) {
        EXPECT_GT(stopsAt(evened, x, 200), stopsAt(house, x, 200) - 0.35) << "at " << x;
    }
    edit.local.area = 1;
    const ImageBuffer road = picture(600, 400, [](int x, int y) { return std::abs(x - 300) < 30 && std::abs(y - 200) < 30 ? -0.7 : -3.5; });
    const double sign = stopsAt(applyColor(road, edit), 300, 200);
    EXPECT_GT(sign, stopsAt(road, 300, 200));
    EXPECT_LT(sign, -0.1);
}

// Why: a street under a bright sky is to be lightened, or its sky darkened, with the other nearly as it was, which one
// curve cannot do; and a street lifted evenly looked flat. Input: a dark half and a light one, each with fine
// texture, each slider at both ends. The truth: its own half moves its way by over half a stop (a light one has
// less room above it) and the other by under 0.4; the dark half's texture grows by a tenth to a half when lifted.
TEST(LocalTone, DarkAndLightAreasMoveTheirOwnAreas) {
    const ImageBuffer image = picture(600, 400, [](int x, int y) { return checker(x, y, x < 300 ? -5 : -0.8, 0.3); });
    const auto tone = [](const ImageBuffer& p, int cx) { return (stopsAt(p, cx, 200) + stopsAt(p, cx + 4, 200)) / 2; };
    for (const double amount : {-1.0, 1.0}) {
        ColorEdit dark;
        dark.local.darkAreas = amount;
        dark.shoulder = false;
        EXPECT_FALSE(dark.isIdentity());
        const ImageBuffer street = applyColor(image, dark);
        EXPECT_GT(amount * (tone(street, 100) - tone(image, 100)), 0.5) << amount;
        EXPECT_NEAR(tone(street, 500), tone(image, 500), 0.4) << amount;
        if (amount > 0) {
            EXPECT_GT(depthAround(street, 100, 200), 1.1 * depthAround(image, 100, 200));
            EXPECT_LT(depthAround(street, 100, 200), 1.5 * depthAround(image, 100, 200));
        }
        ColorEdit light;
        light.local.lightAreas = amount;
        light.shoulder = false;
        EXPECT_FALSE(light.isIdentity());
        const ImageBuffer sky = applyColor(image, light);
        EXPECT_GT(amount * (tone(sky, 500) - tone(image, 500)), amount < 0 ? 0.5 : 0.2) << amount;
        EXPECT_NEAR(tone(sky, 100), tone(image, 100), 0.4) << amount;
    }
}

// Why: Light areas crowds light tones under white, and the faint texture of snow went with it, to a third. Input: snow
// at level 220 of 255 with a texture of 6 levels, shaded from side to side by 20, with a dark post on it; Light areas at
// a half and at 1. The truth: the snow is lighter, its texture keeps at least 0.85 of its depth in levels as shown and
// gains none, nothing reaches white, and the post is not darkened.
TEST(LocalTone, LightAreasKeepTheTextureOfSnow) {
    const auto snow = [](int x, int y) {
        const double level = x >= 296 && x < 304 ? 60 : 210 + 20.0 * x / 600 + ((x / 4 + y / 4) % 2 ? 3 : -3);
        return std::log2(srgbDecode(level / 255));
    };
    const ImageBuffer image = picture(600, 400, snow);
    const auto level = [](const ImageBuffer& p, int x, int y) { return 255 * reinterpret_cast<const float*>(p.row(y))[x]; };
    // Down a column, so that the shading does not count.
    const auto depth = [&](const ImageBuffer& p, int x) { return std::abs(level(p, x, 202) - level(p, x, 206)); };
    for (const double amount : {0.5, 1.0}) {
        ColorEdit edit;
        edit.local.lightAreas = amount;
        edit.shoulder = false;
        const ImageBuffer out = applyColor(image, edit);
        for (const int x : {60, 200, 400, 540}) {
            EXPECT_GT(level(out, x, 202), level(image, x, 202) + 5) << amount << " at " << x;
            EXPECT_GT(depth(out, x), 0.85 * depth(image, x)) << amount << " at " << x;
            EXPECT_LT(depth(out, x), 1.05 * depth(image, x)) << amount << " at " << x;
            EXPECT_LT(std::max(level(out, x, 202), level(out, x, 206)), 254) << amount << " at " << x;
        }
        EXPECT_GT(level(out, 300, 200), level(image, 300, 200) - 0.5) << amount;
    }
}

// Why: with Light areas ending in the middle grays, the street under a darkened sky was not touched at all and looked cut
// out. Input: flat pictures from dark to light, Light areas at -1. The truth: each is darkened, and more the lighter
// its surroundings are as they are shown, on the scale the edit moves tones.
TEST(LocalTone, LightAreasFadeIntoTheDark) {
    ColorEdit edit;
    edit.local.lightAreas = -1;
    edit.shoulder = false;
    const auto place = [](double stops) { return std::log(std::exp2(stops) / (1 - std::exp2(stops))); };
    double before = 0;
    for (const double stops : {-4.5, -3.0, -2.0, -1.0, -0.3}) {
        const ImageBuffer out = applyColor(picture(200, 150, [stops](int, int) { return stops; }), edit);
        const double moved = place(stopsAt(out, 100, 75)) - place(stops);
        EXPECT_LT(moved, before - 0.05) << "at " << stops;
        before = moved;
    }
}

// Why: a first formula cut a street lamp against the sky to plain black, and night and snow must hold too. Input: a
// post with a ramp of 6 stops over a black, a middle and a white surround, every pair of ends of the two sliders;
// and corners of black and white. The truth: the ramp keeps its order and stays between black and white, which
// hold still.
TEST(LocalTone, DarkAndLightAreasKeepTonesInOrder) {
    for (const double around : {-9.0, -2.5, -0.02}) {
        const ImageBuffer image = picture(600, 400, [around](int x, int y) {
            if (y < 8 && x < 16) {
                return x < 8 ? -100.0 : 0.0;
            }
            return x >= 296 && x < 304 ? -6.2 + 6.0 * y / 400 : around;
        });
        for (const double dark : {-1.0, 0.0, 1.0}) {
            for (const double light : {-1.0, 0.0, 1.0}) {
                ColorEdit edit;
                edit.local.darkAreas = dark;
                edit.local.lightAreas = light;
                edit.shoulder = false;
                const ImageBuffer out = applyColor(image, edit);
                double before = -16;
                for (int y = 4; y < 400; y += 12) {
                    EXPECT_GT(stopsAt(out, 300, y), before) << around << " " << dark << " " << light << " at " << y;
                    before = stopsAt(out, 300, y);
                }
                EXPECT_LT(before, 0);
                EXPECT_LT(reinterpret_cast<const float*>(out.row(2))[2], 1e-4F);
                EXPECT_NEAR(reinterpret_cast<const float*>(out.row(2))[12], 1.0F, 1e-4F);
            }
        }
    }
}

// Why: an edge-keeping filter is used so that roofs do not glow against the sky. Input: an edge of four stops
// between flat sides, both brought closer at full strength. The truth: past the edge's own pixels a side is within
// 0.4 stops of what it is far away.
TEST(LocalTone, DarkAndLightAreasHardlyGlowBesideAStrongEdge) {
    const ImageBuffer image = picture(600, 400, [](int x, int) { return x < 300 ? -4.5 : -0.5; });
    ColorEdit edit;
    edit.local.darkAreas = 1;
    edit.local.lightAreas = -1;
    edit.shoulder = false;
    const ImageBuffer out = applyColor(image, edit);
    for (int x = 4; x < 600; x += 8) {
        if (std::abs(x - 300) > 4) {
            EXPECT_NEAR(stopsAt(out, x, 200), stopsAt(out, x < 300 ? 10 : 590, 200), 0.4) << "at " << x;
        }
    }
}
