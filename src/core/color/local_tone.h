#pragma once

#include <functional>
#include <vector>

#include "core/edit/guided_filter.h"

namespace iv {

// Clarity and Local tone (adjust-colours.md), the two parts of Adjust that read a pixel's
// surroundings. Both read one smooth base of the picture's tone, an edge-keeping guided filter of
// its luminance in a log domain: Clarity raises or lowers the detail, the pixel against the base,
// and Local tone reads the zones of Tone by the base rather than the pixel, so a shadow is lifted
// as a whole and keeps its texture.
struct LocalTone {
    // -1 to 1: the detail's contrast times 2 to this power at middle tones, less towards the ends.
    double clarity = 0;
    // 0 to 1: how much of a pixel's tone the zones and Contrast read from the base; 0 is the
    // global curve, the same for every pixel of a tone.
    double local = 0;

    bool isIdentity() const { return clarity == 0 && local == 0; }
    bool operator==(const LocalTone&) const = default;
};

// The base's settings, not shown, as found on photos in the prototype: the floor of the log
// domain about 6.6 stops below white, a radius of 1/40 of the long edge, edges kept from about
// 0.7 stops.
inline constexpr float kToneBaseFloor = 100;
inline constexpr double kToneBaseRadius = 1.0 / 40;
inline constexpr double kToneBaseEdgeStops = 0.7;
// The base is computed on a grid of at most this long an edge, and read back between its places
// for the pixel's own luminance, so its edges stay where the picture has them.
inline constexpr int kToneBaseGrid = 1536;

// The base of one picture, as the guided filter's coefficients on the grid.
struct ToneBase {
    int width = 0;   // the picture's, in pixels
    int height = 0;
    GuidedCoefficients coefficients;

    bool empty() const { return coefficients.a.values.empty(); }
    // In the log domain, at the centre of pixel (x, y), for the pixel's own luminance there, given
    // in the log domain too.
    float at(int x, int y, float logLuminance) const;
    // The coefficients for every pixel of row y, read between the grid's rows once, so that a
    // pixel's base is a[x] * logLuminance + b[x].
    void row(int y, std::vector<float>& a, std::vector<float>& b) const;
};

// The base of a picture whose luminance in linear light row gives, one row at a time, into a
// buffer of width floats. The grid averages blocks of the log domain. Rows are asked for from
// several threads at once.
ToneBase toneBaseOf(int width, int height, const std::function<void(int y, float* luminance)>& row);

// What a pixel takes from Local tone and Clarity. logLuminance is the pixel's luminance before the
// edit in the log domain, base the base there, and norm the pixel's tone after white balance and
// exposure, as Tone reads it.
struct LocalToneGain {
    // The norm the zones are read by is the pixel's times this: the base's tone, to the power
    // local, so exposure and white balance count as they do for the pixel.
    double normScale = 1;
    // Multiplies the pixel's linear light.
    double clarity = 1;
};
LocalToneGain localToneGain(const LocalTone& tone, float logLuminance, float base, double norm);

// The detail of a pixel in stops: its log against the base, as the domain is a stop wide by
// ln 2 / ln(1 + k) above the floor, with what is smaller than noise shrunk towards 0.
double clarityDetailStops(float logLuminance, float base);

}  // namespace iv
