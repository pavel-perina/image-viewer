#include "core/color/local_tone.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "core/color/oklab.h"
#include "core/model/bands.h"

namespace iv {

namespace {

// Clarity acts most at middle gray after exposure, less towards black and white.
constexpr double kClarityMiddleStops = -2.5;
constexpr double kClarityWidthStops = 2;
// Detail weaker than this, mostly noise and grain, is shrunk rather than raised.
constexpr double kClarityNoiseStops = 0.02;
// Clarity and Area contrast together never change a pixel by more than this.
constexpr double kClarityMostStops = 2;
// Area contrast at 1; below 0 it only takes away what there is, or areas would turn over.
constexpr double kAreaMost = 2;
// Areas lie further from middle gray than detail matters, skies above all, so its bell is wider.
constexpr double kAreaWidthStops = 3.5;
// A pixel this far over its area's tone still moves with the area, so that texture keeps its depth.
constexpr float kAreaTextureStops = 0.5F;

const double kStopsPerUnit = std::log1p(static_cast<double>(kToneBaseFloor)) / std::numbers::ln2;

double fromLogDomain(double value) { return std::expm1(value * kStopsPerUnit * std::numbers::ln2) / kToneBaseFloor; }

// A smooth function of one value, sampled evenly and read between the samples, held at the ends.
struct Sampled {
    float low = 0;
    float scale = 0;
    std::vector<float> values;

    Sampled(double from, double to, int count, const auto& f) : low(static_cast<float>(from)), scale(static_cast<float>((count - 1) / (to - from))) {
        values.resize(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            values[static_cast<std::size_t>(i)] = static_cast<float>(f(from + (to - from) * i / (count - 1)));
        }
    }
    float operator()(float x) const {
        const float position = std::clamp((x - low) * scale, 0.0F, static_cast<float>(values.size() - 1));
        const auto i = std::min(static_cast<std::size_t>(position), values.size() - 2);
        const float t = position - static_cast<float>(i);
        return values[i] + (values[i + 1] - values[i]) * t;
    }
};

// Log2 of the light of a value of the log domain, from black to 8 stops past white; black reads
// as a millionth of white.
const Sampled& stopsOfLogDomain() {
    static const Sampled table(0.0, 1 + 8 / kStopsPerUnit, 8193, [](double v) { return std::log2(std::max(fromLogDomain(v), 1e-6)); });
    return table;
}

// A bell over the tones in stops below white, about the middle of Clarity.
Sampled bell(double width) {
    return {-20.0, 10.0, 1201, [width](double stops) {
        const double d = stops - kClarityMiddleStops;
        return std::exp(-d * d / (2 * width * width));
    }};
}

// How much Clarity and Area contrast act at a tone.
const Sampled& clarityWeight() {
    static const Sampled table = bell(kClarityWidthStops);
    return table;
}
const Sampled& areaWeight() {
    static const Sampled table = bell(kAreaWidthStops);
    return table;
}

// Dark areas acts fully in black surroundings and ends where they are this light, as shown; Light areas begins at
// the other and acts fully in white ones, so the two overlap in dark grays and nothing shows where one ends.
constexpr double kDarkAreasEnd = 0.56;
constexpr double kLightAreasStart = 0.15;
// How far they go at 1, as powers of e: 4.3 and 2.5 stops.
constexpr double kDarkAreasMost = 3.0;
constexpr double kLightAreasMost = 1.7;
// How much of a pixel's distance from its surroundings Dark areas adds as it lightens: an area lifted evenly keeps
// its texture in stops, but looks flat.
constexpr double kDarkAreasTexture = 0.65;
// Light areas gives texture back what the bend towards white takes, at most this many times, and to small distances
// from the surroundings only: past this one, on the scale of ln(tone / (1 - tone)), it fades, so edges stay as they are.
constexpr double kLightAreasTextureMost = 3.0;
constexpr double kLightAreasTextureReach = 1.0;

// The gain that is left of an exposure for a linear tone. In dark tones it is all of it, and it bends towards white,
// which is not reached, as it is ln(tone / (1 - tone)) that moves: black and white hold still and tones keep their
// order.
double bentGain(double exposure, double tone) {
    return tone >= 1 ? 1 : exposure / (1 + std::max(tone, 0.0) * (exposure - 1));
}

// The gain of a tone that Dark areas and Light areas move by its surroundings, both linear.
double areasGain(const LocalTone& edit, double tone, double surroundings) {
    const double around = srgbEncode(std::clamp(surroundings, 0.0, 1.0));
    const double dark = edit.darkAreas * std::max(0.0, 1 - around / kDarkAreasEnd);
    const double light = edit.lightAreas * std::max(0.0, (around - kLightAreasStart) / (1 - kLightAreasStart));
    double move = kDarkAreasMost * dark + kLightAreasMost * light;
    if (dark > 0 || light > 0) {
        const auto place = [](double linear) {
            const double y = std::clamp(linear, 1e-5, 1 - 1e-5);
            return std::log(y / (1 - y));
        };
        const double distance = place(tone) - place(surroundings);
        if (dark > 0)
            move += kDarkAreasTexture * dark * distance;
        if (light > 0) {
            // How deep a small step on that scale is as shown: the slope of the scale times about that of sRGB.
            const auto depth = [](double y) { return std::pow(y, 5.0 / 12.0) * (1 - y); };
            const double before = std::clamp(surroundings, 1e-5, 1 - 1e-5);
            const double after = before * bentGain(std::exp(kLightAreasMost * light), before);
            const double lost = std::clamp(depth(before) / depth(after), 1.0, kLightAreasTextureMost);
            const double far = distance / kLightAreasTextureReach;
            move += (lost - 1) * distance / (1 + far * far);
        }
    }
    return bentGain(std::exp(move), tone);
}

}  // namespace

void GuidedMap::row(int y, std::vector<float>& a, std::vector<float>& b) const {
    const FloatPlane& ca = coefficients.a;
    const FloatPlane& cb = coefficients.b;
    const int gw = ca.width;
    const int gh = ca.height;
    a.resize(static_cast<std::size_t>(width));
    b.resize(static_cast<std::size_t>(width));
    const double fy = std::clamp((y + 0.5) * gh / height - 0.5, 0.0, static_cast<double>(gh - 1));
    const int y0 = std::min(static_cast<int>(fy), std::max(gh - 2, 0));
    const int y1 = std::min(y0 + 1, gh - 1);
    const auto ty = static_cast<float>(fy - y0);
    // The grid's row here, then along it for each pixel.
    thread_local std::vector<float> rowA;
    thread_local std::vector<float> rowB;
    rowA.resize(static_cast<std::size_t>(gw));
    rowB.resize(static_cast<std::size_t>(gw));
    for (int gx = 0; gx < gw; ++gx) {
        rowA[static_cast<std::size_t>(gx)] = ca.at(gx, y0) + (ca.at(gx, y1) - ca.at(gx, y0)) * ty;
        rowB[static_cast<std::size_t>(gx)] = cb.at(gx, y0) + (cb.at(gx, y1) - cb.at(gx, y0)) * ty;
    }
    const double scale = static_cast<double>(gw) / width;
    for (int x = 0; x < width; ++x) {
        const double fx = std::clamp((x + 0.5) * scale - 0.5, 0.0, static_cast<double>(gw - 1));
        const int x0 = std::min(static_cast<int>(fx), std::max(gw - 2, 0));
        const int x1 = std::min(x0 + 1, gw - 1);
        const auto tx = static_cast<float>(fx - x0);
        a[static_cast<std::size_t>(x)] = rowA[static_cast<std::size_t>(x0)] + (rowA[static_cast<std::size_t>(x1)] - rowA[static_cast<std::size_t>(x0)]) * tx;
        b[static_cast<std::size_t>(x)] = rowB[static_cast<std::size_t>(x0)] + (rowB[static_cast<std::size_t>(x1)] - rowB[static_cast<std::size_t>(x0)]) * tx;
    }
}

float GuidedMap::at(int x, int y, float logLuminance) const {
    const double sx = static_cast<double>(coefficients.a.width) / width;
    const double sy = static_cast<double>(coefficients.a.height) / height;
    return guidedBase(coefficients, (x + 0.5) * sx, (y + 0.5) * sy, logLuminance);
}

PictureGrid pictureGrid(int width, int height, const std::function<void(int y, float* rgb, float* luminance)>& row) {
    PictureGrid grid;
    grid.width = width;
    grid.height = height;
    if (width <= 0 || height <= 0) {
        return grid;
    }
    const int step = std::max(1, (std::max(width, height) + kToneBaseGrid - 1) / kToneBaseGrid);
    const int gw = (width + step - 1) / step;
    const int gh = (height + step - 1) / step;
    grid.logLuminance = FloatPlane(gw, gh);
    grid.red = FloatPlane(gw, gh);
    grid.green = FloatPlane(gw, gh);
    grid.blue = FloatPlane(gw, gh);
    // A band of the grid's rows to a thread, each reading the picture's rows it covers.
    inBands(gh, width * step, [&](int first, int end) {
        std::vector<float> rgb(static_cast<std::size_t>(width) * 3);
        std::vector<float> luminance(static_cast<std::size_t>(width));
        std::vector<float> sums(static_cast<std::size_t>(gw) * 4);
        for (int gy = first; gy < end; ++gy) {
            std::ranges::fill(sums, 0.0F);
            const int top = gy * step;
            const int bottom = std::min(height, top + step);
            for (int y = top; y < bottom; ++y) {
                row(y, rgb.data(), luminance.data());
                for (int x = 0; x < width; ++x) {
                    float* sum = &sums[static_cast<std::size_t>(x / step) * 4];
                    const float* p = &rgb[static_cast<std::size_t>(x) * 3];
                    sum[0] += logDomain(luminance[static_cast<std::size_t>(x)], kToneBaseFloor);
                    sum[1] += p[0];
                    sum[2] += p[1];
                    sum[3] += p[2];
                }
            }
            for (int gx = 0; gx < gw; ++gx) {
                const auto count = static_cast<float>((std::min(width, (gx + 1) * step) - gx * step) * (bottom - top));
                const float* sum = &sums[static_cast<std::size_t>(gx) * 4];
                grid.logLuminance.at(gx, gy) = sum[0] / count;
                grid.red.at(gx, gy) = sum[1] / count;
                grid.green.at(gx, gy) = sum[2] / count;
                grid.blue.at(gx, gy) = sum[3] / count;
            }
        }
    });
    return grid;
}

ToneBase toneBaseOf(const PictureGrid& grid) {
    ToneBase base;
    base.width = grid.width;
    base.height = grid.height;
    const FloatPlane& plane = grid.logLuminance;
    if (plane.values.empty()) {
        return base;
    }
    const int radius = std::max(1, static_cast<int>(std::lround(std::max(plane.width, plane.height) * kToneBaseRadius)));
    const double edge = kToneBaseEdgeStops / kStopsPerUnit;
    base.coefficients = guidedCoefficients(plane, plane, radius, static_cast<float>(edge * edge));
    return base;
}

GuidedMap areaBaseOf(const PictureGrid& grid, const ToneBase& base) {
    GuidedMap area;
    area.width = grid.width;
    area.height = grid.height;
    FloatPlane plane = grid.logLuminance;
    if (plane.values.empty()) {
        return area;
    }
    for (std::size_t i = 0; i < plane.values.size(); ++i) {
        plane.values[i] = base.coefficients.a.values[i] * plane.values[i] + base.coefficients.b.values[i];
    }
    const int radius = std::max(1, static_cast<int>(std::lround(std::max(plane.width, plane.height) * kAreaRadius)));
    const double edge = kAreaEdgeStops / kStopsPerUnit;
    const double fit = kAreaFitStops / kStopsPerUnit;
    area.coefficients = fittedCoefficients(plane, radius, static_cast<float>(edge * edge), static_cast<float>(fit * fit));
    return area;
}

GuidedMap surroundBaseOf(const PictureGrid& grid) {
    GuidedMap surround;
    surround.width = grid.width;
    surround.height = grid.height;
    const FloatPlane& plane = grid.logLuminance;
    if (plane.values.empty()) {
        return surround;
    }
    const int radius = std::max(1, static_cast<int>(std::lround(std::max(plane.width, plane.height) * kSurroundRadius)));
    const double edge = kSurroundEdgeStops / kStopsPerUnit;
    const double fit = kSurroundFitStops / kStopsPerUnit;
    surround.coefficients = fittedCoefficients(plane, radius, static_cast<float>(edge * edge), static_cast<float>(fit * fit));
    return surround;
}

double clarityDetailStops(float logLuminance, float base) {
    const double detail = (logLuminance - base) * kStopsPerUnit;
    return detail * detail * detail / (detail * detail + kClarityNoiseStops * kClarityNoiseStops);
}

LocalToneGain localToneGain(const LocalTone& tone, float logLuminance, float base, float area, float surround, double norm) {
    const Sampled& stops = stopsOfLogDomain();
    // Stops from the pixel to the base; through the same table both ways, so a pixel that is its
    // own base gets exactly 0.
    const float ratio = stops(base) - stops(logLuminance);
    LocalToneGain gain;
    if (tone.local != 0) {
        gain.normScale = std::exp2(static_cast<float>(tone.local) * ratio);
    }
    if (tone.clarity != 0 || tone.area != 0) {
        const float baseStops = std::log2(std::max(static_cast<float>(norm), 1e-9F)) + ratio;
        double change = 0;
        if (tone.clarity != 0) {
            change += tone.clarity * clarityWeight()(baseStops) * clarityDetailStops(logLuminance, base);
        }
        if (tone.area != 0) {
            const double areas = (tone.area > 0 ? kAreaMost : 1) * tone.area * areaWeight()(baseStops) * (base - area) * kStopsPerUnit;
            // Bent towards white by the tone of the area: a bright sky over darker houses would otherwise be lifted
            // into it, clouds and all.
            const double areaTone = std::exp2(std::max(baseStops, baseStops - ratio - kAreaTextureStops));
            change += std::log2(bentGain(std::exp2(std::clamp(areas, -kClarityMostStops, kClarityMostStops)), areaTone));
        }
        gain.contrast = std::exp2(static_cast<float>(std::clamp(change, -kClarityMostStops, kClarityMostStops)));
    }
    if (tone.movesAreas()) {
        gain.contrast *= areasGain(tone, norm, norm * std::exp2(stops(surround) - stops(logLuminance)));
    }
    return gain;
}

}  // namespace iv
