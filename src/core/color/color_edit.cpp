#include "core/color/color_edit.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <numbers>
#include <cstdint>
#include <string>

#include "core/model/bands.h"
#include "core/color/haze.h"
#include "core/color/oklab.h"
#include "core/color/shoulder.h"

namespace iv {

namespace {

// Rows handled together, so the Oklab planes of a band stay small and in cache.
constexpr int kRowsPerChunk = 16;
// Enough points that joining them by straight lines stays within a 16-bit step of the curve.
constexpr int kCurveSamples = 16385;
constexpr int kLargestCube = 129;
constexpr int kLargest1d = 65536;
constexpr int kCubeFrom1d = 33;

bool isGray(PixelFormat format) {
    return format == PixelFormat::Gray8 || format == PixelFormat::Gray16 || format == PixelFormat::Gray32F;
}

int channelsOf(PixelFormat format) { return isGray(format) ? 1 : 3; }

// Samples as stored, from 0 to 1 for integers, as R, G, B or one gray value per pixel.
void readRow(const ImageBuffer& image, int y, float* out) {
    const int width = image.width();
    const std::byte* row = image.row(y);
    switch (image.format()) {
    case PixelFormat::Bgrx8: {
        const auto* p = reinterpret_cast<const std::uint8_t*>(row);
        for (int x = 0; x < width; ++x, p += 4, out += 3) {
            out[0] = p[2] / 255.0F;
            out[1] = p[1] / 255.0F;
            out[2] = p[0] / 255.0F;
        }
        break;
    }
    case PixelFormat::Gray8: {
        const auto* p = reinterpret_cast<const std::uint8_t*>(row);
        for (int x = 0; x < width; ++x) {
            out[x] = p[x] / 255.0F;
        }
        break;
    }
    case PixelFormat::Rgba16: {
        const auto* p = reinterpret_cast<const std::uint16_t*>(row);
        for (int x = 0; x < width; ++x, p += 4, out += 3) {
            out[0] = p[0] / 65535.0F;
            out[1] = p[1] / 65535.0F;
            out[2] = p[2] / 65535.0F;
        }
        break;
    }
    case PixelFormat::Gray16: {
        const auto* p = reinterpret_cast<const std::uint16_t*>(row);
        for (int x = 0; x < width; ++x) {
            out[x] = p[x] / 65535.0F;
        }
        break;
    }
    case PixelFormat::Rgba32F: {
        const auto* p = reinterpret_cast<const float*>(row);
        for (int x = 0; x < width; ++x, p += 4, out += 3) {
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
        }
        break;
    }
    case PixelFormat::Gray32F:
        std::copy_n(reinterpret_cast<const float*>(row), width, out);
        break;
    }
}

template <typename Sample>
Sample toInteger(float value) {
    constexpr float kMax = std::numeric_limits<Sample>::max();
    return static_cast<Sample>(std::clamp(value, 0.0F, 1.0F) * kMax + 0.5F);
}

// The other way, keeping the unused or alpha channel of the source.
void writeRow(const ImageBuffer& source, const ImageBuffer& target, int y, const float* in) {
    const int width = source.width();
    switch (source.format()) {
    case PixelFormat::Bgrx8: {
        const auto* from = reinterpret_cast<const std::uint8_t*>(source.row(y));
        auto* p = reinterpret_cast<std::uint8_t*>(target.row(y));
        for (int x = 0; x < width; ++x, p += 4, from += 4, in += 3) {
            p[2] = toInteger<std::uint8_t>(in[0]);
            p[1] = toInteger<std::uint8_t>(in[1]);
            p[0] = toInteger<std::uint8_t>(in[2]);
            p[3] = from[3];
        }
        break;
    }
    case PixelFormat::Gray8: {
        auto* p = reinterpret_cast<std::uint8_t*>(target.row(y));
        for (int x = 0; x < width; ++x) {
            p[x] = toInteger<std::uint8_t>(in[x]);
        }
        break;
    }
    case PixelFormat::Rgba16: {
        const auto* from = reinterpret_cast<const std::uint16_t*>(source.row(y));
        auto* p = reinterpret_cast<std::uint16_t*>(target.row(y));
        for (int x = 0; x < width; ++x, p += 4, from += 4, in += 3) {
            p[0] = toInteger<std::uint16_t>(in[0]);
            p[1] = toInteger<std::uint16_t>(in[1]);
            p[2] = toInteger<std::uint16_t>(in[2]);
            p[3] = from[3];
        }
        break;
    }
    case PixelFormat::Gray16: {
        auto* p = reinterpret_cast<std::uint16_t*>(target.row(y));
        for (int x = 0; x < width; ++x) {
            p[x] = toInteger<std::uint16_t>(in[x]);
        }
        break;
    }
    case PixelFormat::Rgba32F: {
        const auto* from = reinterpret_cast<const float*>(source.row(y));
        auto* p = reinterpret_cast<float*>(target.row(y));
        for (int x = 0; x < width; ++x, p += 4, from += 4, in += 3) {
            p[0] = in[0];
            p[1] = in[1];
            p[2] = in[2];
            p[3] = from[3];
        }
        break;
    }
    case PixelFormat::Gray32F:
        std::copy_n(in, width, reinterpret_cast<float*>(target.row(y)));
        break;
    }
}

// Lightness, green to red and blue to yellow of a chunk of rows, one plane each.
struct OklabPlanes {
    std::vector<float> L;
    std::vector<float> a;
    std::vector<float> b;
};

// The stages that look at one pixel at a time. Ones that look at neighbours would run here too,
// on planes of a chunk with rows of margin around it.
void applyOklabStages(OklabPlanes& planes, const ColorEdit& edit) {
    if (!edit.lightness.isIdentity()) {
        for (float& L : planes.L) {
            L = edit.lightness(L);
        }
    }
    if (edit.chroma != 1) {
        const auto gain = static_cast<float>(edit.chroma);
        for (float& a : planes.a) {
            a *= gain;
        }
        for (float& b : planes.b) {
            b *= gain;
        }
    }
    if (edit.vibrance != 0) {
        for (std::size_t i = 0; i < planes.L.size(); ++i) {
            const double chroma = std::hypot(planes.a[i], planes.b[i]);
            if (chroma < 1e-7) {
                continue;
            }
            const double hue = std::atan2(planes.b[i], planes.a[i]);
            const auto scale = static_cast<float>(vibrantChroma(planes.L[i], chroma, hue, edit.vibrance, edit.protectSkin) / chroma);
            planes.a[i] *= scale;
            planes.b[i] *= scale;
        }
    }
}

bool inGamut(const LinearRgb& c) {
    constexpr double kSlack = 1e-6;
    return c.r >= -kSlack && c.g >= -kSlack && c.b >= -kSlack && c.r <= 1 + kSlack && c.g <= 1 + kSlack &&
           c.b <= 1 + kSlack;
}

// The colour at the same hue with lightness clamped and as much of its chroma as fits, found by
// halving the steps; the shader takes the same steps.
constexpr int kGamutSteps = 12;
// Above the most chroma of any sRGB colour, blue's 0.31, as where halving for it starts.
constexpr double kMostChroma = 0.4;
// Skin of every complexion: a hue band in Oklab around 50 degrees, from measured skin (see
// adjust-colours.md), full at the centre and none 30 degrees away; at chromas up to 0.12, none from
// 0.2, so a saturated orange is not taken for skin. Vibrance acts there at a third.
constexpr double kSkinHue = 50;
constexpr double kSkinHalfWidth = 30;
constexpr double kSkinChroma = 0.12;
constexpr double kSkinMostChroma = 0.2;
constexpr double kSkinShare = 1.0 / 3;

LinearRgb intoGamut(Oklab lab) {
    lab.L = std::clamp(lab.L, 0.0, 1.0);
    LinearRgb rgb = oklabToLinear(lab);
    if (inGamut(rgb)) {
        return rgb;
    }
    double low = 0;
    double high = 1;
    for (int i = 0; i < kGamutSteps; ++i) {
        const double middle = (low + high) / 2;
        (inGamut(oklabToLinear({lab.L, lab.a * middle, lab.b * middle})) ? low : high) = middle;
    }
    return oklabToLinear({lab.L, lab.a * low, lab.b * low});
}

// Through Oklab and back, in samples as stored. Integer formats are clipped to their range in
// linear light; floats keep what lies beyond it.
void throughOklab(std::vector<float>& samples, int channels, bool clip, OklabPlanes& planes, const ColorEdit& edit) {
    const std::size_t pixels = samples.size() / static_cast<std::size_t>(channels);
    planes.L.resize(pixels);
    planes.a.assign(pixels, 0);
    planes.b.assign(pixels, 0);
    for (std::size_t i = 0; i < pixels; ++i) {
        if (channels == 1) {
            planes.L[i] = static_cast<float>(std::cbrt(srgbDecode(samples[i])));
        } else {
            const float* p = &samples[i * 3];
            const Oklab lab = linearToOklab(srgbDecode(p[0]), srgbDecode(p[1]), srgbDecode(p[2]));
            planes.L[i] = static_cast<float>(lab.L);
            planes.a[i] = static_cast<float>(lab.a);
            planes.b[i] = static_cast<float>(lab.b);
        }
    }
    applyOklabStages(planes, edit);
    const auto encode = [clip](double linear) {
        return static_cast<float>(srgbEncode(clip ? std::clamp(linear, 0.0, 1.0) : linear));
    };
    for (std::size_t i = 0; i < pixels; ++i) {
        if (channels == 1) {
            const double L = planes.L[i];
            samples[i] = encode(L * L * L);
        } else {
            const Oklab lab{planes.L[i], planes.a[i], planes.b[i]};
            const LinearRgb rgb = clip ? intoGamut(lab) : oklabToLinear(lab);
            float* p = &samples[i * 3];
            p[0] = encode(rgb.r);
            p[1] = encode(rgb.g);
            p[2] = encode(rgb.b);
        }
    }
}

// The parts of the edit that read a pixel's surroundings, for the rows of a chunk: the base, and
// Tone split in two, the zones and Contrast read by the base's tone, then the black point and
// lift by the pixel's own, so that black stays where it is set. Together the two tables make
// the one Tone uses alone.
// A map of the picture read along a chunk's rows: the coefficients of the row last read.
struct MapRows {
    const GuidedMap* map = nullptr;
    int row = -1;
    std::vector<float> a;
    std::vector<float> b;

    float at(int x, int y, float logLuminance) {
        if (y != row) {
            map->row(y, a, b);
            row = y;
        }
        return a[static_cast<std::size_t>(x)] * logLuminance + b[static_cast<std::size_t>(x)];
    }
};

// The parts of the edit that read a pixel's surroundings, for the rows of a chunk: Haze, taken
// first, on the light as it came; then the base, and Tone split in two, the zones and Contrast
// read by the base's tone, then the black point and lift by the pixel's own, so that black stays
// where it is set. Together the two tables make the one Tone uses alone.
struct LocalStage {
    // The base of the tone Clarity and Local read, toned when either is set; and the base of the
    // picture as it came, which Haze reads. They are one unless colours are mixed to gray.
    MapRows base;
    MapRows hazeBase;
    MapRows area;  // the wide base, when Area contrast is set
    MapRows surround;  // the surroundings, when Dark areas or Light areas is set
    bool toned = false;
    LocalTone tone;
    ToneGains zones;
    ToneGains blacks;
    const HazeMap* hazeMap = nullptr;
    MapRows darkness;
    Haze haze;
    double hazeGain = 1;
    int width = 0;
    int firstRow = 0;

    // Colours to gray, between Haze and the rest.
    const GrayMix* mix = nullptr;
    Matrix3 toSrgb;

    bool active() const { return toned || hazeMap != nullptr; }
    int x(int pixel) const { return pixel % width; }
    int y(int pixel) const { return firstRow + pixel / width; }
    float areaAt(int pixel, float baseTone) { return area.map ? area.at(x(pixel), y(pixel), baseTone) : baseTone; }
    float surroundAt(int pixel, float logLuminance) { return surround.map ? surround.at(x(pixel), y(pixel), logLuminance) : logLuminance; }
};

ToneZones withoutBlacks(ToneZones zones) {
    zones.blacks = 0;
    return zones;
}

// White balance, exposure and tone in stops on R, G, B samples as stored: decoded, through the
// matrix, scaled by the tone curve's gain for the pixel's norm, and encoded again. Nothing is
// clipped before the tone curve has used it. Integer formats then have what was raised past white
// brought under it by the shoulder, for a `white` above 1, and what still leaves the range fitted
// by chroma, as the preview does; floats keep it.
void throughLinear(std::vector<float>& samples, const std::optional<Matrix3>& matrix, const ToneGains& gains, ToneNorm norm,
                   const std::array<double, 3>& luminance, bool clip, double white, LocalStage& local) {
    const auto normOf = [&](const std::array<double, 3>& rgb) {
        return norm == ToneNorm::Luminance ? luminance[0] * rgb[0] + luminance[1] * rgb[1] + luminance[2] * rgb[2]
                                           : std::max({rgb[0], rgb[1], rgb[2]});
    };
    for (std::size_t i = 0; i < samples.size(); i += 3) {
        float* p = &samples[i];
        std::array<double, 3> rgb{srgbDecode(p[0]), srgbDecode(p[1]), srgbDecode(p[2])};
        if (local.active()) {
            const auto pixel = static_cast<int>(i / 3);
            const auto y = static_cast<float>(luminance[0] * rgb[0] + luminance[1] * rgb[1] + luminance[2] * rgb[2]);
            const float logY = logDomain(y, kToneBaseFloor);
            // Detail is measured on the light as it came, before haze is taken.
            const float toneLogY = local.mix ? logDomain(static_cast<float>(mixedGray(*local.mix, local.toSrgb, rgb)), kToneBaseFloor) : logY;
            const float base = local.toned ? local.base.at(local.x(pixel), local.y(pixel), toneLogY) : 0;
            if (local.hazeMap) {
                const float hazeBase = local.hazeBase.at(local.x(pixel), local.y(pixel), logY);
                rgb = dehazed(local.haze, *local.hazeMap, rgb, local.darkness.at(local.x(pixel), local.y(pixel), hazeBase), local.hazeGain);
            }
            if (local.mix) {
                rgb.fill(mixedGray(*local.mix, local.toSrgb, rgb));
            }
            if (matrix) {
                rgb = *matrix * rgb;
            }
            if (local.toned) {
                const LocalToneGain gain = localToneGain(local.tone, toneLogY, base, local.areaAt(pixel, base), local.surroundAt(pixel, toneLogY), normOf(rgb));
                if (!local.zones.isIdentity()) {
                    const double g = local.zones(normOf(rgb) * gain.normScale);
                    for (double& c : rgb) {
                        c *= g;
                    }
                }
                if (!local.blacks.isIdentity()) {
                    const double g = local.blacks(normOf(rgb));
                    for (double& c : rgb) {
                        c *= g;
                    }
                }
                for (double& c : rgb) {
                    c *= gain.contrast;
                }
            } else if (!gains.isIdentity()) {
                const double g = gains(normOf(rgb));
                for (double& c : rgb) {
                    c *= g;
                }
            }
        } else {
            if (local.mix) {
                rgb.fill(mixedGray(*local.mix, local.toSrgb, rgb));
            }
            if (matrix) {
                rgb = *matrix * rgb;
            }
            if (!gains.isIdentity()) {
                const double gain = gains(normOf(rgb));
                for (double& c : rgb) {
                    c *= gain;
                }
            }
        }
        if (clip) {
            rgb = fitByChroma(shouldered(rgb, luminance, white), luminance);
            for (double& c : rgb) {
                c = std::clamp(c, 0.0, 1.0);
            }
        }
        p[0] = static_cast<float>(srgbEncode(rgb[0]));
        p[1] = static_cast<float>(srgbEncode(rgb[1]));
        p[2] = static_cast<float>(srgbEncode(rgb[2]));
    }
}

// The same on gray samples: the matrix is a gain alone there, as a gray picture takes no white
// balance, and the sample is its own norm.
void throughLinearGray(std::vector<float>& samples, double gain, const ToneGains& gains, bool clip, double white, LocalStage& local) {
    for (std::size_t i = 0; i < samples.size(); ++i) {
        float& sample = samples[i];
        double linear = srgbDecode(sample);
        if (local.active()) {
            const auto pixel = static_cast<int>(i);
            const float logY = logDomain(static_cast<float>(linear), kToneBaseFloor);
            const float base = local.toned ? local.base.at(local.x(pixel), local.y(pixel), logY) : 0;
            if (local.hazeMap) {
                const float d = local.darkness.at(local.x(pixel), local.y(pixel), local.hazeBase.at(local.x(pixel), local.y(pixel), logY));
                linear = dehazed(local.haze, *local.hazeMap, {linear, linear, linear}, d, local.hazeGain)[0];
            }
            linear *= gain;
            if (local.toned) {
                const LocalToneGain g = localToneGain(local.tone, logY, base, local.areaAt(pixel, base), local.surroundAt(pixel, logY), linear);
                if (!local.zones.isIdentity()) {
                    linear *= local.zones(linear * g.normScale);
                }
                if (!local.blacks.isIdentity()) {
                    linear *= local.blacks(linear);
                }
                linear *= g.contrast;
            } else if (!gains.isIdentity()) {
                linear *= gains(linear);
            }
        } else {
            linear *= gain;
            if (!gains.isIdentity()) {
                linear *= gains(linear);
            }
        }
        sample = static_cast<float>(srgbEncode(clip ? std::clamp(shoulder(linear, white), 0.0, 1.0) : linear));
    }
}

std::string_view trimmed(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// Numbers separated by spaces, as many as asked for and no more.
bool readNumbers(std::string_view text, float* out, int count) {
    const char* p = text.data();
    const char* end = text.data() + text.size();
    for (int i = 0; i < count; ++i) {
        while (p < end && (*p == ' ' || *p == '\t')) {
            ++p;
        }
        const auto [next, error] = std::from_chars(p, end, out[i]);
        if (error != std::errc()) {
            return false;
        }
        p = next;
    }
    while (p < end && (*p == ' ' || *p == '\t')) {
        ++p;
    }
    return p == end;
}

}  // namespace

float Curve::operator()(float x) const {
    if (samples.empty()) {
        return x;
    }
    const float position = std::clamp(x, 0.0F, 1.0F) * static_cast<float>(samples.size() - 1);
    const std::size_t i = std::min(static_cast<std::size_t>(position), samples.size() - 2);
    const float fraction = position - static_cast<float>(i);
    return samples[i] + (samples[i + 1] - samples[i]) * fraction;
}

namespace {

template <typename Map>
Curve sampledCurve(const Map& map) {
    Curve curve;
    curve.samples.resize(kCurveSamples);
    for (int i = 0; i < kCurveSamples; ++i) {
        curve.samples[static_cast<std::size_t>(i)] = static_cast<float>(map(static_cast<double>(i) / (kCurveSamples - 1)));
    }
    return curve;
}

}  // namespace

Curve levelsCurve(double black, double white, double gamma, double outBlack, double outWhite) {
    if (black == 0 && white == 1 && gamma == 1 && outBlack == 0 && outWhite == 1) {
        return {};
    }
    const double span = std::max(white - black, 1e-6);
    return sampledCurve([&](double x) {
        const double t = std::clamp((x - black) / span, 0.0, 1.0);
        return outBlack + (outWhite - outBlack) * std::pow(t, 1 / gamma);
    });
}

Curve lightnessCurve(double brightness, double contrast, double gamma) {
    if (brightness == 0 && contrast == 1 && gamma == 1) {
        return {};
    }
    return sampledCurve([&](double x) {
        return std::clamp((std::pow(x, 1 / gamma) - 0.5) * contrast + 0.5 + brightness, 0.0, 1.0);
    });
}

std::array<float, 3> ColorCube::operator()(float r, float g, float b) const {
    const int n = size;
    const auto grid = [&](float value, int c) {
        const float t = (value - domainMin[static_cast<std::size_t>(c)]) /
                        (domainMax[static_cast<std::size_t>(c)] - domainMin[static_cast<std::size_t>(c)]);
        return std::clamp(t, 0.0F, 1.0F) * static_cast<float>(n - 1);
    };
    float fr = grid(r, 0);
    float fg = grid(g, 1);
    float fb = grid(b, 2);
    const int ir = std::min(static_cast<int>(fr), n - 2);
    const int ig = std::min(static_cast<int>(fg), n - 2);
    const int ib = std::min(static_cast<int>(fb), n - 2);
    fr -= static_cast<float>(ir);
    fg -= static_cast<float>(ig);
    fb -= static_cast<float>(ib);
    const auto at = [&](int i, int j, int k) {
        return &rgb[((static_cast<std::size_t>(ib + k) * static_cast<std::size_t>(n) + static_cast<std::size_t>(ig + j)) *
                         static_cast<std::size_t>(n) +
                     static_cast<std::size_t>(ir + i)) *
                    3];
    };
    const float* c000 = at(0, 0, 0);
    const float* c111 = at(1, 1, 1);
    // The tetrahedron of the cell that holds the point, by the order of its three fractions.
    const float* first = nullptr;
    const float* second = nullptr;
    float w1 = 0;
    float w2 = 0;
    float w3 = 0;
    if (fr >= fg) {
        if (fg >= fb) {
            first = at(1, 0, 0), second = at(1, 1, 0), w1 = fr, w2 = fg, w3 = fb;
        } else if (fr >= fb) {
            first = at(1, 0, 0), second = at(1, 0, 1), w1 = fr, w2 = fb, w3 = fg;
        } else {
            first = at(0, 0, 1), second = at(1, 0, 1), w1 = fb, w2 = fr, w3 = fg;
        }
    } else {
        if (fb >= fg) {
            first = at(0, 0, 1), second = at(0, 1, 1), w1 = fb, w2 = fg, w3 = fr;
        } else if (fb >= fr) {
            first = at(0, 1, 0), second = at(0, 1, 1), w1 = fg, w2 = fb, w3 = fr;
        } else {
            first = at(0, 1, 0), second = at(1, 1, 0), w1 = fg, w2 = fr, w3 = fb;
        }
    }
    std::array<float, 3> out{};
    for (std::size_t c = 0; c < 3; ++c) {
        out[c] = c000[c] + w1 * (first[c] - c000[c]) + w2 * (second[c] - first[c]) + w3 * (c111[c] - second[c]);
    }
    return out;
}

ColorCube identityCube(int size) {
    ColorCube cube;
    cube.size = size;
    cube.rgb.resize(static_cast<std::size_t>(size) * size * size * 3);
    std::size_t at = 0;
    for (int b = 0; b < size; ++b) {
        for (int g = 0; g < size; ++g) {
            for (int r = 0; r < size; ++r) {
                cube.rgb[at++] = static_cast<float>(r) / static_cast<float>(size - 1);
                cube.rgb[at++] = static_cast<float>(g) / static_cast<float>(size - 1);
                cube.rgb[at++] = static_cast<float>(b) / static_cast<float>(size - 1);
            }
        }
    }
    return cube;
}

Result<ColorCube> parseCube(std::string_view text) {
    int size3d = 0;
    int size1d = 0;
    std::array<float, 3> domainMin{0, 0, 0};
    std::array<float, 3> domainMax{1, 1, 1};
    std::vector<float> values;
    int lineNumber = 0;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        const std::string_view line = trimmed(text.substr(0, newline));
        text = newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);
        ++lineNumber;
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto space = line.find_first_of(" \t");
        const std::string_view keyword = line.substr(0, space);
        const std::string_view rest = space == std::string_view::npos ? std::string_view() : trimmed(line.substr(space));
        const auto bad = [&] { return std::unexpected("line " + std::to_string(lineNumber) + " of the .cube file is not understood"); };
        if (keyword == "TITLE") {
            continue;
        }
        if (keyword == "LUT_3D_SIZE" || keyword == "LUT_1D_SIZE") {
            float n = 0;
            if (!readNumbers(rest, &n, 1) || n != std::floor(n)) {
                return bad();
            }
            (keyword == "LUT_3D_SIZE" ? size3d : size1d) = static_cast<int>(n);
            continue;
        }
        if (keyword == "DOMAIN_MIN" || keyword == "DOMAIN_MAX") {
            if (!readNumbers(rest, (keyword == "DOMAIN_MIN" ? domainMin : domainMax).data(), 3)) {
                return bad();
            }
            continue;
        }
        if (keyword == "LUT_3D_INPUT_RANGE" || keyword == "LUT_1D_INPUT_RANGE") {
            std::array<float, 2> range{};
            if (!readNumbers(rest, range.data(), 2)) {
                return bad();
            }
            domainMin.fill(range[0]);
            domainMax.fill(range[1]);
            continue;
        }
        std::array<float, 3> rgb{};
        if (!readNumbers(line, rgb.data(), 3)) {
            return bad();
        }
        values.insert(values.end(), rgb.begin(), rgb.end());
    }
    for (std::size_t c = 0; c < 3; ++c) {
        if (!(domainMax[c] > domainMin[c])) {
            return std::unexpected("the .cube file has an empty domain");
        }
    }
    if ((size3d > 0) == (size1d > 0)) {
        return std::unexpected("the .cube file gives no size, or two");
    }
    if (size3d > 0) {
        if (size3d < 2 || size3d > kLargestCube) {
            return std::unexpected("a .cube of " + std::to_string(size3d) + " points per side is not supported");
        }
        if (values.size() != static_cast<std::size_t>(size3d) * size3d * size3d * 3) {
            return std::unexpected("the .cube file has the wrong number of entries");
        }
        return ColorCube{size3d, domainMin, domainMax, std::move(values)};
    }
    if (size1d < 2 || size1d > kLargest1d) {
        return std::unexpected("a 1D .cube of " + std::to_string(size1d) + " points is not supported");
    }
    if (values.size() != static_cast<std::size_t>(size1d) * 3) {
        return std::unexpected("the .cube file has the wrong number of entries");
    }
    // Each channel through its own curve, sampled on a 3D grid.
    const auto curve = [&](float t, std::size_t c) {
        const float position = t * static_cast<float>(size1d - 1);
        const auto i = std::min(static_cast<std::size_t>(position), static_cast<std::size_t>(size1d - 2));
        const float fraction = position - static_cast<float>(i);
        return values[i * 3 + c] + (values[(i + 1) * 3 + c] - values[i * 3 + c]) * fraction;
    };
    ColorCube cube = identityCube(kCubeFrom1d);
    cube.domainMin = domainMin;
    cube.domainMax = domainMax;
    for (std::size_t i = 0; i < cube.rgb.size(); ++i) {
        cube.rgb[i] = curve(cube.rgb[i], i % 3);
    }
    return cube;
}

double maxChroma(double lightness, double hue) {
    if (lightness <= 0 || lightness >= 1) {
        return 0;
    }
    const double a = std::cos(hue);
    const double b = std::sin(hue);
    double low = 0;
    double high = kMostChroma;
    for (int i = 0; i < kGamutSteps; ++i) {
        const double middle = (low + high) / 2;
        (inGamut(oklabToLinear({lightness, a * middle, b * middle})) ? low : high) = middle;
    }
    return low;
}

double skinWeight(double chroma, double hueDegrees) {
    const double distance = std::abs(std::remainder(hueDegrees - kSkinHue, 360.0));
    if (distance >= kSkinHalfWidth || chroma >= kSkinMostChroma) {
        return 0;
    }
    const double band = 0.5 * (1 + std::cos(std::numbers::pi * distance / kSkinHalfWidth));
    const double fade = chroma <= kSkinChroma ? 1
                                              : 0.5 * (1 + std::cos(std::numbers::pi * (chroma - kSkinChroma) / (kSkinMostChroma - kSkinChroma)));
    return band * fade;
}

double vibrantChroma(double lightness, double chroma, double hue, double vibrance, bool protectSkin) {
    if (chroma <= 0 || vibrance == 0) {
        return chroma;
    }
    if (protectSkin) {
        vibrance *= 1 - (1 - kSkinShare) * skinWeight(chroma, hue * 180 / std::numbers::pi);
    }
    const double most = maxChroma(lightness, hue);
    const double room = most > 0 ? std::clamp(1 - chroma / most, 0.0, 1.0) : 0;
    return vibrance > 0 ? chroma * (1 + vibrance * room) : chroma / (1 - vibrance * (1 - room));
}

bool ColorEdit::operator==(const ColorEdit& other) const {
    const bool sameCube = cube == other.cube || (cube && other.cube && *cube == *other.cube);
    return sameCube && grayMix == other.grayMix && cubeStrength == other.cubeStrength && local == other.local && haze == other.haze && whiteBalance == other.whiteBalance && exposure == other.exposure && zones == other.zones &&
           toneNorm == other.toneNorm && workingSpace == other.workingSpace && tone == other.tone && lightness == other.lightness && chroma == other.chroma &&
           vibrance == other.vibrance && protectSkin == other.protectSkin && shoulder == other.shoulder;
}

std::optional<Matrix3> linearStage(const ColorEdit& edit, bool gray) {
    const bool balance = !gray && !edit.grayMix && !edit.whiteBalance.isIdentity();
    if (!balance && edit.exposure == 0) {
        return std::nullopt;
    }
    Matrix3 matrix = balance ? whiteBalanceMatrix(edit.whiteBalance, edit.workingSpace) : Matrix3{};
    const double gain = std::exp2(edit.exposure);
    for (double& m : matrix.m) {
        m *= gain;
    }
    return matrix;
}

float ToneGains::operator()(double norm) const {
    if (gains.empty()) {
        return 1;
    }
    const double stops = norm > 0 ? std::log2(norm) : kToneLowStops;
    const double position = std::clamp((stops - kToneLowStops) / (kToneHighStops - kToneLowStops), 0.0, 1.0) *
                            static_cast<double>(gains.size() - 1);
    const std::size_t i = std::min(static_cast<std::size_t>(position), gains.size() - 2);
    const auto fraction = static_cast<float>(position - static_cast<double>(i));
    return gains[i] + (gains[i + 1] - gains[i]) * fraction;
}

namespace {

double sigmoid(double z) { return 1 / (1 + std::exp(-z)); }

// An S-curve from 0 to 1 onto 0 to 1 that keeps 0, 1 and a pivot g, with slope k at the pivot
// and finite slopes at the ends. Each half is a piece of a logistic curve, scaled to its end and
// with its own steepness, found so that both halves leave the pivot at slope k; below 1 the
// halves are the inverses of those for 1/k, so lowering contrast mirrors raising it.
class SCurve {
public:
    SCurve(double pivot, double slope) : m_pivot(pivot), m_inverse(slope < 1) {
        const double k = m_inverse ? 1 / slope : slope;
        m_low = steepness([&](double a) { return pivot * a / 4 / (0.5 - sigmoid(-a * pivot)); }, k);
        m_high = steepness([&](double a) { return (1 - pivot) * a / 4 / (sigmoid(a * (1 - pivot)) - 0.5); }, k);
    }

    double operator()(double t) const {
        const double g = m_pivot;
        if (t <= g) {
            const double s0 = sigmoid(-m_low * g);
            if (m_inverse) {
                return g + std::log(1 / (s0 + t * (0.5 - s0) / g) - 1) / -m_low;
            }
            return g * (sigmoid(m_low * (t - g)) - s0) / (0.5 - s0);
        }
        const double s1 = sigmoid(m_high * (1 - g));
        if (m_inverse) {
            return g + std::log(1 / (0.5 + (t - g) * (s1 - 0.5) / (1 - g)) - 1) / -m_high;
        }
        return g + (1 - g) * (sigmoid(m_high * (t - g)) - 0.5) / (s1 - 0.5);
    }

private:
    // The steepness at which a half's slope at the pivot, which grows with it from 1, is k.
    template <typename Slope>
    static double steepness(Slope slope, double k) {
        double low = 1e-6;
        double high = 200;
        for (int i = 0; i < 100; ++i) {
            const double middle = (low + high) / 2;
            (slope(middle) < k ? low : high) = middle;
        }
        return (low + high) / 2;
    }

    double m_pivot;
    bool m_inverse;
    double m_low = 0;
    double m_high = 0;
};

}  // namespace

// Where Blacks' toe bends: a tone this far below white takes half its lift.
constexpr double kToe = 0.01;

// Where each zone acts, in stops below white. A zone that moves its tones 2 EV while its
// neighbours stay must be wide enough not to turn the curve back: a bell's steepest slope is
// 0.61 of its height over its width, so at 2 EV the width is at least 1.3 EV. Within that, the
// zones are kept apart: Whites from white up, Highlights about -1.25 EV, Midtones about middle
// gray, Shadows about -5 EV and gone before the darkest tones, which are Blacks'.
double toneZoneWeight(ToneZone zone, double stops) {
    const auto bell = [stops](double centre, double below, double above) {
        const double d = (stops - centre) / (stops < centre ? below : above);
        return std::exp(-0.5 * d * d);
    };
    switch (zone) {
    case ToneZone::Whites:
        return 0.5 * (1 + std::tanh(stops / 1.1));
    case ToneZone::Highlights:
        return bell(-1.25, 1.3, 1.3);
    case ToneZone::Midtones:
        return bell(-2.5, 1.3, 1.3);
    case ToneZone::Shadows:
        return bell(-5, 1.5, 1.3);
    case ToneZone::Blacks:
        return kToe / (std::exp2(stops) + kToe);
    }
    return 0;
}

ToneGains toneGains(const ToneZones& zones, int samples) {
    if (zones.isIdentity() || samples < 2) {
        return {};
    }
    const auto shadows = [](double x) { return toneZoneWeight(ToneZone::Shadows, x); };
    const auto midtones = [](double x) { return toneZoneWeight(ToneZone::Midtones, x); };
    const auto highlights = [](double x) { return toneZoneWeight(ToneZone::Highlights, x); };
    const auto whites = [](double x) { return toneZoneWeight(ToneZone::Whites, x); };
    // Contrast acts from the darkest zone to white, about middle gray.
    constexpr double kContrastLow = -10;
    const double gray = (std::log2(0.18) - kContrastLow) / -kContrastLow;
    const SCurve contrast(gray, std::exp2(std::clamp(zones.contrast, -1.0, 1.0)));
    // No zone alone turns the curve back; what several together might is held rising.
    constexpr double kLeastSlope = 0.05;
    constexpr double kBlackPoint = 0.02;
    const double lift = 3 * std::max(zones.blacks, 0.0);
    const double blackPoint = kBlackPoint * std::max(-zones.blacks, 0.0);

    ToneGains result;
    result.gains.resize(static_cast<std::size_t>(samples));
    const double step = (kToneHighStops - kToneLowStops) / (samples - 1);
    double previous = -1e300;
    for (int i = 0; i < samples; ++i) {
        const double x = kToneLowStops + step * i;
        double y = x + zones.shadows * shadows(x) + zones.midtones * midtones(x) + zones.highlights * highlights(x) +
                   zones.whites * whites(x);
        if (zones.contrast != 0) {
            const double t = (y - kContrastLow) / -kContrastLow;
            if (t > 0 && t < 1) {
                y = kContrastLow + contrast(t) * -kContrastLow;
            }
        }
        y = std::max(y, previous + kLeastSlope * step);
        previous = y;
        double out = std::exp2(y);
        if (blackPoint > 0) {
            out = std::max(0.0, (out - blackPoint) / (1 - blackPoint));
        }
        if (lift > 0) {
            // A toe: the darkest tones gain up to 1 + lift, white keeps its place.
            out = out * (1 + lift * kToe / (out + kToe)) / (1 + lift * kToe / (1 + kToe));
        }
        result.gains[static_cast<std::size_t>(i)] = static_cast<float>(out / std::exp2(x));
    }
    return result;
}

namespace {

double binOfStops(double stops) {
    return (stops - StopsHistogram::kLowStops) / (StopsHistogram::kHighStops - StopsHistogram::kLowStops) * StopsHistogram::kBins;
}

// Adds count spread evenly from one place to another in bins, clamped to the table; a span
// narrower than a millionth of a bin goes whole into its bin.
void spreadOver(std::vector<double>& spread, double from, double to, double count) {
    from = std::clamp(from, 0.0, double(StopsHistogram::kBins));
    to = std::clamp(to, 0.0, double(StopsHistogram::kBins));
    if (to - from < 1e-6) {
        spread[static_cast<std::size_t>(std::min(from, StopsHistogram::kBins - 1.0))] += count;
        return;
    }
    for (auto bin = static_cast<int>(from); bin < StopsHistogram::kBins && bin < to; ++bin) {
        const double overlap = std::min(to, bin + 1.0) - std::max(from, double(bin));
        spread[static_cast<std::size_t>(bin)] += count * overlap / (to - from);
    }
}

// Half the step between neighbouring sample values, as read from 0 to 1; none for floats.
float halfStepOf(PixelFormat format) {
    switch (format) {
    case PixelFormat::Bgrx8:
    case PixelFormat::Gray8:
        return 0.5F / 255;
    case PixelFormat::Rgba16:
    case PixelFormat::Gray16:
        return 0.5F / 65535;
    default:
        return 0;
    }
}

}  // namespace

StopsHistogram stopsHistogramOf(std::span<const ImageBuffer> tiles, const ColorEdit& edit) {
    ColorEdit balance;
    balance.whiteBalance = edit.whiteBalance;
    balance.workingSpace = edit.workingSpace;
    const std::array<double, 3> luminance{edit.workingSpace.m[3], edit.workingSpace.m[4], edit.workingSpace.m[5]};
    StopsHistogram histogram;
    // A stored value stands for every value within half a step of it, so a pixel is spread over
    // the tones its lowest and highest stand for: in the shadows, the steps of 8-bit samples are
    // wider than a bin, and counting each at one point would leave every other bin empty.
    const auto add = [&](double low, double high) {
        const auto at = [](double norm) { return norm > 0 ? binOfStops(std::log2(norm)) : 0.0; };
        spreadOver(histogram.counts, at(std::min(low, high)), at(std::max(low, high)), 1);
    };
    const Matrix3 toSrgb = toLinearSrgb(edit.workingSpace);
    std::vector<float> samples;
    for (const ImageBuffer& tile : tiles) {
        const bool gray = isGray(tile.format());
        const std::optional<Matrix3> matrix = linearStage(balance, gray);
        const int channels = channelsOf(tile.format());
        const float half = halfStepOf(tile.format());
        const auto decoded = [](float sample) { return srgbDecode(std::max(sample, 0.0F)); };
        const auto norm = [&](const float* p, float offset) {
            std::array<double, 3> rgb{decoded(p[0] + offset), decoded(p[1] + offset), decoded(p[2] + offset)};
            if (edit.grayMix) {
                return mixedGray(*edit.grayMix, toSrgb, rgb);
            }
            if (matrix) {
                rgb = *matrix * rgb;
            }
            return edit.toneNorm == ToneNorm::Luminance ? luminance[0] * rgb[0] + luminance[1] * rgb[1] + luminance[2] * rgb[2]
                                                        : std::max({rgb[0], rgb[1], rgb[2]});
        };
        samples.resize(static_cast<std::size_t>(tile.width()) * static_cast<std::size_t>(channels));
        for (int y = 0; y < tile.height(); ++y) {
            readRow(tile, y, samples.data());
            if (gray) {
                for (const float sample : samples) {
                    add(decoded(sample - half), decoded(sample + half));
                }
                continue;
            }
            for (std::size_t i = 0; i < samples.size(); i += 3) {
                add(norm(&samples[i], -half), norm(&samples[i], half));
            }
        }
    }
    return histogram;
}

StopsHistogram remapped(const StopsHistogram& histogram, const std::function<double(double)>& stops) {
    StopsHistogram result;
    std::fill(result.counts.begin(), result.counts.end(), 0.0);
    for (int i = 0; i < StopsHistogram::kBins; ++i) {
        const double count = histogram.counts[static_cast<std::size_t>(i)];
        if (count > 0) {
            spreadOver(result.counts, binOfStops(stops(StopsHistogram::stopsAt(i))), binOfStops(stops(StopsHistogram::stopsAt(i + 1))), count);
        }
    }
    return result;
}

double shoulderWhite(const ColorEdit& edit, const ToneGains& gains) {
    if (!edit.shoulder) {
        return 1;
    }
    double white = std::exp2(edit.exposure) * gains(std::exp2(edit.exposure));
    // Highlights raised while Whites are lowered may leave the brightest tone below white.
    constexpr double kReach = 4;
    constexpr int kSteps = 256;
    for (int i = 1; i <= kSteps; ++i) {
        const double tone = std::exp2(edit.exposure - kReach * i / kSteps);
        white = std::max(white, tone * gains(tone));
    }
    // Contrast bends at white, which the table, read between its samples, misses by a little: less
    // than a quarter of an 8-bit level is not a tone raised past white.
    return white > 1.002 ? white : 1;
}

double tonedStops(const ColorEdit& edit, const ToneGains& gains, double white, double stops) {
    const double exposed = std::exp2(stops + edit.exposure);
    return std::log2(std::max(shoulder(exposed * std::max(gains(exposed), 1e-30F), white), 1e-300));
}

ToneGraph toneGraph(const StopsHistogram& before, const ColorEdit& edit, int curvePoints) {
    ToneGraph graph;
    const ToneGains gains = toneGains(edit.zones);
    const double white = shoulderWhite(edit, gains);
    graph.curve.resize(static_cast<std::size_t>(std::max(curvePoints, 2)));
    for (std::size_t i = 0; i < graph.curve.size(); ++i) {
        const double stops = ToneGraph::kGraphLowStops +
                             (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * static_cast<double>(i) / static_cast<double>(graph.curve.size() - 1);
        graph.curve[i] = tonedStops(edit, gains, white, stops);
    }
    graph.before = before;
    graph.after = edit.exposure == 0 && gains.isIdentity() ? before : remapped(before, [&](double s) { return tonedStops(edit, gains, white, s); });
    return graph;
}

bool readsToneBase(const ColorEdit& edit) {
    // Local alone reads the zones differently, so without zones it changes nothing.
    return edit.local.clarity != 0 || edit.local.area != 0 || edit.local.movesAreas() || (edit.local.local != 0 && !edit.zones.isIdentity());
}

bool readsPictureGrid(const ColorEdit& edit) { return readsToneBase(edit) || edit.usesHaze(); }

PictureGrid pictureGridOf(const ImageBuffer& picture, const Matrix3& workingSpace, const std::optional<GrayMix>& mix) {
    const std::array<double, 3> luminance{workingSpace.m[3], workingSpace.m[4], workingSpace.m[5]};
    const Matrix3 toSrgb = toLinearSrgb(workingSpace);
    const int width = picture.width();
    const bool gray = isGray(picture.format());
    const int channels = channelsOf(picture.format());
    return pictureGrid(width, picture.height(), [&](int y, float* rgb, float* out) {
        thread_local std::vector<float> samples;
        samples.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(channels));
        readRow(picture, y, samples.data());
        for (int x = 0; x < width; ++x) {
            const float* p = samples.data() + static_cast<std::size_t>(x) * static_cast<std::size_t>(channels);
            float* c = rgb + static_cast<std::size_t>(x) * 3;
            if (gray) {
                c[0] = c[1] = c[2] = out[x] = static_cast<float>(srgbDecode(p[0]));
            } else if (mix) {
                c[0] = c[1] = c[2] = out[x] = static_cast<float>(mixedGray(*mix, toSrgb, {srgbDecode(p[0]), srgbDecode(p[1]), srgbDecode(p[2])}));
            } else {
                c[0] = static_cast<float>(srgbDecode(p[0]));
                c[1] = static_cast<float>(srgbDecode(p[1]));
                c[2] = static_cast<float>(srgbDecode(p[2]));
                out[x] = static_cast<float>(luminance[0] * c[0] + luminance[1] * c[1] + luminance[2] * c[2]);
            }
        }
    });
}

ImageBuffer applyColor(const ImageBuffer& source, const ColorEdit& edit, const std::stop_token& stop) {
    const PixelFormat format = source.format();
    const bool gray = isGray(format);
    const std::optional<Matrix3> linear = linearStage(edit, gray);
    const ToneGains gains = toneGains(edit.zones);
    const double white = shoulderWhite(edit, gains);
    const bool local = readsToneBase(edit);
    const bool hazy = edit.usesHaze();
    const bool mixing = edit.grayMix && !gray;
    const bool firstStage = linear || !gains.isIdentity() || local || hazy || mixing;
    if (edit.isIdentity() || (gray && !firstStage && edit.tone.isIdentity() && edit.lightness.isIdentity())) {
        return source;
    }
    const int channels = channelsOf(format);
    const bool clip = format != PixelFormat::Rgba32F && format != PixelFormat::Gray32F;
    const bool oklab = gray ? !edit.lightness.isIdentity() : edit.usesOklab();
    const ColorCube* cube = gray ? nullptr : edit.usedCube();
    const auto strength = static_cast<float>(std::min(edit.cubeStrength, 1.0));
    const ImageBuffer target = ImageBuffer::create(source.size(), format).withAlpha(source.hasAlpha());  // alpha is copied as it is
    const std::array<double, 3> luminance{edit.workingSpace.m[3], edit.workingSpace.m[4], edit.workingSpace.m[5]};
    const int width = source.width();
    ToneBase base;      // of the picture as it came
    ToneBase mixedBase;  // of the gray its colours are mixed to
    GuidedMap areaBase;
    GuidedMap surroundBase;
    HazeMap hazeMap;
    const bool areas = local && edit.local.area != 0;
    const bool surround = local && edit.local.movesAreas();
    if (local || hazy) {
        if (hazy || !mixing) {
            const PictureGrid grid = pictureGridOf(source, edit.workingSpace);
            if (stop.stop_requested()) {
                return {};
            }
            base = toneBaseOf(grid);
            if (hazy) {
                hazeMap = hazeMapOf(grid, base);
            }
            if (areas && !mixing) {
                areaBase = areaBaseOf(grid, base);
            }
            if (surround && !mixing) {
                surroundBase = surroundBaseOf(grid);
            }
        }
        if (local && mixing) {
            const PictureGrid grid = pictureGridOf(source, edit.workingSpace, edit.grayMix);
            mixedBase = toneBaseOf(grid);
            if (areas) {
                areaBase = areaBaseOf(grid, mixedBase);
            }
            if (surround) {
                surroundBase = surroundBaseOf(grid);
            }
        }
        if (stop.stop_requested()) {
            return {};
        }
    }
    LocalStage localStage;
    localStage.width = width;
    if (mixing) {
        localStage.mix = &*edit.grayMix;
        localStage.toSrgb = toLinearSrgb(edit.workingSpace);
    }
    if (local) {
        localStage.base.map = mixing ? &mixedBase : &base;
        localStage.area.map = areas ? &areaBase : nullptr;
        localStage.surround.map = surround ? &surroundBase : nullptr;
        localStage.toned = true;
        localStage.tone = edit.local;
        localStage.zones = toneGains(withoutBlacks(edit.zones));
        localStage.blacks = toneGains(ToneZones{.blacks = edit.zones.blacks});
    }
    if (hazy) {
        localStage.hazeBase.map = &base;
        localStage.hazeMap = &hazeMap;
        localStage.darkness.map = &hazeMap.darkness;
        localStage.haze = edit.haze;
        localStage.hazeGain = hazeGain(edit.haze, hazeMap, gray ? std::array<double, 3>{1.0 / 3, 1.0 / 3, 1.0 / 3} : luminance);
    }
    std::atomic<bool> stopped = false;
    inBands(source.height(), width, [&](int firstRow, int endRow) {
        LocalStage chunk = localStage;
        std::vector<float> samples;
        OklabPlanes planes;
        for (int y = firstRow; y < endRow; y += kRowsPerChunk) {
            if (stop.stop_requested()) {
                stopped = true;
                return;
            }
            const int rows = std::min(kRowsPerChunk, endRow - y);
            const std::size_t rowSamples = static_cast<std::size_t>(width) * static_cast<std::size_t>(channels);
            samples.resize(rowSamples * static_cast<std::size_t>(rows));
            for (int r = 0; r < rows; ++r) {
                readRow(source, y + r, samples.data() + rowSamples * static_cast<std::size_t>(r));
            }
            chunk.firstRow = y;
            if (firstStage && gray) {
                throughLinearGray(samples, linear ? linear->m[0] : 1.0, gains, clip, white, chunk);
            } else if (firstStage) {
                throughLinear(samples, linear, gains, edit.toneNorm, luminance, clip, white, chunk);
            }
            if (!edit.tone.isIdentity()) {
                for (float& sample : samples) {
                    sample = edit.tone(sample);
                }
            }
            if (oklab) {
                throughOklab(samples, channels, clip, planes, edit);
            }
            if (cube) {
                for (std::size_t i = 0; i < samples.size(); i += 3) {
                    const auto out = (*cube)(samples[i], samples[i + 1], samples[i + 2]);
                    for (std::size_t c = 0; c < 3; ++c) {
                        samples[i + c] += strength * (out[c] - samples[i + c]);
                    }
                }
            }
            for (int r = 0; r < rows; ++r) {
                writeRow(source, target, y + r, samples.data() + rowSamples * static_cast<std::size_t>(r));
            }
        }
    });
    return stopped ? ImageBuffer{} : target;
}

}  // namespace iv
