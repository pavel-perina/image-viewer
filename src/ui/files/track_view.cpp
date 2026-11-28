#include "ui/files/track_view.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace iv {

namespace {

constexpr double kDotRadius = 3.5;    // pixels
constexpr double kLineWidth = 1.5;    // pixels
constexpr double kScaleShare = 0.3;   // the longest a scale bar may be, of the width
constexpr double kSmallestSpan = 50;  // metres shown at least, for a track that stood still

// The largest of 1, 2 and 5 times a power of ten that is at most the given distance.
double roundDistance(double metres) {
    const double power = std::pow(10.0, std::floor(std::log10(metres)));
    for (const double step : {5.0, 2.0, 1.0}) {
        if (step * power <= metres) {
            return step * power;
        }
    }
    return power;
}

}  // namespace

struct TrackView::Impl {
    std::shared_ptr<const GpsTrack> track;
    QVariant trackValue;
    QVariantList photos;
    std::vector<LocalPlane::Point> photoPoints;
    // Laid out for the current size: the plane, where its origin falls, and pixels per metre.
    std::optional<LocalPlane> plane;
    QPainterPath line;
    QPainterPath gaps;
    std::vector<QPointF> dots;
    double scale = 0;
    double scaleMetres = 0;
};

TrackView::TrackView(QQuickItem* parent) : QQuickPaintedItem(parent), m_impl(std::make_unique<Impl>()) {
    setAntialiasing(true);
    connect(this, &TrackView::styleChanged, this, [this] { update(); });
}

TrackView::~TrackView() = default;

QVariant TrackView::track() const { return m_impl->trackValue; }

void TrackView::setTrack(const QVariant& track) {
    m_impl->trackValue = track;
    m_impl->track = track.value<std::shared_ptr<const GpsTrack>>();
    relayout();
    emit trackChanged();
}

QVariantList TrackView::photos() const { return m_impl->photos; }

void TrackView::setPhotos(const QVariantList& photos) {
    m_impl->photos = photos;
    relayout();
    emit photosChanged();
}

double TrackView::scaleLength() const { return m_impl->scaleMetres * m_impl->scale; }

QString TrackView::scaleText() const {
    const double metres = m_impl->scaleMetres;
    if (metres <= 0) {
        return {};
    }
    return metres >= 1000 ? tr("%1 km").arg(metres / 1000) : tr("%1 m").arg(metres);
}

void TrackView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        relayout();
    }
}

void TrackView::relayout() {
    auto& d = *m_impl;
    d.line.clear();
    d.gaps.clear();
    d.dots.clear();
    d.scale = 0;
    d.scaleMetres = 0;
    const double margin = kDotRadius + kLineWidth;
    const double width = this->width() - 2 * margin;
    const double height = this->height() - 2 * margin;
    if (!d.track || d.track->empty() || width <= 0 || height <= 0) {
        update();
        emit layoutChanged();
        return;
    }
    const auto& points = d.track->points();
    const LocalPlane plane(points.front().latitude, points.front().longitude);
    std::vector<LocalPlane::Point> flat;
    flat.reserve(points.size());
    double west = std::numeric_limits<double>::max();
    double east = std::numeric_limits<double>::lowest();
    double south = west;
    double north = east;
    const auto extend = [&](const LocalPlane::Point& p) {
        west = std::min(west, p.east);
        east = std::max(east, p.east);
        south = std::min(south, p.north);
        north = std::max(north, p.north);
    };
    for (const auto& point : points) {
        flat.push_back(plane.project(point.latitude, point.longitude));
        extend(flat.back());
    }
    std::vector<LocalPlane::Point> photoPoints;
    for (const auto& photo : d.photos) {
        const auto map = photo.toMap();
        bool latitudeOk = false;
        bool longitudeOk = false;
        const double latitude = map.value(QStringLiteral("latitude")).toDouble(&latitudeOk);
        const double longitude = map.value(QStringLiteral("longitude")).toDouble(&longitudeOk);
        if (latitudeOk && longitudeOk && map.contains(QStringLiteral("latitude"))) {
            photoPoints.push_back(plane.project(latitude, longitude));
            extend(photoPoints.back());
        }
    }
    // North up and the same scale both ways, the shape centred in the item.
    const double spanEast = std::max(east - west, kSmallestSpan);
    const double spanNorth = std::max(north - south, kSmallestSpan);
    d.scale = std::min(width / spanEast, height / spanNorth);
    const QPointF centre(this->width() / 2, this->height() / 2);
    const double middleEast = (west + east) / 2;
    const double middleNorth = (south + north) / 2;
    const auto pixel = [&](const LocalPlane::Point& p) {
        return centre + QPointF((p.east - middleEast) * d.scale, -(p.north - middleNorth) * d.scale);
    };
    // Points closer than a pixel to the last one drawn add nothing but time to paint.
    QPointF last = pixel(flat.front());
    d.line.moveTo(last);
    for (std::size_t i = 1; i < flat.size(); ++i) {
        const QPointF next = pixel(flat[i]);
        if (!d.track->bridged(i - 1)) {
            d.line.lineTo(last);  // ends the solid part where the gap starts
            d.gaps.moveTo(last);
            d.gaps.lineTo(next);
            d.line.moveTo(next);
            last = next;
        } else if (std::abs(next.x() - last.x()) + std::abs(next.y() - last.y()) >= 1 || i + 1 == flat.size()) {
            d.line.lineTo(next);
            last = next;
        }
    }
    for (const auto& p : photoPoints) {
        d.dots.push_back(pixel(p));
    }
    d.scaleMetres = roundDistance(this->width() * kScaleShare / d.scale);
    update();
    emit layoutChanged();
}

void TrackView::paint(QPainter* painter) {
    const auto& d = *m_impl;
    painter->setRenderHint(QPainter::Antialiasing);
    QPen pen(m_lineColor, kLineWidth);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(d.line);
    pen.setColor(m_gapColor);
    pen.setDashPattern({3, 3});  // even dashes and spaces, in line widths: plainly broken
    painter->setPen(pen);
    painter->drawPath(d.gaps);
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_photoColor);
    for (const auto& dot : d.dots) {
        painter->drawEllipse(dot, kDotRadius, kDotRadius);
    }
}

}  // namespace iv
