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
    // -1 to 1: Area contrast, the difference of whole areas, a hill from the fog behind it, against
    // a much wider surrounding: raised at 1 by twice of it, taken away at -1. Texture stays.
    double area = 0;
    // -1 to 1: dark areas, and light ones, made darker below 0 and lighter above it, each as a whole, by how light a
    // pixel's surroundings are. Dark areas gain texture as they are lightened.
    double darkAreas = 0;
    double lightAreas = 0;

    bool movesAreas() const { return darkAreas != 0 || lightAreas != 0; }
    bool isIdentity() const { return clarity == 0 && local == 0 && area == 0 && !movesAreas(); }
    bool operator==(const LocalTone&) const = default;
};

// The base's settings, not shown, as found on photos in the prototype: the floor of the log
// domain about 6.6 stops below white, a radius of 1/40 of the long edge, edges kept from about
// 0.7 stops.
inline constexpr float kToneBaseFloor = 100;
inline constexpr double kToneBaseRadius = 1.0 / 40;
inline constexpr double kToneBaseEdgeStops = 0.7;
// What Area contrast compares the base with: the base again, over 1/6 of the long edge. Only
// what differs by more than about 2 stops counts as an edge, as areas of a photo are a stop or two
// apart; windows that fit worse than 0.3 stops hardly count, so that edges do not glow
// (adjust-colours.md has what was measured).
inline constexpr double kAreaRadius = 1.0 / 6;
inline constexpr double kAreaEdgeStops = 2;
inline constexpr double kAreaFitStops = 0.3;
// What Dark areas and Light areas take for a pixel's surroundings: wider than Clarity's base, and only what
// differs by more than about 2.5 stops counts as an edge; windows that fit badly hardly count, as
// for Area contrast (adjust-colours.md has what was measured).
inline constexpr double kSurroundRadius = 1.0 / 9;
inline constexpr double kSurroundEdgeStops = 2.5;
inline constexpr double kSurroundFitStops = 0.3;
// The base is computed on a grid of at most this long an edge, and read back between its places
// for the pixel's own luminance, so its edges stay where the picture has them.
inline constexpr int kToneBaseGrid = 1536;

// A map of a picture made on the grid by the guided filter and read for each pixel through its
// own luminance, so its edges stay where the picture has them: the base of tone, and the haze.
struct GuidedMap {
    int width = 0;   // the picture's, in pixels
    int height = 0;
    GuidedCoefficients coefficients;

    bool empty() const { return coefficients.a.values.empty(); }
    // At the centre of pixel (x, y), for the pixel's own luminance in the log domain.
    float at(int x, int y, float logLuminance) const;
    // The coefficients for every pixel of row y, read between the grid's rows once, so that a
    // pixel's value is a[x] * logLuminance + b[x].
    void row(int y, std::vector<float>& a, std::vector<float>& b) const;
};
using ToneBase = GuidedMap;

// A picture reduced to the grid: blocks averaged in linear light, and their luminance in the log
// domain, averaged too, which is what the maps are guided by.
struct PictureGrid {
    int width = 0;   // the picture's, in pixels
    int height = 0;
    FloatPlane logLuminance;
    FloatPlane red;
    FloatPlane green;
    FloatPlane blue;
};

// Reads a picture whose linear RGB and luminance row gives, one row at a time, into buffers of
// 3 * width and width floats. Rows are asked for from several threads at once.
PictureGrid pictureGrid(int width, int height, const std::function<void(int y, float* rgb, float* luminance)>& row);

// The base of the picture's tone.
ToneBase toneBaseOf(const PictureGrid& grid);
// Its wide surroundings, for Area contrast: read through the base, not the pixel, so that texture is
// in neither.
GuidedMap areaBaseOf(const PictureGrid& grid, const ToneBase& base);
// How light the surroundings of a pixel are, for Dark areas and Light areas, read through the pixel as the base is.
GuidedMap surroundBaseOf(const PictureGrid& grid);

// What a pixel takes from Local tone and Clarity. logLuminance is the pixel's luminance before the
// edit in the log domain, base the base there, area the wide one, surround the
// surroundings of Dark areas and Light areas, and norm the pixel's tone after white balance and exposure, as Tone reads it.
struct LocalToneGain {
    // The norm the zones are read by is the pixel's times this: the base's tone, to the power
    // local, so exposure and white balance count as they do for the pixel.
    double normScale = 1;
    // Multiplies the pixel's linear light: Clarity, Area contrast, Dark areas and Light areas.
    double contrast = 1;
};
LocalToneGain localToneGain(const LocalTone& tone, float logLuminance, float base, float area, float surround, double norm);

// The detail of a pixel in stops: its log against the base, as the domain is a stop wide by
// ln 2 / ln(1 + k) above the floor, with what is smaller than noise shrunk towards 0.
double clarityDetailStops(float logLuminance, float base);

}  // namespace iv
