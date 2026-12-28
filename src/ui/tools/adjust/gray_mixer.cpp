#include "ui/tools/adjust/gray_mixer.h"

#include <algorithm>
#include <cmath>

#include "core/color/gray_mix.h"

namespace iv {

namespace {

constexpr std::array kFilters{GrayFilter::None, GrayFilter::Yellow, GrayFilter::Orange, GrayFilter::Red, GrayFilter::Green, GrayFilter::Blue};

using Values = std::array<double, GrayMix::kColours>;

QVariantList toList(const Values& values) { return QVariantList(values.begin(), values.end()); }

Values fromList(const QVariantList& list) {
    Values values{};
    for (std::size_t i = 0; i < std::min(values.size(), static_cast<std::size_t>(list.size())); ++i) {
        values[i] = list[static_cast<qsizetype>(i)].toDouble();
    }
    return values;
}

}  // namespace

GrayMixer::GrayMixer(QObject* parent) : QObject(parent) {}

QStringList GrayMixer::filters() const { return {tr("None"), tr("Yellow"), tr("Orange"), tr("Red"), tr("Green"), tr("Blue")}; }

QStringList GrayMixer::colours() const {
    return {tr("Red"), tr("Orange"), tr("Yellow"), tr("Green"), tr("Cyan"), tr("Blue"), tr("Violet"), tr("Magenta")};
}

double GrayMixer::most() const { return kMaxGrayMixStops; }

QVariantList GrayMixer::filterStops(int filter) const {
    const bool known = filter >= 0 && filter < static_cast<int>(kFilters.size());
    return toList(grayFilterMix(known ? kFilters[static_cast<std::size_t>(filter)] : GrayFilter::None).stops);
}

int GrayMixer::filterOf(const QVariantList& stops) const {
    const Values values = fromList(stops);
    for (std::size_t i = 0; i < kFilters.size(); ++i) {
        const Values filter = grayFilterMix(kFilters[i]).stops;
        if (std::ranges::equal(values, filter, [](double a, double b) { return std::abs(a - b) < 1e-6; })) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

QVariantList GrayMixer::moved(const QVariantList& stops, const QVariantList& weights, double by) const {
    return toList(movedAt({fromList(stops)}, fromList(weights), by).stops);
}

}  // namespace iv
