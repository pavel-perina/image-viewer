#include "ui/tools/adjust/gray_mix_overlay.h"

#include <cmath>

namespace iv {

GrayMixOverlay::GrayMixOverlay(QQuickItem* parent) : ImageOverlay(parent) {}

void GrayMixOverlay::setPatch(const QRectF& patch) {
    if (patch != m_patch) {
        m_patch = patch;
        update();
        emit patchChanged();
    }
}

void GrayMixOverlay::pressed(QPointF itemPoint) {
    if (!view()) {
        return;
    }
    const PointD from = toImage(itemPoint - QPointF(kPatch / 2, kPatch / 2));
    const PointD to = toImage(itemPoint + QPointF(kPatch / 2, kPatch / 2));
    m_pressY = itemPoint.y();
    setPatch(QRectF(QPointF(std::floor(from.x), std::floor(from.y)), QPointF(std::ceil(to.x), std::ceil(to.y))));
    emit picked(m_patch);
}

void GrayMixOverlay::dragged(QPointF itemPoint, bool moved) {
    if (moved) {
        emit this->moved((m_pressY - itemPoint.y()) / kPerStop);
    }
}

void GrayMixOverlay::released(QPointF /*itemPoint*/) { setPatch({}); }

Qt::CursorShape GrayMixOverlay::cursorAt(QPointF /*itemPoint*/) const { return Qt::SizeVerCursor; }

void GrayMixOverlay::paint(QPainter* painter) {
    if (!m_patch.isEmpty() && view()) {
        drawFrame(painter, m_patch);
    }
}

}  // namespace iv
