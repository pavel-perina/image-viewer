#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QQuickItem>
#include <QRectF>
#include <QtQml/qqmlregistration.h>

namespace iv {

// The edge around a rectangle, as one texture to be drawn in parts: a line of so many pixels, then
// a shadow outside it. Darkness is how much the shadow darkens what is behind it 1, 2, ... pixels
// out from the line, read at each pixel's middle and straight in between, none past the last.
struct EdgeLook {
    double lineWidth = 0;
    QColor lineColor = Qt::white;
    QList<double> darkness;  // empty for no shadow
    QColor shadowColor = Qt::black;

    bool isEmpty() const { return lineWidth <= 0 && darkness.isEmpty(); }
    bool operator==(const EdgeLook&) const = default;
};

// How many device pixels the edge reaches out from the rectangle: the side of each corner of the
// atlas.
int pictureEdgeTexels(const EdgeLook& look, double devicePixelRatio);

// The atlas: n texels of edge each side of one middle texel, which stands for the rectangle's
// edge and is stretched along it. The line is square at its corners. At a corner of the shadow
// the two sides' darkness is multiplied, as a blur of a dark rectangle gives, whose edge is half as
// dark as under it: the corner is lighter than the sides and rounds. Premultiplied.
QImage pictureEdgeAtlas(const EdgeLook& look, double devicePixelRatio);

// The line and shadow around a rectangle of the item, from the atlas in eight parts: the corners as
// they are, the sides stretched along the rectangle, nothing inside it, so that a picture over it
// costs no drawing twice, and all of it at once. The atlas is made again only when the look or the
// screen's scale changes.
class PictureEdge : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QRectF picture READ picture WRITE setPicture NOTIFY pictureChanged)
    Q_PROPERTY(double lineWidth READ lineWidth WRITE setLineWidth NOTIFY lookChanged)
    Q_PROPERTY(QColor lineColor READ lineColor WRITE setLineColor NOTIFY lookChanged)
    Q_PROPERTY(QList<double> darkness READ darkness WRITE setDarkness NOTIFY lookChanged)
    Q_PROPERTY(QColor shadowColor READ shadowColor WRITE setShadowColor NOTIFY lookChanged)

public:
    explicit PictureEdge(QQuickItem* parent = nullptr);

    QRectF picture() const { return m_picture; }
    void setPicture(const QRectF& picture);
    double lineWidth() const { return m_look.lineWidth; }
    void setLineWidth(double width);
    QColor lineColor() const { return m_look.lineColor; }
    void setLineColor(const QColor& color);
    QList<double> darkness() const { return m_look.darkness; }
    void setDarkness(const QList<double>& darkness);
    QColor shadowColor() const { return m_look.shadowColor; }
    void setShadowColor(const QColor& color);

signals:
    void pictureChanged();
    void lookChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    void setLook(const EdgeLook& look);

    QRectF m_picture;
    EdgeLook m_look;
    bool m_atlasChanged = true;
};

}  // namespace iv
