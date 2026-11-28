#pragma once

#include <QColor>
#include <QQuickPaintedItem>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "core/metadata/gps_track.h"

Q_DECLARE_METATYPE(std::shared_ptr<const iv::GpsTrack>)

namespace iv {

// Draws the shape of a GPS track, flattened around its start, north up, with the photos placed
// on it as dots: no map, only enough to see that the photos fall where the walk went. Steps
// where photos are not placed, a gap of unknown path, are dashed.
class TrackView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // A std::shared_ptr<const GpsTrack>, as BrowseContext::metadataTrack() gives it.
    Q_PROPERTY(QVariant track READ track WRITE setTrack NOTIFY trackChanged)
    // Maps with "latitude" and "longitude"; one without them is not drawn.
    Q_PROPERTY(QVariantList photos READ photos WRITE setPhotos NOTIFY photosChanged)
    Q_PROPERTY(QColor lineColor MEMBER m_lineColor NOTIFY styleChanged)
    Q_PROPERTY(QColor gapColor MEMBER m_gapColor NOTIFY styleChanged)
    Q_PROPERTY(QColor photoColor MEMBER m_photoColor NOTIFY styleChanged)
    // The photo, by its index in photos, drawn larger and ringed: the one the list points at.
    Q_PROPERTY(int highlighted READ highlighted WRITE setHighlighted NOTIFY highlightedChanged)
    // A round distance for a scale bar, and its length in pixels at the current size.
    Q_PROPERTY(double scaleLength READ scaleLength NOTIFY layoutChanged)
    Q_PROPERTY(QString scaleText READ scaleText NOTIFY layoutChanged)

public:
    explicit TrackView(QQuickItem* parent = nullptr);
    ~TrackView() override;

    QVariant track() const;
    void setTrack(const QVariant& track);
    QVariantList photos() const;
    void setPhotos(const QVariantList& photos);
    double scaleLength() const;
    QString scaleText() const;
    int highlighted() const;
    void setHighlighted(int index);
    // The photo whose dot is nearest a point of the item, within a few pixels, or -1.
    Q_INVOKABLE int photoAt(double x, double y) const;

    void paint(QPainter* painter) override;

signals:
    void trackChanged();
    void photosChanged();
    void styleChanged();
    void layoutChanged();
    void highlightedChanged();

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    void relayout();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
    QColor m_lineColor;
    QColor m_gapColor;
    QColor m_photoColor;
};

}  // namespace iv
