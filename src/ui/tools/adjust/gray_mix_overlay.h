#pragma once

#include <QRectF>
#include <QtQml/qqmlregistration.h>

#include "ui/tools/image_overlay.h"

namespace iv {

// Lightens or darkens a colour of Black and White on the picture: pressed on the colour and
// dragged up or down. It says where and how far; the panel asks what colour is there and
// changes the mix.
class GrayMixOverlay : public ImageOverlay {
    Q_OBJECT
    QML_ELEMENT
    // What the press took, in pixels of the image as shown; empty while the button is up.
    Q_PROPERTY(QRectF patch READ patch NOTIFY patchChanged)

public:
    // Dragged this far, in item units, a colour moves by one stop.
    static constexpr double kPerStop = 100;
    // Across, on screen: what an eye takes as one spot, rather than a pixel and its noise.
    static constexpr double kPatch = 9;

    explicit GrayMixOverlay(QQuickItem* parent = nullptr);

    QRectF patch() const { return m_patch; }

    void paint(QPainter* painter) override;

signals:
    void patchChanged();
    void picked(const QRectF& patch);
    // Up is lighter; counted from the press.
    void moved(double stops);

protected:
    void pressed(QPointF itemPoint) override;
    void dragged(QPointF itemPoint, bool moved) override;
    void released(QPointF itemPoint) override;
    Qt::CursorShape cursorAt(QPointF itemPoint) const override;

private:
    void setPatch(const QRectF& patch);

    QRectF m_patch;
    double m_pressY = 0;
};

}  // namespace iv
