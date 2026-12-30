#include "ui/tools/adjust/tone_graph_view.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "core/color/oklab.h"
#include "ui/viewer/graph_axis.h"
#include "ui/viewer/histogram_handle.h"

namespace iv {

namespace {

// As HistogramView's field, and grays on it.
const QColor kBackground(16, 16, 16);
const QColor kGrid(44, 44, 44);
const QColor kWhiteLine(110, 110, 110);
const QColor kIdentity(80, 80, 80);
const QColor kBefore(66, 66, 66);
const QColor kAfter(150, 150, 150);
const QColor kCurve(235, 235, 235);
const QColor kZone(255, 255, 255, 34);
const QColor kZoneEdge(255, 255, 255, 110);

// The output axis ends at white, as the picture does: what passes it is clipped, so the curve
// runs flat along the top from where it reaches white. White is a pixel and a half below the top
// edge, so the flat part of the curve shows whole.
constexpr double kTopMargin = 1.5;

double stopsAcross(double place) {
    return ToneGraph::kGraphLowStops + (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * place;
}

// As the screen shows a tone: white and all above it alike.
double grayOf(double stops) { return srgbEncode(std::exp2(std::min(stops, 0.0))); }

double curveAt(const std::vector<double>& curve, double place) {
    const double at = std::clamp(place, 0.0, 1.0) * static_cast<double>(curve.size() - 1);
    const auto i = std::min(static_cast<std::size_t>(at), curve.size() - 2);
    return std::lerp(curve[i], curve[i + 1], at - static_cast<double>(i));
}

QString stopsText(int stops) {
    return stops < 0 ? QStringLiteral("\u2212%1").arg(-stops) : stops > 0 ? QStringLiteral("+%1").arg(stops) : QStringLiteral("0");
}

}  // namespace

struct ToneGraphView::Impl {
    QVariant value;
    std::shared_ptr<const ToneGraph> graph;
    QString zone;
    QFont labelFont;
    QColor labelColor{150, 150, 150};

    std::optional<ToneZone> zoneShown() const {
        static constexpr auto names = std::to_array<std::pair<std::string_view, ToneZone>>({
            {"whites", ToneZone::Whites},
            {"highlights", ToneZone::Highlights},
            {"midtones", ToneZone::Midtones},
            {"shadows", ToneZone::Shadows},
            {"blacks", ToneZone::Blacks},
        });
        for (const auto& [name, toneZone] : names) {
            if (zone == QLatin1StringView(name.data(), static_cast<qsizetype>(name.size()))) {
                return toneZone;
            }
        }
        return std::nullopt;
    }
};

ToneGraphView::ToneGraphView(QQuickItem* parent) : QQuickPaintedItem(parent), m_impl(std::make_unique<Impl>()) {
    setAntialiasing(true);
}

ToneGraphView::~ToneGraphView() = default;

QVariant ToneGraphView::graph() const { return m_impl->value; }

void ToneGraphView::setGraph(const QVariant& graph) {
    m_impl->value = graph;
    m_impl->graph = graph.value<std::shared_ptr<const ToneGraph>>();
    emit graphChanged();
    update();
}

QString ToneGraphView::zone() const { return m_impl->zone; }

void ToneGraphView::setZone(const QString& zone) {
    if (zone != m_impl->zone) {
        m_impl->zone = zone;
        emit zoneChanged();
        update();
    }
}

QFont ToneGraphView::labelFont() const { return m_impl->labelFont; }

void ToneGraphView::setLabelFont(const QFont& font) {
    if (font != m_impl->labelFont) {
        m_impl->labelFont = font;
        emit labelsChanged();
        update();
    }
}

QColor ToneGraphView::labelColor() const { return m_impl->labelColor; }

void ToneGraphView::setLabelColor(const QColor& color) {
    if (color != m_impl->labelColor) {
        m_impl->labelColor = color;
        emit labelsChanged();
        update();
    }
}

double ToneGraphView::tableBottom() const { return axisTableBottom(height(), m_impl->labelFont); }

double ToneGraphView::fieldBottom() const { return tableBottom() - kGrayTableHeight; }

double ToneGraphView::xOf(double stops) const {
    return (stops - ToneGraph::kGraphLowStops) / (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * width();
}

double ToneGraphView::yOf(double stops) const {
    return kTopMargin + -stops / -ToneGraph::kGraphLowStops * (fieldBottom() - kTopMargin);
}

void ToneGraphView::paint(QPainter* painter) {
    const double w = width();
    const double h = fieldBottom();
    painter->fillRect(QRectF(0, 0, w, h), kBackground);
    painter->setRenderHint(QPainter::Antialiasing);
    for (int stops = -8; stops <= 2; stops += 2) {
        painter->setPen(QPen(stops == 0 ? kWhiteLine : kGrid, 1));
        painter->drawLine(QPointF(xOf(stops), 0), QPointF(xOf(stops), h));
    }
    painter->setPen(QPen(kGrid, 1));
    for (int stops = -8; stops <= -2; stops += 2) {
        painter->drawLine(QPointF(0, yOf(stops)), QPointF(w, yOf(stops)));
    }
    const auto& graph = m_impl->graph;
    const auto in = [](double place) { return grayOf(stopsAcross(place)); };
    const bool curved = graph && graph->curve.size() >= 2;
    paintGrayTable(painter, QRectF(0, h, w, kGrayTableHeight), in,
                   [&](double place) { return curved ? grayOf(curveAt(graph->curve, place)) : in(place); });
    std::vector<AxisLabel> labels{{0, tr("EV")}};
    for (int stops = -8; stops <= 2; stops += 2) {
        labels.push_back({xOf(stops), stopsText(stops)});
    }
    paintAxisLabels(painter, QRectF(0, tableBottom() + 1, w, height() - tableBottom() - 1), labels, m_impl->labelFont, m_impl->labelColor);
    if (!graph) {
        return;
    }

    // Both sets of tones, one column a pixel wide, scaled together. Each bin is shared among the
    // columns it covers by how much of it each covers, so bins narrower or wider than a pixel
    // leave no empty columns. The first bin, which holds black and all below the table, and the
    // last are left out, as a clipped end would flatten the rest.
    const int columns = std::max(1, static_cast<int>(w));
    const auto toColumns = [&](const StopsHistogram& tones) {
        std::vector<double> sums(static_cast<std::size_t>(columns), 0);
        for (int bin = 1; bin < StopsHistogram::kBins - 1; ++bin) {
            const double count = tones.counts[static_cast<std::size_t>(bin)];
            const double from = xOf(StopsHistogram::stopsAt(bin));
            const double to = xOf(StopsHistogram::stopsAt(bin + 1));
            if (count == 0 || to <= 0 || from >= columns) {
                continue;
            }
            for (auto x = static_cast<int>(std::max(from, 0.0)); x < columns && x < to; ++x) {
                const double overlap = std::min(to, x + 1.0) - std::max(from, double(x));
                sums[static_cast<std::size_t>(x)] += count * overlap / (to - from);
            }
        }
        return sums;
    };
    const std::vector<double> before = toColumns(graph->before);
    const std::vector<double> after = toColumns(graph->after);
    const double peak = std::max(*std::ranges::max_element(before), *std::ranges::max_element(after));
    if (peak > 0) {
        const auto barTop = [&](double count) { return h - std::min(count / peak, 1.0) * h * 0.9; };
        QPainterPath area;
        area.moveTo(0, h);
        QPainterPath outline;
        for (int x = 0; x < columns; ++x) {
            area.lineTo(x, barTop(before[static_cast<std::size_t>(x)]));
            area.lineTo(x + 1, barTop(before[static_cast<std::size_t>(x)]));
            const QPointF point(x + 0.5, barTop(after[static_cast<std::size_t>(x)]));
            x == 0 ? outline.moveTo(point) : outline.lineTo(point);
        }
        area.lineTo(columns, h);
        area.closeSubpath();
        painter->setPen(Qt::NoPen);
        painter->setBrush(kBefore);
        painter->drawPath(area);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(kAfter, 1));
        painter->drawPath(outline);
    }

    // The zone pointed at, as how much of its slider acts on each tone, over the full height.
    if (const std::optional<ToneZone> zone = m_impl->zoneShown()) {
        QPainterPath weight;
        weight.moveTo(0, h);
        for (int x = 0; x <= columns; ++x) {
            const double in = ToneGraph::kGraphLowStops + (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * x / columns;
            weight.lineTo(x, h - toneZoneWeight(*zone, in) * h);
        }
        weight.lineTo(columns, h);
        painter->setPen(QPen(kZoneEdge, 1));
        painter->setBrush(kZone);
        painter->drawPath(weight);
        painter->setBrush(Qt::NoBrush);
    }

    painter->setPen(QPen(kIdentity, 1, Qt::DashLine));
    painter->drawLine(QPointF(xOf(ToneGraph::kGraphLowStops), yOf(ToneGraph::kGraphLowStops)), QPointF(xOf(0), yOf(0)));
    if (graph->curve.size() >= 2) {
        QPainterPath curve;
        const auto last = static_cast<double>(graph->curve.size() - 1);
        for (std::size_t i = 0; i < graph->curve.size(); ++i) {
            const double in = ToneGraph::kGraphLowStops + (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * static_cast<double>(i) / last;
            const QPointF point(xOf(in), yOf(std::clamp(graph->curve[i], ToneGraph::kGraphLowStops - 1, 0.0)));
            i == 0 ? curve.moveTo(point) : curve.lineTo(point);
        }
        painter->setClipRect(QRectF(0, 0, w, h));
        painter->setPen(QPen(kCurve, 1.5));
        painter->drawPath(curve);
    }
}

}  // namespace iv
