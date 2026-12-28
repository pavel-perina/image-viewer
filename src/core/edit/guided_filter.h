#pragma once

#include <cstddef>
#include <vector>

namespace iv {

// A plane of floats, row by row, for filters that look at neighbours.
struct FloatPlane {
    int width = 0;
    int height = 0;
    std::vector<float> values;

    FloatPlane() = default;
    FloatPlane(int w, int h, float fill = 0) : width(w), height(h), values(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), fill) {}
    float& at(int x, int y) { return values[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    float at(int x, int y) const { return values[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
};

// Light as the filters below see it: a logarithm with a floor, ln(1 + k I) / ln(1 + k), which
// is 0 at black and 1 at white, a stop wide by ln 2 / ln(1 + k) above about 1/k of white, and
// straight below it, so the noise of deep shadows is not stretched as a plain logarithm would.
// Past white it goes on rising. Negative light counts as black.
float logDomain(float linear, float k);

// The mean over a square window of half-width radius, by running sums, so the cost does not
// grow with the radius. At the edges the window keeps to the plane and averages what it covers.
FloatPlane boxMean(const FloatPlane& plane, int radius);

// The guided filter of He, Sun and Tang (2010), as coefficients rather than a result: at each
// place, the filtered input is a * guide + b. Kept that way, the coefficients can be computed on
// a reduced plane and read back between its places for the guide at full size, as the Fast
// Guided Filter (He and Sun, 2015) does, and edges stay where the full-size guide has them.
// Eps is in the guide's units squared: differences well above its root are kept as edges,
// those well below are smoothed away.
struct GuidedCoefficients {
    FloatPlane a;
    FloatPlane b;
};
GuidedCoefficients guidedCoefficients(const FloatPlane& guide, const FloatPlane& input, int radius, float eps);

// The same of a plane guided by itself, with each window's line counting by how well it fits: by
// 1 / (its mean square error + fit) squared, fit in the plane's units squared. A plain mean lets the
// windows across a strong edge, whose line fits neither side, pull on the flat sides of it, which
// glow; here they hardly count beside windows that lie on one side.
GuidedCoefficients fittedCoefficients(const FloatPlane& plane, int radius, float eps, float fit);

// The filtered value at a place given in the coefficients' own pixels, their centres at half
// pixels, for the guide's value there: a and b are read bilinearly, the edge ones held beyond.
float guidedBase(const GuidedCoefficients& coefficients, double x, double y, float guide);

}  // namespace iv
