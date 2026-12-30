// The mouse wheel's notches, and coasting after a touchpad swipe: how fast the swipe went from the steps the touchpad sent,
// and a Flickable that coasts on with ScrollFeel, as one does after a flick on a screen.
// The swipes are made up, as Qt delivers them from libinput on Wayland: a begin, steps in
// pixels at steady times, and an end with no distance.

#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqml.h>
#include <QStyleHints>
#include <QThread>
#include <QWheelEvent>

#include <cmath>
#include <functional>
#include <memory>

#include "kit/controls/scroll_feel.h"

using iv::SwipeSpeed;

namespace {

bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return true;
}

// Lets events and animations run for a while.
void runFor(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
}

// Two lists, tall and wide, one coasting after a swipe and one not, to compare.
struct ListFixture {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    QQuickItem* coasting = nullptr;
    QQuickItem* plain = nullptr;
    QQuickItem* wide = nullptr;
    ulong time = 1000;

    ListFixture() {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import ImageViewerKit
            Window {
                width: 600; height: 300; visible: true
                property alias coasting: coasting
                property alias plain: plain
                property alias wide: wide
                ListView {
                    id: coasting
                    x: 0; width: 200; height: 300
                    model: 1000
                    delegate: Rectangle { width: 200; height: 30; color: index % 2 ? "gray" : "white" }
                    ScrollFeel.enabled: true
                }
                ListView {
                    id: plain
                    x: 200; width: 200; height: 300
                    model: 1000
                    delegate: Rectangle { width: 200; height: 30; color: index % 2 ? "gray" : "white" }
                }
                ListView {
                    id: wide
                    x: 400; width: 200; height: 300
                    orientation: ListView.Horizontal
                    model: 1000
                    delegate: Rectangle { width: 30; height: 300; color: index % 2 ? "gray" : "white" }
                    ScrollFeel.enabled: true
                }
            }
        )", QUrl());
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        if (window) {
            coasting = root->property("coasting").value<QQuickItem*>();
            plain = root->property("plain").value<QQuickItem*>();
            wide = root->property("wide").value<QQuickItem*>();
        }
    }

    // A view that jumps leaves its old rows to be deleted by the event loop, which has stopped by the
    // time the test ends; LeakSanitizer counted them as leaked.
    ~ListFixture() {
        root.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void send(QQuickItem* over, Qt::ScrollPhase phase, QPointF pixels, QPoint angle = {}) {
        const QPointF at = over->mapToScene(QPointF(over->width() / 2, over->height() / 2));
        // A touchpad's steps come from the system, which Qt on Wayland says, and a wheel's do not.
        const Qt::MouseEventSource source = phase == Qt::NoScrollPhase ? Qt::MouseEventNotSynthesized : Qt::MouseEventSynthesizedBySystem;
        QWheelEvent event(at, window->mapToGlobal(at), pixels.toPoint(), angle, Qt::NoButton, Qt::NoModifier, phase, false, source);
        event.setTimestamp(time);
        QCoreApplication::sendEvent(window, &event);
    }

    // A swipe of `steps` steps of `pixels` each, 10 ms apart, and the end `standMs` after the last.
    void swipe(QQuickItem* over, QPointF pixels, int steps, int standMs = 10) {
        send(over, Qt::ScrollBegin, {});
        for (int i = 0; i < steps; ++i) {
            time += 10;
            send(over, Qt::ScrollUpdate, pixels, (pixels * 8 / 15).toPoint());
            QCoreApplication::processEvents();
        }
        time += standMs;
        send(over, Qt::ScrollEnd, {});
    }

    static double position(QQuickItem* view) { return view->property("contentY").toDouble() + view->property("contentX").toDouble(); }
    static bool moving(QQuickItem* view) { return view->property("moving").toBool(); }
};

}  // namespace

// Why: the speed is what the view coasts at, so a steady swipe must give its own speed back.
// Input: 10 pixels every 10 ms, up and to the left. Source of truth: the arithmetic, 1000 px/s.
TEST(SwipeSpeed, ASteadySwipeGivesItsSpeed) {
    SwipeSpeed speed;
    speed.start();
    for (qint64 t = 0; t <= 300; t += 10) speed.add(t, QPointF(-5, -10));
    const std::optional<QPointF> atEnd = speed.atEnd(305);
    ASSERT_TRUE(atEnd.has_value());
    EXPECT_NEAR(atEnd->x(), -500, 1);
    EXPECT_NEAR(atEnd->y(), -1000, 1);
}

// Why: a short, quick swipe is still speeding up when the fingers leave, and should coast
// from the speed it reached, as in a browser, not from its average. Input: steps of 2, 4, ...
// 10 pixels, 10 ms apart. Source of truth: the positions k(k+1) pixels at k × 10 ms, whose
// slope at the last step, k = 5, is 11 pixels in 10 ms; their average is 600 px/s.
TEST(SwipeSpeed, AShortSwipeGivesTheSpeedItReached) {
    SwipeSpeed speed;
    speed.start();
    speed.add(0, QPointF());
    for (int k = 1; k <= 5; ++k) speed.add(k * 10, QPointF(0, 2 * k));
    const std::optional<QPointF> atEnd = speed.atEnd(55);
    ASSERT_TRUE(atEnd.has_value());
    EXPECT_NEAR(atEnd->y(), 1100, 1);
}

// Why: a swipe that slows to a stop before the fingers leave was meant to place the view
// there, and the speed counts only its end. Input: fast steps, then slow ones for the last
// 100 ms. Source of truth: the slow steps' speed, 100 px/s, below the least that coasts.
TEST(SwipeSpeed, OnlyTheEndOfTheSwipeCounts) {
    SwipeSpeed speed;
    speed.start();
    qint64 t = 0;
    for (; t <= 200; t += 10) speed.add(t, QPointF(0, 30));
    for (; t <= 300; t += 10) speed.add(t, QPointF(0, 1));
    EXPECT_FALSE(speed.atEnd(300).has_value());
}

// Why: fingers that stop and then lift mean "here", however fast they went before.
// Input: a fast swipe, the end 80 ms after the last step. Source of truth: kStillMs.
TEST(SwipeSpeed, FingersThatStoodStillDoNotCoast) {
    SwipeSpeed speed;
    speed.start();
    for (qint64 t = 0; t <= 200; t += 10) speed.add(t, QPointF(0, 30));
    EXPECT_FALSE(speed.atEnd(280).has_value());
    EXPECT_TRUE(speed.atEnd(220).has_value());
}

// Why: the point of it. A quick swipe leaves the list moving on in the same direction, faster
// than the swipe ended, and the list without ScrollFeel stops where the fingers left it. Input: the same swipe over
// both lists. Source of truth: their positions at the end of the swipe and after.
TEST(ScrollFeel, AQuickSwipeCoastsOn) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    for (QQuickItem* view : {fixture.coasting, fixture.plain}) {
        const double greatest = view->property("maximumFlickVelocity").toDouble();
        fixture.swipe(view, QPointF(0, -20), 20);
        const double atEnd = ListFixture::position(view);
        EXPECT_GT(atEnd, 0) << "the swipe itself scrolls down";
        runFor(100);
        const double after = ListFixture::position(view);
        if (view == fixture.coasting) {
            EXPECT_GT(after, atEnd + 50) << "coasts on down";
            EXPECT_EQ(view->property("maximumFlickVelocity").toDouble(), greatest) << "as the Flickable had it";
            ASSERT_TRUE(waitUntil([&] { return !ListFixture::moving(view); })) << "and comes to rest";
            // Slowing evenly from v, a flick goes v²/2d. The swipe ended at 2000 px/s, which
            // alone would coast 1333 px; sped up half as much again, 3000 px.
            const double deceleration = view->property("flickDeceleration").toDouble();
            const double expected = std::pow(2000 * iv::ScrollFeel::kSpeedUp, 2) / (2 * deceleration);
            EXPECT_NEAR(ListFixture::position(view) - atEnd, expected, expected * 0.15);
        } else {
            EXPECT_EQ(after, atEnd);
        }
    }
}

// Why: a list that scrolls only sideways coasts sideways, from a sideways swipe.
// Input: a swipe to the left over the wide list. Source of truth: its contentX.
TEST(ScrollFeel, ASidewaysListCoastsSideways) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    fixture.swipe(fixture.wide, QPointF(-20, 0), 20);
    const double atEnd = fixture.wide->property("contentX").toDouble();
    EXPECT_GT(atEnd, 0);
    runFor(100);
    EXPECT_GT(fixture.wide->property("contentX").toDouble(), atEnd + 50);
}

// Why: placing a view slowly, or holding the fingers before lifting them, must leave it where it
// was put. Input: a slow swipe, and a quick one ending after the fingers stood. Source of truth:
// the position at the end of each swipe.
TEST(ScrollFeel, ASlowOrHeldSwipeStaysWhereItWasLeft) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    fixture.swipe(fixture.coasting, QPointF(0, -1), 30);
    double atEnd = ListFixture::position(fixture.coasting);
    runFor(100);
    EXPECT_EQ(ListFixture::position(fixture.coasting), atEnd);
    fixture.swipe(fixture.coasting, QPointF(0, -20), 20, 120);
    atEnd = ListFixture::position(fixture.coasting);
    runFor(100);
    EXPECT_EQ(ListFixture::position(fixture.coasting), atEnd);
}

// Why: fingers put back on the pad take the list from where it coasted to, as a touch on a
// screen stops a flick. Input: a quick swipe, then the next one beginning. Source of truth:
// the list's moving, and its position staying put after the begin.
TEST(ScrollFeel, TheNextSwipeStopsTheCoasting) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    fixture.swipe(fixture.coasting, QPointF(0, -20), 20);
    runFor(50);
    ASSERT_TRUE(ListFixture::moving(fixture.coasting));
    fixture.time += 50;
    fixture.send(fixture.coasting, Qt::ScrollBegin, {});
    QCoreApplication::processEvents();
    const double stopped = ListFixture::position(fixture.coasting);
    runFor(100);
    EXPECT_EQ(ListFixture::position(fixture.coasting), stopped);
}

// Why: Qt's notch went a part of a thumbnail, and turning faster soon gained nothing. Input: a
// notch, then five in quick succession, then one back while the view still glides, over a list of
// plain rows. Truth: the arithmetic, with a notch of 120 pixels at the usual three lines, and the
// system's setting of six for twice that.
TEST(ScrollFeel, ANotchGoesASetDistanceAndNotchesAddUp) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    const int lines = QGuiApplication::styleHints()->wheelScrollLines();
    const auto turn = [&](int angle) {
        fixture.time += 10;
        fixture.send(fixture.coasting, Qt::NoScrollPhase, {}, QPoint(0, angle));
    };
    const auto rest = [&] {
        runFor(iv::ScrollFeel::kGlideMs + 150);
        return ListFixture::position(fixture.coasting);
    };
    QGuiApplication::styleHints()->setWheelScrollLines(3);
    turn(-120);
    EXPECT_EQ(rest(), 120);
    for (int i = 0; i < 5; ++i) {
        turn(-120);
    }
    EXPECT_EQ(rest(), 720);
    turn(-120);
    turn(120);
    EXPECT_LT(rest(), 720) << "turning back does not wait for the way forward";
    fixture.coasting->setProperty("contentY", 0);
    QGuiApplication::styleHints()->setWheelScrollLines(6);
    turn(-120);
    EXPECT_EQ(rest(), 240);
    turn(120 * 50);
    EXPECT_EQ(rest(), 0) << "no further than the start";
    QGuiApplication::styleHints()->setWheelScrollLines(lines);
}

// Why: Windows' touchpads send wheel steps without phases, small ones, which felt right as they
// were. Input: the same small steps over a list with ScrollFeel and one without. Source of truth:
// the plain list.
TEST(ScrollFeel, StepsSmallerThanANotchScrollAsBefore) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    for (QQuickItem* view : {fixture.coasting, fixture.plain}) {
        for (int i = 0; i < 3; ++i) {
            fixture.time += 30;
            fixture.send(view, Qt::NoScrollPhase, {}, QPoint(0, -40));
        }
    }
    ASSERT_TRUE(waitUntil([&] { return !ListFixture::moving(fixture.coasting) && !ListFixture::moving(fixture.plain); }));
    EXPECT_GT(ListFixture::position(fixture.plain), 0);
    EXPECT_EQ(ListFixture::position(fixture.coasting), ListFixture::position(fixture.plain));
}

// Why: a key or the scroll bar used while the view glides must have its way. Input: a notch, and the
// view placed elsewhere before the glide ends. Truth: it stays where it was placed.
TEST(ScrollFeel, WhatElseMovesTheViewEndsTheGlide) {
    ListFixture fixture;
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return fixture.window->isExposed(); }));
    fixture.send(fixture.coasting, Qt::NoScrollPhase, {}, QPoint(0, -120));
    fixture.coasting->setProperty("contentY", 3000);
    runFor(iv::ScrollFeel::kGlideMs + 100);
    EXPECT_EQ(ListFixture::position(fixture.coasting), 3000);
}

// Why: settings pages and tool panels scroll in AppScrollArea, which coasts like the lists.
// Source of truth: the attached object on a bare AppScrollArea.
TEST(ScrollFeel, TheKitsScrollAreaCoasts) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import ImageViewerKit\nAppScrollArea { width: 100; height: 100 }", QUrl());
    std::unique_ptr<QObject> area(component.create());
    ASSERT_NE(area, nullptr) << component.errorString().toStdString();
    auto* inertia = qobject_cast<iv::ScrollFeel*>(qmlAttachedPropertiesObject<iv::ScrollFeel>(area.get(), false));
    ASSERT_NE(inertia, nullptr);
    EXPECT_TRUE(inertia->enabled());
}
