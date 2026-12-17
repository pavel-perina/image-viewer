#include "ui/tools/adjust/white_balance_ramps.h"

#include <QColor>
#include <QVariantMap>
#include <algorithm>

#include "core/color/color.h"
#include "core/color/oklab.h"
#include "core/color/white_balance.h"
#include "kit/controls/slider_scale.h"

namespace iv {

namespace {

// Linear: light enough that the colours show on a dark panel, with room for the gain of a
// channel before it clips.
constexpr double kGray = 0.35;

QVariantMap stopOf(const WhiteBalance& balance) {
    const Matrix3 srgb = rgbToXyz(kSrgbPrimaries);
    std::array<double, 3> rgb = whiteBalanceMatrix(balance, srgb) * std::array<double, 3>{kGray, kGray, kGray};
    rgb = fitByChroma(rgb, {srgb.m[3], srgb.m[4], srgb.m[5]});
    // Blue spans four fifths of the track. Halve its chroma after gamut fitting
    // so it keeps its hue and lightness without dominating the panel.
    if (balance.kelvin < 6500) {
        const auto lab = linearToOklab(rgb[0], rgb[1], rgb[2]);
        const auto soft = oklabToLinear({lab.L, lab.a * 0.5, lab.b * 0.5});
        rgb = {soft.r, soft.g, soft.b};
    }
    const auto encoded = [](double linear) { return srgbEncode(std::clamp(linear, 0.0, 1.0)); };
    return {{QStringLiteral("colour"), QColor::fromRgbF(static_cast<float>(encoded(rgb[0])), static_cast<float>(encoded(rgb[1])),
                                                        static_cast<float>(encoded(rgb[2])))},
            {QStringLiteral("outside"), false}};
}

}  // namespace

WhiteBalanceRamps::WhiteBalanceRamps(QObject* parent) : QObject(parent) {}

QVariantList WhiteBalanceRamps::temperature() const {
    SliderScale scale;
    scale.setKind(SliderScale::Kind::Reciprocal);
    scale.setFrom(kMinKelvin);
    scale.setTo(kMaxKelvin);
    QVariantList stops;
    for (int i = 0; i < kStops; ++i) {
        stops.append(stopOf({.kelvin = scale.valueAt(static_cast<double>(i) / (kStops - 1)), .tint = 0}));
    }
    return stops;
}

QVariantList WhiteBalanceRamps::tint() const {
    QVariantList stops;
    for (int i = 0; i < kStops; ++i) {
        stops.append(stopOf({.kelvin = 6500, .tint = -kMaxTint + 2 * kMaxTint * i / (kStops - 1)}));
    }
    return stops;
}

}  // namespace iv
