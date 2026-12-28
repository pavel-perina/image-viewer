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
constexpr double kHighlightRadius = 6;  // pixels, the photo the list points at
constexpr double kReach = 8;          // pixels from a dot that a click still finds it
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
    std::vector<std::pair<int, QPointF>> dots;  // the photo's index, and where it is drawn
    int highlighted = -1;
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
    auto& impl = *m_impl;
    impl.line.clear();
    impl.gaps.clear();
    impl.dots.clear();
    impl.scale = 0;
    impl.scaleMetres = 0;
    const double margin = kHighlightRadius + kLineWidth;
    const double width = this->width() - 2 * margin;
    const double height = this->height() - 2 * margin;
    if (!impl.track || impl.track->empty() || width <= 0 || height <= 0) {
        update();
        emit layoutChanged();
        return;
    }
    const auto& points = impl.track->points();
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
    std::vector<std::pair<int, LocalPlane::Point>> photoPoints;
    for (int index = 0; index < impl.photos.size(); ++index) {
        const auto map = impl.photos[index].toMap();
        bool latitudeOk = false;
        bool longitudeOk = false;
        const double latitude = map.value(QStringLiteral("latitude")).toDouble(&latitudeOk);
        const double longitude = map.value(QStringLiteral("longitude")).toDouble(&longitudeOk);
        if (latitudeOk && longitudeOk && map.contains(QStringLiteral("latitude"))) {
            photoPoints.emplace_back(index, plane.project(latitude, longitude));
            extend(photoPoints.back().second);
        }
    }
    // North up and the same scale both ways, the shape centred in the item.
    const double spanEast = std::max(east - west, kSmallestSpan);
    const double spanNorth = std::max(north - south, kSmallestSpan);
    impl.scale = std::min(width / spanEast, height / spanNorth);
    const QPointF centre(this->width() / 2, this->height() / 2);
    const double middleEast = (west + east) / 2;
    const double middleNorth = (south + north) / 2;
    const auto pixel = [&](const LocalPlane::Point& p) {
        return centre + QPointF((p.east - middleEast) * impl.scale, -(p.north - middleNorth) * impl.scale);
    };
    // Points closer than a pixel to the last one drawn add nothing but time to paint.
    QPointF last = pixel(flat.front());
    impl.line.moveTo(last);
    for (std::size_t i = 1; i < flat.size(); ++i) {
        const QPointF next = pixel(flat[i]);
        if (!impl.track->bridged(i - 1)) {
            impl.line.lineTo(last);  // ends the solid part where the gap starts
            impl.gaps.moveTo(last);
            impl.gaps.lineTo(next);
            impl.line.moveTo(next);
            last = next;
        } else if (std::abs(next.x() - last.x()) + std::abs(next.y() - last.y()) >= 1 || i + 1 == flat.size()) {
            impl.line.lineTo(next);
            last = next;
        }
    }
    for (const auto& [index, p] : photoPoints) {
        impl.dots.emplace_back(index, pixel(p));
    }
    impl.scaleMetres = roundDistance(this->width() * kScaleShare / impl.scale);
    update();
    emit layoutChanged();
}

void TrackView::paint(QPainter* painter) {
    const auto& impl = *m_impl;
    painter->setRenderHint(QPainter::Antialiasing);
    QPen pen(m_lineColor, kLineWidth);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(impl.line);
    pen.setColor(m_gapColor);
    pen.setDashPattern({3, 3});  // even dashes and spaces, in line widths: plainly broken
    painter->setPen(pen);
    painter->drawPath(impl.gaps);
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_photoColor);
    const QPointF* chosen = nullptr;
    for (const auto& [index, dot] : impl.dots) {
        if (index == impl.highlighted) {
            chosen = &dot;
        } else {
            painter->drawEllipse(dot, kDotRadius, kDotRadius);
        }
    }
    if (chosen) {  // last, so that no other dot covers it, and ringed in the line's colour
        painter->setPen(QPen(m_lineColor, kLineWidth));
        painter->drawEllipse(*chosen, kHighlightRadius, kHighlightRadius);
    }
}

int TrackView::highlighted() const { return m_impl->highlighted; }

void TrackView::setHighlighted(int index) {
    if (m_impl->highlighted == index) {
        return;
    }
    m_impl->highlighted = index;
    update();
    emit highlightedChanged();
}

int TrackView::photoAt(double x, double y) const {
    int found = -1;
    double nearest = kReach * kReach;
    for (const auto& [index, dot] : m_impl->dots) {
        const double distance = (dot.x() - x) * (dot.x() - x) + (dot.y() - y) * (dot.y() - y);
        if (distance <= nearest) {
            nearest = distance;
            found = index;
        }
    }
    return found;
}

}  // namespace iv
