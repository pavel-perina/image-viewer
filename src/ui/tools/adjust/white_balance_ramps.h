#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace iv {

// The colours under the Temperature and Tint sliders of Adjust: what each place of the slider
// makes of a light gray, so that the track shows which way it turns the picture. Temperature at
// tint 0 and tint at 6500 K, as the other is not known when the track is drawn, in sRGB. Stops of
// {colour, outside} for ColorRamp, at even places along the slider, which for temperature are
// even in mireds as its slider is.
class WhiteBalanceRamps : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static constexpr int kStops = 33;

    explicit WhiteBalanceRamps(QObject* parent = nullptr);

    Q_INVOKABLE QVariantList temperature() const;
    Q_INVOKABLE QVariantList tint() const;
};

}  // namespace iv
