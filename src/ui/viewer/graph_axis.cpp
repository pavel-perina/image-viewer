#include "ui/viewer/graph_axis.h"

#include <QFontMetricsF>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace iv {

void paintGrayTable(QPainter* painter, const QRectF& area, const std::function<double(double)>& in,
                    const std::function<double(double)>& out) {
    const qreal scale = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const int width = std::max(1, static_cast<int>(std::lround(area.width() * scale)));
    QImage image(width, 2, QImage::Format_RGB32);
    for (int row = 0; row < 2; ++row) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(row));
        for (int x = 0; x < width; ++x) {
            const double gray = (row == 0 ? in : out)((x + 0.5) / width);
            const int level = static_cast<int>(std::lround(std::clamp(gray, 0.0, 1.0) * 255));
            line[x] = qRgb(level, level, level);
        }
    }
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter->drawImage(area, image);
    painter->restore();
}

double axisTableBottom(double height, const QFont& font) { return std::floor(height - QFontMetricsF(font).height() - 1); }

void paintAxisLabels(QPainter* painter, const QRectF& area, const std::vector<AxisLabel>& labels, const QFont& font,
                     const QColor& color) {
    if (labels.empty()) {
        return;
    }
    const QFontMetricsF metrics(font);
    const double gap = metrics.horizontalAdvance(QLatin1Char('0'));
    const auto placed = [&](const AxisLabel& label) {
        const double width = metrics.horizontalAdvance(label.text);
        const double left = std::clamp(label.x - width / 2, area.left(), std::max(area.left(), area.right() - width));
        return QRectF(left, area.top(), width, area.height());
    };
    painter->save();
    painter->setFont(font);
    painter->setPen(color);
    const auto write = [&](const QRectF& place, const QString& text) {
        painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, text);
    };
    const QRectF last = placed(labels.back());
    double taken = area.left() - gap;
    for (std::size_t i = 0; i + 1 < labels.size(); ++i) {
        const QRectF place = placed(labels[i]);
        if (place.left() >= taken + gap && place.right() + gap <= last.left()) {
            write(place, labels[i].text);
            taken = place.right();
        }
    }
    write(last, labels.back().text);
    painter->restore();
}

}  // namespace iv
