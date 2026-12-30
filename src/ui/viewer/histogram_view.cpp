#include "ui/viewer/histogram_view.h"

#include <QFontMetricsF>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "ui/viewer/histogram_handle.h"

namespace iv {

namespace {

constexpr QRgb kBackground = qRgb(16, 16, 16);
constexpr QRgb kGrid = qRgb(44, 44, 44);

// Indexed by which channels cover a pixel: bit 0 red, bit 1 green, bit 2 blue. A gray
// histogram covers all three. The base colours share one lightness and chroma in Helmlab's
// GenSpace, and the mixes share a lighter one, so no channel looks darker than the others. Each has
// the hue of its pure colour there: equal red and green in a blue look purple. The numbers come from
// tools/histogram_colours.py.
constexpr std::array<QRgb, 8> kCoverageColors{
    kBackground,
    qRgb(0xE1, 0x27, 0x1C),  // red
    qRgb(0x00, 0x98, 0x00),  // green
    qRgb(0xCF, 0xD1, 0x6F),  // red + green: yellowish
    qRgb(0x3D, 0x74, 0xEA),  // blue
    qRgb(0xFB, 0xA9, 0xF6),  // red + blue: pink
    qRgb(0x00, 0xE7, 0xE6),  // green + blue: teal
    qRgb(0xCC, 0xCC, 0xCC),  // all: light gray
};

struct BinRange {
    int first = 0;
    int last = 0;
};

BinRange usedBins(const Histogram& histogram) {
    int first = histogram.binCount() - 1;
    int last = 0;
    for (const auto& channel : histogram.channels) {
        for (int i = 0; i < std::ssize(channel); ++i) {
            if (channel[static_cast<std::size_t>(i)] != 0) {
                first = std::min(first, i);
                last = std::max(last, i);
            }
        }
    }
    if (first >= last) {  // empty, or a single value that still needs some width
        first = std::max(0, std::min(first, last) - 1);
        last = std::min(histogram.binCount() - 1, first + 2);
    }
    return {first, last};
}

// The step between the axis's numbers, for at most four steps across: a power of two for whole
// numbers, as their ranges are, and 1, 2 or 5 times a power of ten for others.
double labelStep(double span, bool whole) {
    const double least = span / 4;
    if (whole) {
        return std::max(1.0, std::exp2(std::ceil(std::log2(least))));
    }
    const double power = std::pow(10.0, std::floor(std::log10(least)));
    for (const double factor : {1.0, 2.0, 5.0}) {
        if (factor * power >= least) {
            return factor * power;
        }
    }
    return 10 * power;
}

// Adds up the bins that fall into each column of pixels.
std::vector<std::uint64_t> toColumns(const std::vector<std::uint64_t>& channel, BinRange bins, int width) {
    std::vector<std::uint64_t> columns(static_cast<std::size_t>(width), 0);
    const std::int64_t count = bins.last - bins.first + 1;
    for (int x = 0; x < width; ++x) {
        const std::int64_t begin = bins.first + x * count / width;
        const std::int64_t end = std::max(begin + 1, bins.first + (x + 1) * count / width);
        for (std::int64_t bin = begin; bin < end; ++bin) {
            columns[static_cast<std::size_t>(x)] += channel[static_cast<std::size_t>(bin)];
        }
    }
    return columns;
}

}  // namespace

struct HistogramView::Impl {
    std::shared_ptr<const Histogram> histogram;
    QVariant value;
    bool logScale = false;
    bool fitRange = false;
    double displayLow = 0;
    double displayHigh = 255;
    QFont labelFont;
    QColor labelColor{150, 150, 150};

    BinRange visibleBins() const {
        if (!histogram || histogram->binCount() == 0) {
            return {};
        }
        return fitRange ? usedBins(*histogram) : BinRange{0, histogram->binCount() - 1};
    }

    double binValue(int bin) const {
        const int last = std::max(1, histogram->binCount() - 1);
        return histogram->low + (histogram->high - histogram->low) * bin / last;
    }

    QString valueText(double value) const {
        return histogram->bitsPerBin == 0 ? QString::number(value, 'g', 4) : QString::number(static_cast<qint64>(std::lround(value)));
    }

    // The numbers from the first to the last value shown, at places from 0 to 1.
    std::vector<AxisLabel> labels() const {
        if (!histogram || histogram->binCount() == 0) {
            return {};
        }
        const BinRange bins = visibleBins();
        const double first = binValue(bins.first);
        const double last = binValue(bins.last);
        std::vector<AxisLabel> labels{{0, valueText(first)}};
        if (last > first) {
            const double step = labelStep(last - first, histogram->bitsPerBin != 0);
            for (double i = std::floor(first / step) + 1; i * step < last; ++i) {
                labels.push_back({(i * step - first) / (last - first), valueText(i * step)});
            }
        }
        labels.push_back({1, valueText(last)});
        return labels;
    }

    QImage render(int width, int height) const {
        QImage image(width, height, QImage::Format_RGB32);
        image.fill(kBackground);
        if (!histogram || histogram->binCount() == 0) {
            return image;
        }
        const std::vector<AxisLabel> marks = labels();
        for (std::size_t i = 1; i + 1 < marks.size(); ++i) {
            const int x = std::min(static_cast<int>(marks[i].x * width), width - 1);
            for (int y = 0; y < height; ++y) {
                reinterpret_cast<QRgb*>(image.scanLine(y))[x] = kGrid;
            }
        }
        const BinRange bins = visibleBins();
        const int channelCount = histogram->gray ? 1 : 3;

        std::array<std::vector<std::uint64_t>, 3> columns;
        for (int c = 0; c < channelCount; ++c) {
            columns[static_cast<std::size_t>(c)] = toColumns(histogram->channels[static_cast<std::size_t>(c)], bins, width);
        }

        // In a linear scale a clipped end would flatten everything else, so the two ends do
        // not set the height and may run off the top.
        std::uint64_t peak = 0;
        std::uint64_t peakWithEnds = 0;
        for (int c = 0; c < channelCount; ++c) {
            const auto& channel = columns[static_cast<std::size_t>(c)];
            for (int x = 0; x < width; ++x) {
                const std::uint64_t count = channel[static_cast<std::size_t>(x)];
                peakWithEnds = std::max(peakWithEnds, count);
                if (x > 0 && x < width - 1) {
                    peak = std::max(peak, count);
                }
            }
        }
        peak = peak > 0 ? peak : peakWithEnds;
        if (peak == 0) {
            return image;
        }

        const auto barHeight = [&](std::uint64_t value) {
            const double fraction = logScale ? std::log1p(static_cast<double>(value)) / std::log1p(static_cast<double>(peakWithEnds))
                                             : static_cast<double>(value) / static_cast<double>(peak);
            const int bar = static_cast<int>(std::lround(std::min(fraction, 1.0) * height));
            return value > 0 ? std::max(bar, 1) : 0;
        };

        // Each pixel is coloured by which channels reach it, so overlaps stay readable.
        for (int x = 0; x < width; ++x) {
            std::array<int, 3> bars{};
            for (int c = 0; c < 3; ++c) {
                const int source = histogram->gray ? 0 : c;
                bars[static_cast<std::size_t>(c)] = barHeight(columns[static_cast<std::size_t>(source)][static_cast<std::size_t>(x)]);
            }
            const int tallest = std::ranges::max(bars);
            for (int fromBottom = 0; fromBottom < tallest; ++fromBottom) {
                const std::size_t mask = (fromBottom < bars[0] ? 1u : 0u) | (fromBottom < bars[1] ? 2u : 0u) |
                                         (fromBottom < bars[2] ? 4u : 0u);
                reinterpret_cast<QRgb*>(image.scanLine(height - 1 - fromBottom))[x] = kCoverageColors[mask];
            }
        }
        return image;
    }
};

HistogramView::HistogramView(QQuickItem* parent) : QQuickPaintedItem(parent), m_impl(std::make_unique<Impl>()) {}

HistogramView::~HistogramView() = default;

QVariant HistogramView::histogram() const { return m_impl->value; }

void HistogramView::setHistogram(const QVariant& histogram) {
    m_impl->value = histogram;
    m_impl->histogram = histogram.value<std::shared_ptr<const Histogram>>();
    emit histogramChanged();
    emit displayChanged();
    update();
}

bool HistogramView::logScale() const { return m_impl->logScale; }

void HistogramView::setLogScale(bool enabled) {
    if (enabled != m_impl->logScale) {
        m_impl->logScale = enabled;
        emit displayChanged();
        update();
    }
}

bool HistogramView::fitRange() const { return m_impl->fitRange; }

void HistogramView::setFitRange(bool enabled) {
    if (enabled != m_impl->fitRange) {
        m_impl->fitRange = enabled;
        emit displayChanged();
        update();
    }
}

double HistogramView::displayLow() const { return m_impl->displayLow; }

void HistogramView::setDisplayLow(double value) {
    if (value != m_impl->displayLow) {
        m_impl->displayLow = value;
        emit displayChanged();
        update();
    }
}

double HistogramView::displayHigh() const { return m_impl->displayHigh; }

void HistogramView::setDisplayHigh(double value) {
    if (value != m_impl->displayHigh) {
        m_impl->displayHigh = value;
        emit displayChanged();
        update();
    }
}

QFont HistogramView::labelFont() const { return m_impl->labelFont; }

void HistogramView::setLabelFont(const QFont& font) {
    if (font != m_impl->labelFont) {
        m_impl->labelFont = font;
        emit labelsChanged();
        update();
    }
}

QColor HistogramView::labelColor() const { return m_impl->labelColor; }

void HistogramView::setLabelColor(const QColor& color) {
    if (color != m_impl->labelColor) {
        m_impl->labelColor = color;
        emit labelsChanged();
        update();
    }
}

std::vector<AxisLabel> HistogramView::axisLabels() const {
    std::vector<AxisLabel> labels = m_impl->labels();
    for (AxisLabel& label : labels) {
        label.x *= width();
    }
    return labels;
}

double HistogramView::tableBottom() const { return axisTableBottom(height(), m_impl->labelFont); }

double HistogramView::fieldBottom() const { return tableBottom() - kGrayTableHeight; }

QString HistogramView::description() const {
    const auto& histogram = m_impl->histogram;
    if (!histogram || histogram->binCount() == 0) {
        return {};
    }
    return QStringLiteral("Measured at %1 x %2")
        .arg(histogram->measuredSize.width)
        .arg(histogram->measuredSize.height);
}

void HistogramView::paint(QPainter* painter) {
    const qreal scale = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const double field = fieldBottom();
    const int columns = std::max(1, static_cast<int>(std::lround(width() * scale)));
    const int rows = std::max(1, static_cast<int>(std::lround(field * scale)));
    painter->drawImage(QRectF(0, 0, width(), field), m_impl->render(columns, rows));

    const auto& histogram = m_impl->histogram;
    if (!histogram || histogram->binCount() == 0) {
        return;
    }
    const BinRange bins = m_impl->visibleBins();
    const double first = m_impl->binValue(bins.first);
    const double last = m_impl->binValue(bins.last);
    const auto grayBetween = [&](double black, double white) {
        return [=](double place) { return white > black ? (std::lerp(first, last, place) - black) / (white - black) : 0.0; };
    };
    paintGrayTable(painter, QRectF(0, field, width(), kGrayTableHeight), grayBetween(histogram->low, histogram->high),
                   grayBetween(m_impl->displayLow, m_impl->displayHigh));
    paintAxisLabels(painter, QRectF(0, tableBottom() + 1, width(), height() - tableBottom() - 1), axisLabels(), m_impl->labelFont,
                    m_impl->labelColor);
}

}  // namespace iv
