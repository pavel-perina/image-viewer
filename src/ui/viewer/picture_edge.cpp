#include "ui/viewer/picture_edge.h"

#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>

#include <algorithm>
#include <cmath>
#include <memory>

namespace iv {

namespace {

int lineTexels(const EdgeLook& look, double devicePixelRatio) {
    return static_cast<int>(std::lround(std::max(0.0, look.lineWidth) * devicePixelRatio));
}

}  // namespace

int pictureEdgeTexels(const EdgeLook& look, double devicePixelRatio) {
    return lineTexels(look, devicePixelRatio) +
           static_cast<int>(std::ceil(static_cast<double>(look.darkness.size()) * devicePixelRatio));
}

QImage pictureEdgeAtlas(const EdgeLook& look, double devicePixelRatio) {
    const int n = pictureEdgeTexels(look, devicePixelRatio);
    const int line = lineTexels(look, devicePixelRatio);
    const int side = 2 * n + 1;
    QImage atlas(side, side, QImage::Format_ARGB32_Premultiplied);
    atlas.fill(Qt::transparent);
    const QList<double>& darkness = look.darkness;
    // The shadow's darkness so many pixels out from the line, the first pixel's middle at a half.
    const auto darknessAt = [&](double distance) {
        const double k = std::max(0.0, distance - 0.5);
        const auto i = static_cast<qsizetype>(k);
        if (i >= darkness.size()) {
            return 0.0;
        }
        const double next = i + 1 < darkness.size() ? darkness[i + 1] : 0.0;
        return darkness[i] + (next - darkness[i]) * (k - static_cast<double>(i));
    };
    // How far out from the rectangle a texel's middle lies, in device pixels: none for the middle.
    const auto out = [n](int t) { return t < n ? n - t - 0.5 : t > n ? t - n - 0.5 : -1.0; };
    // Under the line, twice the shadow's darkness at its edge; the corner multiplies the sides by it.
    const double under = darkness.isEmpty() ? 0.0 : 2 * darkness[0];
    const auto premultiplied = [](const QColor& color, double alpha) {
        alpha *= color.alphaF();
        return qRgba(qRound(color.red() * alpha), qRound(color.green() * alpha), qRound(color.blue() * alpha),
                     qRound(255 * alpha));
    };
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const double ox = out(x);
            const double oy = out(y);
            if (ox < 0 && oy < 0) {
                continue;  // inside the rectangle
            }
            if (ox < line && oy < line) {
                atlas.setPixel(x, y, premultiplied(look.lineColor, 1.0));
                continue;
            }
            // Out from the line, in logical pixels, or none beside it.
            const double sx = ox < line ? -1.0 : (ox - line) / devicePixelRatio;
            const double sy = oy < line ? -1.0 : (oy - line) / devicePixelRatio;
            const double shade = sx < 0   ? darknessAt(sy)
                                 : sy < 0 ? darknessAt(sx)
                                          : (under > 0 ? darknessAt(sx) * darknessAt(sy) / under : 0.0);
            atlas.setPixel(x, y, premultiplied(look.shadowColor, shade));
        }
    }
    return atlas;
}

namespace {

// The eight parts, sharing the atlas the node owns. The atlas replaced is kept until the next
// update: while the parts take the new one, one by one, the renderer compares each part's material
// with its neighbours', which still hold the old.
struct EdgeNode : QSGNode {
    std::unique_ptr<QSGTexture> texture;
    std::unique_ptr<QSGTexture> retired;
    double devicePixelRatio = 0;
};

}  // namespace

PictureEdge::PictureEdge(QQuickItem* parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

void PictureEdge::setPicture(const QRectF& picture) {
    if (picture != m_picture) {
        m_picture = picture;
        emit pictureChanged();
        update();
    }
}

void PictureEdge::setLook(const EdgeLook& look) {
    if (look != m_look) {
        m_look = look;
        m_atlasChanged = true;
        emit lookChanged();
        update();
    }
}

void PictureEdge::setLineWidth(double width) {
    EdgeLook look = m_look;
    look.lineWidth = width;
    setLook(look);
}

void PictureEdge::setLineColor(const QColor& color) {
    EdgeLook look = m_look;
    look.lineColor = color;
    setLook(look);
}

void PictureEdge::setDarkness(const QList<double>& darkness) {
    EdgeLook look = m_look;
    look.darkness = darkness;
    setLook(look);
}

void PictureEdge::setShadowColor(const QColor& color) {
    EdgeLook look = m_look;
    look.shadowColor = color;
    setLook(look);
}

void PictureEdge::itemChange(ItemChange change, const ItemChangeData& value) {
    if (change == ItemDevicePixelRatioHasChanged) {
        update();
    }
    QQuickItem::itemChange(change, value);
}

QSGNode* PictureEdge::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* node = static_cast<EdgeNode*>(old);
    if (m_picture.isEmpty() || m_look.isEmpty() || !window()) {
        delete node;
        return nullptr;
    }
    const double dpr = window()->effectiveDevicePixelRatio();
    if (!node) {
        node = new EdgeNode;
        for (int i = 0; i < 8; ++i) {
            QSGImageNode* part = window()->createImageNode();
            // Nearest, so that a side stretched from one texel takes nothing of its neighbours.
            part->setFiltering(QSGTexture::Nearest);
            part->setOwnsTexture(false);
            node->appendChildNode(part);
        }
        m_atlasChanged = true;
    }
    node->retired.reset();
    if (m_atlasChanged || node->devicePixelRatio != dpr) {
        node->retired = std::move(node->texture);
        node->texture.reset(window()->createTextureFromImage(pictureEdgeAtlas(m_look, dpr)));
        node->devicePixelRatio = dpr;
        m_atlasChanged = false;
        for (QSGNode* child = node->firstChild(); child; child = child->nextSibling()) {
            static_cast<QSGImageNode*>(child)->setTexture(node->texture.get());
        }
    }
    const int n = pictureEdgeTexels(m_look, dpr);
    const double w = n / dpr;
    const double t = n;
    const QRectF p = m_picture;
    const QRectF targets[8] = {
        {p.left() - w, p.top() - w, w, w},  {p.left(), p.top() - w, p.width(), w},  {p.right(), p.top() - w, w, w},
        {p.left() - w, p.top(), w, p.height()},                                    {p.right(), p.top(), w, p.height()},
        {p.left() - w, p.bottom(), w, w},   {p.left(), p.bottom(), p.width(), w},   {p.right(), p.bottom(), w, w},
    };
    const QRectF sources[8] = {
        {0, 0, t, t},     {t, 0, 1, t},     {t + 1, 0, t, t},
        {0, t, t, 1},                       {t + 1, t, t, 1},
        {0, t + 1, t, t}, {t, t + 1, 1, t}, {t + 1, t + 1, t, t},
    };
    int i = 0;
    for (QSGNode* child = node->firstChild(); child; child = child->nextSibling(), ++i) {
        auto* part = static_cast<QSGImageNode*>(child);
        part->setRect(targets[i]);
        part->setSourceRect(sources[i]);
    }
    return node;
}

}  // namespace iv
