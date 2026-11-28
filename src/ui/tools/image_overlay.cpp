#include "ui/tools/image_overlay.h"

#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>

namespace iv {

namespace {

constexpr double kDragAfter = 4;  // how far the mouse moves before it is a drag, in item units

}  // namespace

ImageOverlay::ImageOverlay(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::CrossCursor);
}

void ImageOverlay::setView(ImageView* view) {
    if (view == m_view) {
        return;
    }
    if (m_view) {
        disconnect(m_view, nullptr, this, nullptr);
    }
    m_view = view;
    if (m_view) {
        connect(m_view, &ImageView::zoomChanged, this, [this] { update(); });
    }
    viewAttached();
    emit viewChanged();
}

void ImageOverlay::setStyle(OverlayStyle* style) {
    if (style == m_style) {
        return;
    }
    if (m_style) {
        disconnect(m_style, nullptr, this, nullptr);
    }
    m_style = style;
    if (m_style) {
        connect(m_style, &OverlayStyle::changed, this, [this] { update(); });
    }
    update();
    emit styleChanged();
}

const OverlayStyle& ImageOverlay::style() const {
    static const OverlayStyle plain;
    return m_style ? *m_style : plain;
}

void ImageOverlay::strokeLine(QPainter* painter, QPointF a, QPointF b, const QColor& colour, Stroke stroke) const {
    painter->setPen(QPen(style().outline(), stroke.chosen ? 4.5 : 3.0, Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(a, b);
    painter->setPen(QPen(colour, stroke.chosen ? 2.5 : 1.5, stroke.dashed ? Qt::DashLine : Qt::SolidLine, Qt::FlatCap));
    painter->drawLine(a, b);
}

void ImageOverlay::drawFrame(QPainter* painter, const QRectF& imageRect) const {
    constexpr double kSmallestFrame = 7;  // in item units
    const QPointF a = toItem({imageRect.left(), imageRect.top()});
    const QPointF b = toItem({imageRect.right(), imageRect.bottom()});
    const QPointF centre = (a + b) / 2;
    const double width = std::max(kSmallestFrame, b.x() - a.x());
    const double height = std::max(kSmallestFrame, b.y() - a.y());
    const QRectF frame(snapped(centre.x() - width / 2), snapped(centre.y() - height / 2), snapped(width), snapped(height));
    const double line = devicePixel();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(style().line(), line));
    painter->drawRect(frame.adjusted(-line, -line, 0, 0));
    painter->setPen(QPen(style().outline(), line));
    painter->drawRect(frame.adjusted(-2 * line, -2 * line, line, line));
    painter->restore();
}

void ImageOverlay::drawGrip(QPainter* painter, QPointF at, const QColor& colour, Grip grip) const {
    const double r = grip.chosen ? 4.5 : 3.5;
    QColor faint = style().outline();
    faint.setAlphaF(faint.alphaF() * 0.6F);
    painter->setPen(QPen(style().outline(), 1));
    painter->setBrush(grip.chosen ? style().line() : grip.hollow ? faint : colour);
    painter->drawEllipse(at, r, r);
    if (grip.hollow && !grip.chosen) {
        painter->setPen(QPen(colour, 1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(at, r - 1, r - 1);
    }
}

PointD ImageOverlay::toImage(QPointF itemPoint) const {
    const QPointF p = m_view ? m_view->itemToImage(mapToItem(m_view, itemPoint)) : itemPoint;
    return {p.x(), p.y()};
}

QPointF ImageOverlay::toItem(PointD imagePoint) const {
    const QPointF p(imagePoint.x, imagePoint.y);
    return m_view ? mapFromItem(m_view, m_view->imageToItem(p)) : p;
}

QPointF ImageOverlay::toItemSnapped(PointD imagePoint) const {
    const QPointF p = toItem(imagePoint);
    return {snapped(p.x()), snapped(p.y())};
}

double ImageOverlay::snapped(double itemLength) const {
    const double pixel = devicePixel();
    return std::round(itemLength / pixel) * pixel;
}

double ImageOverlay::itemPerPixel() const {
    return m_view ? m_view->imageToItem({1, 0}).x() - m_view->imageToItem({0, 0}).x() : 1;
}

double ImageOverlay::devicePixel() const {
    return window() ? 1 / window()->effectiveDevicePixelRatio() : 1.0;
}

void ImageOverlay::mousePressEvent(QMouseEvent* event) {
    if (!m_view || !usable()) {
        event->ignore();
        return;
    }
    forceActiveFocus();  // for Space and the tool's keys
    m_lastItem = event->position();
    m_shiftHeld = event->modifiers().testFlag(Qt::ShiftModifier);
    if (event->button() != Qt::LeftButton || m_spaceHeld) {
        m_mouse = Mouse::Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    m_mouse = Mouse::Tool;
    m_pressItem = event->position();
    m_moved = false;
    pressed(event->position());
}

void ImageOverlay::mouseMoveEvent(QMouseEvent* event) {
    const QPointF item = event->position();
    m_shiftHeld = event->modifiers().testFlag(Qt::ShiftModifier);
    if (m_mouse == Mouse::Pan && m_view) {
        m_view->panBy(item.x() - m_lastItem.x(), item.y() - m_lastItem.y());
    } else if (m_mouse == Mouse::Tool) {
        m_moved = m_moved || std::hypot(item.x() - m_pressItem.x(), item.y() - m_pressItem.y()) >= kDragAfter;
        dragged(item, m_moved);
    }
    m_lastItem = item;
}

void ImageOverlay::mouseReleaseEvent(QMouseEvent* event) {
    if (m_mouse == Mouse::Tool) {
        released(event->position());
    }
    m_mouse = Mouse::Up;
    setCursor(m_spaceHeld ? Qt::OpenHandCursor : cursorAt(event->position()));
}

void ImageOverlay::hoverMoveEvent(QHoverEvent* event) {
    if (m_mouse == Mouse::Up && m_view && usable()) {
        setCursor(m_spaceHeld ? Qt::OpenHandCursor : cursorAt(event->position()));
    }
    event->ignore();  // the page underneath reveals its panel at the edge
}

void ImageOverlay::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    if (!keyPressed(event)) {
        event->ignore();
    }
}

void ImageOverlay::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = false;
        setCursor(Qt::CrossCursor);
        return;
    }
    event->ignore();
}

}  // namespace iv
