#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace iv {

// What the panel of Black and White asks core about the mix of colours to gray: the filters and
// the colours by name, and mixes as lists of stops, one for each colour, as previewColors takes.
class GrayMixer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QStringList filters READ filters CONSTANT)
    Q_PROPERTY(QStringList colours READ colours CONSTANT)
    Q_PROPERTY(double most READ most CONSTANT)  // stops either way

public:
    explicit GrayMixer(QObject* parent = nullptr);

    QStringList filters() const;
    QStringList colours() const;
    double most() const;

    Q_INVOKABLE QVariantList filterStops(int filter) const;
    // The filter whose mix this is, or -1 for one set by hand.
    Q_INVOKABLE int filterOf(const QVariantList& stops) const;
    // The mix that moves a colour, by its weights from ImageView::mixColourPicked.
    Q_INVOKABLE QVariantList moved(const QVariantList& stops, const QVariantList& weights, double by) const;
};

}  // namespace iv
