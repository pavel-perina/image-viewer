#pragma once

#include <QObject>
#include <QPointF>
#include <QVariantAnimation>
#include <QtQml/qqmlregistration.h>

#include <deque>
#include <optional>

class QWheelEvent;

namespace iv {

// How fast a touchpad swipe was going when the fingers left, from the steps it sent. Where the
// fingers were over the last part of the swipe is fitted with a parabola, whose slope at the
// last step is the speed, as Android and Chromium measure a fling: a short, quick swipe still
// speeding up when the fingers leave gives the speed it reached, not its average. Nothing when
// the fingers stood still before they left, or moved too slowly for the view to coast, so that
// placing a view exactly keeps it there.
class SwipeSpeed {
public:
    // How far back the speed is measured, how long the fingers may stand before it counts as
    // still, and the least speed that coasts, in pixels a second.
    static constexpr qint64 kWindowMs = 100;
    static constexpr qint64 kStillMs = 50;
    static constexpr double kLeastSpeed = 200;

    void start() { m_steps.clear(); }
    void add(qint64 timeMs, QPointF pixels);
    // In pixels a second, signed as the steps are.
    std::optional<QPointF> atEnd(qint64 timeMs) const;

private:
    struct Step {
        qint64 timeMs;
        QPointF pixels;
    };
    std::deque<Step> m_steps;
};

// How a Flickable follows the wheel and the touchpad. Attached to a Flickable, GridView or ListView:
//
//     GridView { ScrollFeel.enabled: true; ScrollFeel.notch: cellHeight }
//
// A touchpad swipe coasts on, as a flick on a touch screen does. Where the system does this itself (macOS) Qt sends the coasting as wheel events, and where
// the touchpad driver does not (libinput, on Wayland) the program has to. The coasting is the Flickable's own flick, slowing by its flickDeceleration; a click or the
// next swipe stops it.
//
// A notch of a mouse wheel goes a set distance, in a short glide. Notches that come faster add up,
// with no greatest speed: Qt's own way goes 72 pixels, a part of a thumbnail, and turning faster
// soon gains nothing. Only whole notches count: smaller steps, as Windows' touchpads send, are
// left to Qt.
class ScrollFeel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Attached to a Flickable")
    QML_ATTACHED(ScrollFeel)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    // How far a notch goes, in pixels, with the system set to its usual three lines a notch; more
    // or less in proportion when it is set to others, and never past what is in view.
    Q_PROPERTY(double notch READ notch WRITE setNotch NOTIFY notchChanged)

public:
    // The flick starts this much faster than the swipe ended, as the swipe alone, tried on a
    // touchpad, coasted too short a way, and up to the greatest speed, in pixels a second. The
    // Flickable's own greatest, 2500 by default, is for a touch screen, and a quick swipe on a
    // touchpad passes it at once.
    static constexpr double kSpeedUp = 1.5;
    static constexpr double kGreatestSpeed = 8000;
    static constexpr double kNotch = 120;
    static constexpr int kGlideMs = 150;

    explicit ScrollFeel(QObject* flickable);

    static ScrollFeel* qmlAttachedProperties(QObject* object);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    double notch() const { return m_notch; }
    void setNotch(double pixels);

signals:
    void enabledChanged();
    void notchChanged();
    // The wheel moved the view, which gives no movementStarted, as that is for the Flickable's own.
    void wheeled();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // The place a glide along one axis goes to, and where it last put the view.
    struct Glide {
        const char* position;
        QVariantAnimation animation;
        double last = 0;
    };

    void onSwipe(const QWheelEvent& event);
    bool onNotches(const QWheelEvent& event);
    bool glide(Glide& glide, int angle, double least, double most, double inView);
    void stopGliding();

    QObject* m_flickable;
    double m_notch = kNotch;
    Glide m_across{.position = "contentX", .animation = {}};
    Glide m_down{.position = "contentY", .animation = {}};
    bool m_enabled = false;
    bool m_swiping = false;
    // Set once the system is seen coasting by itself, after which this stays out of its way.
    bool m_systemCoasts = false;
    SwipeSpeed m_speed;
};

}  // namespace iv
