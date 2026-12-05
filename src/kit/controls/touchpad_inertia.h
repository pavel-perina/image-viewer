#pragma once

#include <QObject>
#include <QPointF>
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

// Lets a Flickable coast on after a touchpad swipe, as it does after a flick on a touch screen.
// Where the system does this itself (macOS) Qt sends the coasting as wheel events, and where
// the touchpad driver does not (libinput, on Wayland) the program has to. A mouse wheel, and a
// touchpad that sends no phases, are left as they were. Attached to a Flickable, GridView or
// ListView:
//
//     GridView { TouchpadInertia.enabled: true }
//
// The coasting is the Flickable's own flick, slowing by its flickDeceleration; a click or the
// next swipe stops it.
class TouchpadInertia : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Attached to a Flickable")
    QML_ATTACHED(TouchpadInertia)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

public:
    // The flick starts this much faster than the swipe ended, as the swipe alone, tried on a
    // touchpad, coasted too short a way, and up to the greatest speed, in pixels a second. The
    // Flickable's own greatest, 2500 by default, is for a touch screen, and a quick swipe on a
    // touchpad passes it at once.
    static constexpr double kSpeedUp = 1.5;
    static constexpr double kGreatestSpeed = 8000;

    explicit TouchpadInertia(QObject* flickable);

    static TouchpadInertia* qmlAttachedProperties(QObject* object);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

signals:
    void enabledChanged();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onWheel(const QWheelEvent& event);

    QObject* m_flickable;
    bool m_enabled = false;
    bool m_swiping = false;
    // Set once the system is seen coasting by itself, after which this stays out of its way.
    bool m_systemCoasts = false;
    SwipeSpeed m_speed;
};

}  // namespace iv
