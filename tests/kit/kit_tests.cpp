// The kit on its own: a program that links iv_kit and not iv_ui, as another program using the
// kit would. The program's own tests link both, so they would not see a part of the kit that
// still needs something of iv_ui (a type, a resource, a library) to work.

#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTest>
#include <QThread>
#include <QtQml/QQmlExtensionPlugin>

#include <functional>
#include <memory>

Q_IMPORT_QML_PLUGIN(ImageViewerKitPlugin)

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

}  // namespace

// Why: the kit is meant for other programs, so its controls must load with nothing but the
// kit: no missing type, no QML warning, and the icons, which are the kit's resources, drawn.
// Input: a window with a few of the kit's controls, an icon among them. Source of truth: the
// engine's warnings, and the icon's pixels, some of which must not be the window's colour.
TEST(Kit, ItsControlsLoadAndDrawWithoutTheProgram) {
    QQmlEngine engine;
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError>& list) {
        for (const QQmlError& warning : list) warnings << warning.toString();
    });
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewerKit
        ApplicationWindow {
            width: 400; height: 300; visible: true
            color: Theme.window
            property alias icon: icon
            Column {
                SliderRow { label: "Amount"; width: 300 }
                GradientSlider { label: "Hue"; width: 300; stops: ["#000000", "#ffffff"] }
                IconButton { id: icon; iconName: "zoom-in" }
                SliderRow { label: "Warm"; width: 300; stops: [{colour: "blue", outside: false}, {colour: "orange", outside: false}] }
                SearchCombo { width: 200; model: ["one", "two"] }
            }
            AppDialog { title: "Kit" }
            ColorField {}
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr) << component.errorString().toStdString();
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* icon = root->property("icon").value<QQuickItem*>();
    ASSERT_NE(icon, nullptr);
    const QImage picture = window->grabWindow();
    const QRect area = icon->mapRectToScene(QRectF(0, 0, icon->width(), icon->height())).toRect().intersected(picture.rect());
    ASSERT_FALSE(area.isEmpty());
    const QColor background = picture.pixelColor(area.topLeft());
    int inked = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            if (picture.pixelColor(x, y) != background) ++inked;
        }
    }
    EXPECT_GT(inked, 10) << "the icon drew nothing: is it in the kit's resources?";
    EXPECT_TRUE(warnings.isEmpty()) << warnings.join(u'\n').toStdString();
}

// Why: a notice has to be seen and then go by itself, unless it is being read. Input: a notice
// shown as a warning in a window of the kit alone. Truth: its frame takes the warning colour;
// it stays while the mouse is over it past its time, goes once the mouse leaves and the time runs
// out, and goes at once when clicked.
TEST(Kit, ANoticeGoesByItselfUnlessTheMouseIsOverIt) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewerKit
        ApplicationWindow {
            width: 400; height: 200; visible: true
            color: Theme.window
            property alias notice: notice
            readonly property color warning: Theme.warning
            Notice { id: notice; x: 20; y: 20 }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr);
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* notice = root->property("notice").value<QQuickItem*>();
    ASSERT_NE(notice, nullptr);
    EXPECT_FALSE(notice->isVisible()) << "nothing to say";

    QMetaObject::invokeMethod(notice, "show", Q_ARG(QVariant, QStringLiteral("warning")), Q_ARG(QVariant, QStringLiteral("Careful")));
    EXPECT_TRUE(notice->isVisible());
    EXPECT_EQ(notice->property("kindColor").value<QColor>(), root->property("warning").value<QColor>());
    EXPECT_GE(notice->property("duration").toInt(), 6000) << "long enough to read";

    // A short time stands in for the reading time.
    notice->setProperty("duration", 200);
    const QPoint inside = notice->mapToScene(QPointF(notice->width() / 2, notice->height() / 2)).toPoint();
    QTest::mouseMove(window, inside);
    ASSERT_TRUE(waitUntil([&] { return notice->property("hovered").toBool(); }));
    EXPECT_FALSE(waitUntil([&] { return !notice->isVisible(); }, 600)) << "stays while the mouse is over it";
    QTest::mouseMove(window, QPoint(390, 190));
    EXPECT_TRUE(waitUntil([&] { return !notice->isVisible(); }, 2000)) << "goes once the mouse has left";

    QMetaObject::invokeMethod(notice, "show", Q_ARG(QVariant, QStringLiteral("error")), Q_ARG(QVariant, QStringLiteral("Wrong")));
    notice->setProperty("duration", 60000);
    ASSERT_TRUE(notice->isVisible());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, inside);
    EXPECT_TRUE(waitUntil([&] { return !notice->isVisible(); }, 1000)) << "goes when clicked";
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    // The kit's controls draw parts of their own, which the native styles, the default on Windows,
    // do not take. Fusion is what the program's style falls back to.
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

// Why: a size is typed or picked from a list of usual ones, and what is typed must be taken as it
// is; Qt's editable ComboBox would complete 160 to 1600. Input: keys pressed in a NumberCombo of 600,
// 1600 and 1920 that starts at 1600: a number that begins another, none, one too large, and Down to the
// list. Truth: the value after each, and the signals.
TEST(Kit, ANumberTypedBesideAListIsTakenExactly) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewerKit
        ApplicationWindow {
            width: 300; height: 300; visible: true
            property alias box: box
            property int kept: 1600
            property int changes: 0
            NumberCombo {
                id: box
                objectName: "size"
                to: 5000
                choices: [600, 1600, 1920]
                value: kept
                onModified: (value) => { kept = value; ++changes }
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isActive(); }));
    auto* box = root->property("box").value<QQuickItem*>();
    auto* field = box->property("contentItem").value<QQuickItem*>();
    ASSERT_NE(field, nullptr);
    const auto type = [&](const QByteArray& text) {
        field->forceActiveFocus();
        QMetaObject::invokeMethod(field, "selectAll");
        QTest::keyClick(window, Qt::Key_Delete);
        for (const char key : text) QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Return);
        return root->property("kept").toInt();
    };
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("1600"));
    EXPECT_EQ(type("160"), 160);
    EXPECT_EQ(type(""), 160) << "nothing typed changes nothing";
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("160"));
    EXPECT_EQ(type("99999"), 5000);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("5000"));
    EXPECT_EQ(type("600"), 600);
    EXPECT_EQ(root->property("changes").toInt(), 3);

    auto* popup = box->property("popup").value<QObject*>();
    QTest::keyClick(window, Qt::Key_Down);
    ASSERT_TRUE(waitUntil([&] { return popup->property("opened").toBool(); }));
    QTest::keyClick(window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !popup->property("visible").toBool(); }));
    EXPECT_EQ(root->property("kept").toInt(), 600) << "Escape leaves it";
    QTest::keyClick(window, Qt::Key_Down);
    ASSERT_TRUE(waitUntil([&] { return popup->property("opened").toBool(); }));
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(waitUntil([&] { return !popup->property("visible").toBool(); }));
    EXPECT_EQ(root->property("kept").toInt(), 1600);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("1600"));
}
