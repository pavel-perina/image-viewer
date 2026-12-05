#include "kit/controls/touchpad_inertia.h"

#include <QMetaObject>
#include <QPointer>
#include <QWheelEvent>

#include <cmath>

namespace iv {

void SwipeSpeed::add(qint64 timeMs, QPointF pixels) {
    m_steps.push_back({timeMs, pixels});
    // Kept a little longer than measured, for the step that opens the measured part.
    while (m_steps.size() > 2 && m_steps[1].timeMs <= timeMs - kWindowMs) {
        m_steps.pop_front();
    }
}

std::optional<QPointF> SwipeSpeed::atEnd(qint64 timeMs) const {
    if (m_steps.size() < 2 || timeMs - m_steps.back().timeMs > kStillMs) {
        return std::nullopt;
    }
    // Each step is the distance since the one before, so the first step measured only marks
    // where the time starts.
    const qint64 last = m_steps.back().timeMs;
    std::size_t first = 0;
    while (first + 2 < m_steps.size() && m_steps[first + 1].timeMs <= last - kWindowMs) {
        ++first;
    }
    if (last - m_steps[first].timeMs <= 0) {
        return std::nullopt;
    }
    // Positions from where the measured part starts, at times in seconds before the last step,
    // fitted by least squares with p = a + b t + c t², whose slope at the last step is b. Two
    // positions give a line instead.
    double sums[5] = {};  // of t^0 .. t^4
    QPointF moments[3];   // of p t^0 .. p t^2
    QPointF position;
    for (std::size_t i = first; i < m_steps.size(); ++i) {
        if (i > first) {
            position += m_steps[i].pixels;
        }
        const double t = static_cast<double>(m_steps[i].timeMs - last) / 1000.0;
        double power = 1;
        for (int k = 0; k < 5; ++k, power *= t) {
            sums[k] += power;
            if (k < 3) {
                moments[k] += position * power;
            }
        }
    }
    QPointF speed;
    const double det = sums[0] * (sums[2] * sums[4] - sums[3] * sums[3]) - sums[1] * (sums[1] * sums[4] - sums[2] * sums[3])
                       + sums[2] * (sums[1] * sums[3] - sums[2] * sums[2]);
    if (m_steps.size() - first >= 3 && std::abs(det) > 1e-18) {
        // b by Cramer's rule, the moments taking the place of the second column.
        const auto slope = [&](double m0, double m1, double m2) {
            return (sums[0] * (m1 * sums[4] - sums[3] * m2) - m0 * (sums[1] * sums[4] - sums[2] * sums[3])
                    + sums[2] * (sums[1] * m2 - m1 * sums[2])) / det;
        };
        speed = QPointF(slope(moments[0].x(), moments[1].x(), moments[2].x()), slope(moments[0].y(), moments[1].y(), moments[2].y()));
    } else {
        speed = position / (static_cast<double>(last - m_steps[first].timeMs) / 1000.0);
    }
    if (std::hypot(speed.x(), speed.y()) < kLeastSpeed) {
        return std::nullopt;
    }
    return speed;
}

TouchpadInertia::TouchpadInertia(QObject* flickable) : QObject(flickable), m_flickable(flickable) {}

TouchpadInertia* TouchpadInertia::qmlAttachedProperties(QObject* object) { return new TouchpadInertia(object); }

void TouchpadInertia::setEnabled(bool enabled) {
    if (enabled == m_enabled) {
        return;
    }
    m_enabled = enabled;
    if (enabled) {
        m_flickable->installEventFilter(this);
    } else {
        m_flickable->removeEventFilter(this);
    }
    emit enabledChanged();
}

bool TouchpadInertia::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_flickable && event->type() == QEvent::Wheel) {
        onWheel(*static_cast<QWheelEvent*>(event));
    }
    return false;  // the Flickable scrolls as ever; this only adds the coasting after
}

void TouchpadInertia::onWheel(const QWheelEvent& event) {
    if (m_systemCoasts) {
        return;
    }
    switch (event.phase()) {
    case Qt::ScrollBegin:
        // Fingers back on the pad stop what still coasts, as a touch on a screen would.
        QMetaObject::invokeMethod(m_flickable, "cancelFlick");
        m_swiping = true;
        m_speed.start();
        m_speed.add(static_cast<qint64>(event.timestamp()), event.pixelDelta());
        break;
    case Qt::ScrollUpdate:
        if (m_swiping) {
            m_speed.add(static_cast<qint64>(event.timestamp()), event.pixelDelta());
        }
        break;
    case Qt::ScrollEnd: {
        if (!m_swiping) {
            break;
        }
        m_swiping = false;
        const std::optional<QPointF> speed = m_speed.atEnd(static_cast<qint64>(event.timestamp()));
        if (!speed || !m_flickable->property("interactive").toBool()) {
            break;
        }
        // After the Flickable has taken the end of the swipe, which would otherwise stop the flick
        // as the end of a movement.
        QPointer<QObject> flickable = m_flickable;
        QPointF velocity = *speed * kSpeedUp;
        if (const double length = std::hypot(velocity.x(), velocity.y()); length > kGreatestSpeed) {
            velocity *= kGreatestSpeed / length;
        }
        QMetaObject::invokeMethod(
            m_flickable,
            [flickable, velocity] {
                if (!flickable) {
                    return;
                }
                // The Flickable holds a flick to its own greatest speed; this one is used for this
                // flick alone, leaving flicks on a touch screen as they were.
                const QVariant greatest = flickable->property("maximumFlickVelocity");
                flickable->setProperty("maximumFlickVelocity", kGreatestSpeed);
                QMetaObject::invokeMethod(flickable, "flick", Q_ARG(qreal, velocity.x()), Q_ARG(qreal, velocity.y()));
                flickable->setProperty("maximumFlickVelocity", greatest);
            },
            Qt::QueuedConnection);
        break;
    }
    case Qt::ScrollMomentum:
        // The system coasts itself, from the first swipe on: the flick that swipe started gives
        // way to it.
        QMetaObject::invokeMethod(m_flickable, "cancelFlick");
        m_systemCoasts = true;
        m_swiping = false;
        break;
    case Qt::NoScrollPhase:
        break;
    }
}

}  // namespace iv
