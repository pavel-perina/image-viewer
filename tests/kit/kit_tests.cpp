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
#include <QQuickWindow>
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

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
