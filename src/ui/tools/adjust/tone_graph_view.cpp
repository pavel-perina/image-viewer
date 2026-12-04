#include "ui/tools/adjust/tone_graph_view.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "ui/viewer/histogram_handle.h"

namespace iv {

namespace {

// As HistogramView's field, and grays on it.
const QColor kBackground(16, 16, 16);
const QColor kClipped(34, 34, 34);
const QColor kGrid(44, 44, 44);
const QColor kWhiteLine(110, 110, 110);
const QColor kIdentity(80, 80, 80);
const QColor kBefore(66, 66, 66);
const QColor kAfter(150, 150, 150);
const QColor kCurve(235, 235, 235);

// The output axis: from the input's lowest to a stop and a half above white, so that what
// passes white shows above its line.
constexpr double kHighOutStops = 1.5;

}  // namespace

struct ToneGraphView::Impl {
    QVariant value;
    std::shared_ptr<const ToneGraph> graph;
};

ToneGraphView::ToneGraphView(QQuickItem* parent) : QQuickPaintedItem(parent), m_impl(std::make_unique<Impl>()) {
    setOpaquePainting(true);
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

double ToneGraphView::xOf(double stops) const {
    return (stops - ToneGraph::kGraphLowStops) / (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * width();
}

double ToneGraphView::yOf(double stops) const {
    return (kHighOutStops - stops) / (kHighOutStops - ToneGraph::kGraphLowStops) * height();
}

void ToneGraphView::paint(QPainter* painter) {
    const double w = width();
    const double h = height();
    painter->fillRect(QRectF(0, 0, w, h), kBackground);
    painter->fillRect(QRectF(0, 0, w, yOf(0)), kClipped);
    painter->setRenderHint(QPainter::Antialiasing);
    for (int stops = -8; stops <= 2; stops += 2) {
        painter->setPen(QPen(stops == 0 ? kWhiteLine : kGrid, 1));
        painter->drawLine(QPointF(xOf(stops), 0), QPointF(xOf(stops), h));
    }
    painter->setPen(QPen(kWhiteLine, 1));
    painter->drawLine(QPointF(0, yOf(0)), QPointF(w, yOf(0)));
    const auto& graph = m_impl->graph;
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

    painter->setPen(QPen(kIdentity, 1, Qt::DashLine));
    painter->drawLine(QPointF(xOf(ToneGraph::kGraphLowStops), yOf(ToneGraph::kGraphLowStops)), QPointF(xOf(kHighOutStops), yOf(kHighOutStops)));
    if (graph->curve.size() >= 2) {
        QPainterPath curve;
        const auto last = static_cast<double>(graph->curve.size() - 1);
        for (std::size_t i = 0; i < graph->curve.size(); ++i) {
            const double in = ToneGraph::kGraphLowStops + (ToneGraph::kGraphHighStops - ToneGraph::kGraphLowStops) * static_cast<double>(i) / last;
            const QPointF point(xOf(in), yOf(std::max(graph->curve[i], ToneGraph::kGraphLowStops - 1)));
            i == 0 ? curve.moveTo(point) : curve.lineTo(point);
        }
        painter->setClipRect(QRectF(0, 0, w, h));
        painter->setPen(QPen(kCurve, 1.5));
        painter->drawPath(curve);
    }
}

}  // namespace iv
