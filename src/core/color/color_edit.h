#pragma once

#include <array>
#include <memory>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>

#include "core/color/color.h"
#include "core/model/image_buffer.h"
#include "core/model/image_source.h"
#include "core/color/white_balance.h"

namespace iv {

// A curve from 0 to 1 onto 0 to 1 and beyond, as evenly spaced samples joined by straight lines.
// No samples is the identity, so an untouched curve costs nothing and changes nothing.
struct Curve {
    std::vector<float> samples;

    bool isIdentity() const { return samples.empty(); }
    // Inputs outside 0 to 1 take the end values.
    float operator()(float x) const;
    bool operator==(const Curve&) const = default;
};

// Levels: black and white points from 0 to 1 of the range, and a gamma for the midtones, above 1
// lightening them, then the output range they map to, so a raised output black turns black gray.
// The identity gives an empty curve.
Curve levelsCurve(double black, double white, double gamma, double outBlack = 0, double outWhite = 1);

// For Oklab lightness: a gamma for the midtones as in levels, contrast scaling the distance from
// the middle of the scale, and brightness added to every value, so it moves blacks and highlights
// alike. The identity gives an empty curve.
Curve lightnessCurve(double brightness, double contrast, double gamma);

// Tone set in stops, as photo editors set it: gains for zones of a pixel's tone, measured in
// stops below white in linear light (middle gray, 18 %, is about -2.5), then the contrast and
// the ends of the range. All of it makes one curve, applied right after white balance and
// exposure, before anything is clipped, by scaling R, G and B of a pixel together, so tones
// change and the ratio of the channels does not.
struct ToneZones {
    double highlights = 0;  // stops, for the tones about -1 EV
    double midtones = 0;    // stops, about middle gray
    double shadows = 0;     // stops, below about -4.5 EV
    double whites = 0;      // stops, at white and above
    // -1 to 1: negative sets the black point into the picture, up to 2 % of white, so the
    // darkest tones become black; positive lifts them along a toe that keeps black at black.
    double blacks = 0;
    // -1 to 1: an S-curve about middle gray, from -10 EV to white, that keeps both ends; its
    // slope at middle gray is 2 to this power.
    double contrast = 0;

    bool isIdentity() const { return highlights == 0 && midtones == 0 && shadows == 0 && whites == 0 && blacks == 0 && contrast == 0; }
    bool operator==(const ToneZones&) const = default;
};

// The zones and whites reach this many stops either way.
inline constexpr double kMaxZoneStops = 2;

// What a pixel's tone is read from. Luminance treats a saturated blue as dark, as its light is,
// so lifting the shadows pushes it out of range; the brightest channel treats it by how far it
// is from white, so a curve that stays under white never pushes any channel past it. Grays are
// the same either way. Which reads better is still to be settled on photos.
enum class ToneNorm { Luminance, BrightestChannel };

// The curve ToneZones make, as gains on linear light by the log2 of a pixel's norm, evenly
// from kToneLowStops to kToneHighStops; beyond either end the gain of that end applies, so
// black stays black and float values beyond the top keep their order. Empty for the identity.
inline constexpr double kToneLowStops = -16;
inline constexpr double kToneHighStops = 8;
struct ToneGains {
    std::vector<float> gains;

    bool isIdentity() const { return gains.empty(); }
    // The gain for a norm in linear light; 0 and below take the lowest.
    float operator()(double norm) const;
};
ToneGains toneGains(const ToneZones& zones, int samples = 16385);

// A 3D lookup table from RGB as stored to RGB, of any size, with red changing fastest, as .cube
// files hold it. Points between those of the grid are mixed from the four corners of the
// tetrahedron around them, which keeps grays on the gray diagonal gray.
struct ColorCube {
    int size = 0;
    std::array<float, 3> domainMin{0, 0, 0};
    std::array<float, 3> domainMax{1, 1, 1};
    std::vector<float> rgb;  // size^3 entries of R, G, B

    std::array<float, 3> operator()(float r, float g, float b) const;
    bool operator==(const ColorCube&) const = default;
};

// One that changes nothing, for tests and as a start.
ColorCube identityCube(int size);

// A .cube file: TITLE, DOMAIN_MIN, DOMAIN_MAX, and LUT_3D_SIZE or LUT_1D_SIZE. A 1D table, a curve
// per channel, is turned into a 3D one of 33 points, so there is one kind to apply.
Result<ColorCube> parseCube(std::string_view text);

// Colour and tone changes of a picture, as one edit. The stages run in a fixed order, each off
// unless set: white balance and exposure, one matrix on linear light of the picture's own RGB,
// then tone in stops on the same linear light; a curve on the samples as
// stored, the same for R, G and B; then in Oklab, a curve on lightness and a gain on chroma;
// then a cube on the result as stored. The Oklab stages work on planes of a band of rows at a
// time, which is where changes that look at neighbouring pixels, such as local contrast, are
// meant to go.
// Gray pictures take exposure, tone and the curves only: white balance, chroma and the cube would
// make colour out of them.
// The most chroma an sRGB colour has at an Oklab lightness and hue (radians); 0 at black and
// white. Found by halving, in the same steps as the shader.
double maxChroma(double lightness, double hue);
// How much of skin a colour is, from 0 to 1, by its Oklab chroma and hue (degrees) alone, as
// skin of every complexion shares a narrow band of hue at low chroma and differs in lightness.
double skinWeight(double chroma, double hueDegrees);
// The chroma vibrance gives a colour. Raising, a colour gains in proportion to its room below
// maxChroma, so dull colours gain most and the most saturated none, and none is pushed out;
// lowering, the strong lose most and the dull little. Order is kept either way.
double vibrantChroma(double lightness, double chroma, double hue, double vibrance, bool protectSkin);

// Exposure reaches this many stops either way.
inline constexpr double kMaxExposure = 5;

struct ColorEdit {
    WhiteBalance whiteBalance;
    // In stops: linear light times 2 to this power, so +1 is twice the light and black stays
    // black. Part of the white balance stage, as it is a gain in linear light too.
    double exposure = 0;
    ToneZones zones;
    ToneNorm toneNorm = ToneNorm::BrightestChannel;
    // The picture's RGB to XYZ, which white balance works in: from its profile, else sRGB. A
    // value, not a reference to the picture, so the edit can be repeated on another.
    Matrix3 workingSpace = rgbToXyz(kSrgbPrimaries);
    Curve tone;
    Curve lightness;
    double chroma = 1;
    // From -1 to 1: chroma raised, or lowered, by how much room a colour has below the most an
    // sRGB colour has at its lightness and hue, after the chroma gain. See vibrantChroma.
    double vibrance = 0;
    // Vibrance acts at a third on skin's hues and chromas, whatever the lightness.
    bool protectSkin = true;
    // Colours the Oklab stages take beyond the range of an integer format lose chroma at the same
    // lightness and hue until they fit, rather than being clipped channel by channel, which turns
    // their hue and flattens them. Floats keep what lies beyond the range either way.
    bool gamutMap = true;
    std::shared_ptr<const ColorCube> cube;
    // How much of the cube: its result mixed with the colour it was given, from 0 to 1, in the
    // samples as stored, as other programs tone down a look. Looks are often made strong.
    double cubeStrength = 1;

    // The cube, unless there is none or none of it is taken.
    const ColorCube* usedCube() const { return cubeStrength > 0 ? cube.get() : nullptr; }
    bool isIdentity() const { return whiteBalance.isIdentity() && exposure == 0 && zones.isIdentity() && tone.isIdentity() && lightness.isIdentity() && chroma == 1 && vibrance == 0 && !usedCube(); }
    bool usesOklab() const { return !lightness.isIdentity() || chroma != 1 || vibrance != 0; }
    bool operator==(const ColorEdit& other) const;
};

// The first stage, white balance and exposure, as one matrix on linear RGB of the working space,
// or none when it changes nothing. A gray picture takes the exposure alone.
std::optional<Matrix3> linearStage(const ColorEdit& edit, bool gray);

// The picture with the edit applied, in the same format, with alpha as it was. Colours that leave the range of an
// integer format are fitted as gamutMap says, then clipped in linear light. A stop request gives up between rows and returns an empty buffer.
ImageBuffer applyColor(const ImageBuffer& source, const ColorEdit& edit, const std::stop_token& stop = {});

}  // namespace iv
