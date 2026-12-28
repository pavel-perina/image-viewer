#include "ui_test_support.h"
#include <QScopeGuard>
#include "ui/settings/preferences.h"
#include "ui/window/app_info.h"
#include "ui/window/display_output.h"
#include "ui/viewer/compare_set.h"
#include "ui/settings/retired_settings.h"
#include "kit/look/theme_palette.h"
#include "kit/search/command_list.h"
#include "kit/controls/scroll_feel.h"
#include "url_catcher.h"

// Why: the panels' slide animated their x, so a resize animated it too: a hidden panel, kept
// just past the right edge, trailed the edge into view while the window grew, and a shown one
// lagged behind it. Input: the viewer page with animation on, Crop open, the window made wider
// and then narrower. Truth: right after each resize, before any animation could end, Crop's
// panel ends at the right edge and every hidden panel is out of view.
TEST(ViewerPage, PanelsKeepToTheEdgeWhileTheWindowIsResized) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.jpg"));
    writeJpeg(path);
    BrowseContext context;
    QQuickView view;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const QQmlError& warning : warnings) {
            ADD_FAILURE() << warning.toString().toStdString();
        }
    });
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                               {QStringLiteral("active"), true},
                               {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 500);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QQuickItem* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    page->setProperty("panelAnimated", true);
    context.openPath(path);
    auto* image = page->property("view").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));
    QMetaObject::invokeMethod(page, "startCrop");
    auto* crop = page->findChild<QQuickItem*>(QStringLiteral("cropPanel"));
    ASSERT_NE(crop, nullptr);
    ASSERT_TRUE(waitUntil([&] { return crop->x() + crop->width() == page->width(); }));

    for (const int width : {1400, 700}) {
        SCOPED_TRACE(width);
        view.resize(width, 500);
        ASSERT_TRUE(waitUntil([&] { return page->width() == width; }));
        QCoreApplication::processEvents();
        EXPECT_EQ(crop->x() + crop->width(), width);
        for (const char* name : {"annotatePanel", "straightenPanel", "adjustPanel", "probePanel"}) {
            auto* panel = page->findChild<QQuickItem*>(QLatin1String(name));
            ASSERT_NE(panel, nullptr) << name;
            EXPECT_TRUE(!panel->isVisible() || panel->x() >= width) << name << " at " << panel->x();
        }
    }
}

TEST(ViewerPage, HandlesShowThePartInViewWhileItMovesAndLeaveTheMouseToTheImage) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("big.jpg"));
    JpegOptions options;
    options.width = 4000;
    options.height = 2000;
    writeJpeg(path, options);
    BrowseContext context;
    QQuickView view;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const QQmlError& warning : warnings) {
            ADD_FAILURE() << warning.toString().toStdString();
        }
    });
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                               {QStringLiteral("active"), true},
                               {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(1000, 500);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    ASSERT_NE(view.rootObject(), nullptr);
    view.rootObject()->setProperty("panelAnimated", false);
    context.openPath(path);
    auto* image = view.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(image, nullptr);
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->width() == 1000; }));
    auto* horizontal = view.rootObject()->findChild<QQuickItem*>(QStringLiteral("horizontalHandle"));
    auto* vertical = view.rootObject()->findChild<QQuickItem*>(QStringLiteral("verticalHandle"));
    ASSERT_NE(horizontal, nullptr);
    ASSERT_NE(vertical, nullptr);

    auto* bars = view.rootObject()->findChild<QQuickItem*>(QStringLiteral("imageScrollBars"));
    ASSERT_NE(bars, nullptr);
    const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, view.mapToGlobal(at), button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &event);
        QCoreApplication::processEvents();
    };
    const auto drag = [&](QPointF from, QPointF by) {
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int step = 1; step <= 4; ++step) {
            send(QEvent::MouseMove, from + by * step / 4, Qt::NoButton, Qt::LeftButton);
        }
        send(QEvent::MouseButtonRelease, from + by, Qt::LeftButton, Qt::NoButton);
    };

    EXPECT_FALSE(horizontal->isVisible()) << "all of it fits";
    EXPECT_FALSE(vertical->isVisible());

    image->actualSize();
    ASSERT_TRUE(horizontal->isVisible());
    ASSERT_TRUE(vertical->isVisible());
    // The tracks leave a margin at each end and the corner where the handles would meet.
    constexpr double kAcross = 1000 - 2 * 2 - 10;
    constexpr double kDown = 500 - 2 * 2 - 10;
    EXPECT_DOUBLE_EQ(horizontal->width(), 0.25 * kAcross);
    EXPECT_DOUBLE_EQ(vertical->height(), 0.25 * kDown);

    // A press on a handle's strip drags the image like anywhere else.
    const QRectF before = image->visibleArea();
    const QPointF onHandle = horizontal->mapToScene(QPointF(horizontal->width() / 2, horizontal->height() / 2));
    drag(onHandle, QPointF(-200, -100));
    const QRectF after = image->visibleArea();
    EXPECT_DOUBLE_EQ(after.x(), before.x() + 200.0 / 4000);
    EXPECT_DOUBLE_EQ(after.y(), before.y() + 100.0 / 2000);
    EXPECT_DOUBLE_EQ(horizontal->x(), 2 + after.x() * kAcross);
    EXPECT_DOUBLE_EQ(vertical->y(), 2 + after.y() * kDown);

    // Seen as it moved, and gone about half a second after it stopped.
    EXPECT_EQ(bars->opacity(), 1);
    QElapsedTimer sinceStop;
    sinceStop.start();
    EXPECT_TRUE(waitUntil([&] { return bars->opacity() == 0; }, 3000));
    EXPECT_GE(sinceStop.elapsed(), 300);
    EXPECT_LE(sinceStop.elapsed(), 1000);
    const double zoomBefore = image->zoom();
    const QPointF middle(500, 250);
    QWheelEvent wheel(middle, view.mapToGlobal(middle), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&view, &wheel);
    EXPECT_GT(image->zoom(), zoomBefore);
    EXPECT_EQ(bars->opacity(), 1) << "zooming shows them again at once";

    // A tiny part of the image still gives a visible handle, which reaches the end of its track.
    while (image->visibleArea().width() * kAcross > 32 && image->zoom() < 32) {
        image->zoomIn();
    }
    ASSERT_LT(image->visibleArea().width() * kAcross, 32);
    EXPECT_DOUBLE_EQ(horizontal->width(), 32);
    drag(onHandle, QPointF(-100000, 0));
    EXPECT_DOUBLE_EQ(image->visibleArea().right(), 1);
    EXPECT_DOUBLE_EQ(horizontal->x() + horizontal->width(), 2 + kAcross);

    image->fitToView();
    EXPECT_FALSE(horizontal->isVisible()) << "fitted again";
    EXPECT_FALSE(vertical->isVisible());
}

TEST(ViewerPage, PanelTakesRoomFromTheImageExceptAtFullScreen) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.jpg"));
    writeJpeg(path);
    BrowseContext context;
    QQuickView view;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const QQmlError& warning : warnings) {
            ADD_FAILURE() << warning.toString().toStdString();
        }
    });
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                               {QStringLiteral("active"), true},
                               {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(1000, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* const page = view.rootObject();
    ASSERT_NE(page, nullptr);
    page->setProperty("panelAnimated", false);
    const auto* image = page->property("view").value<ImageView*>();
    ASSERT_NE(image, nullptr);

    page->setProperty("panelPinned", false);
    EXPECT_TRUE(waitUntil([&] { return image->width() == 1000; }));

    page->setProperty("panelPinned", true);
    EXPECT_TRUE(waitUntil([&] { return image->width() < 1000; }));
    const qreal withPanel = image->width();
    EXPECT_GT(withPanel, 500);

    // At +25 the panel and surround are the same grey. Only the first pixel
    // inside the panel should use the toolbar divider colour, even in full screen.
    auto* palette = iv::ThemePalette::instance();
    const auto restore = qScopeGuard([palette] { palette->clearPreview(); });
    palette->preview({.interfaceBrightness = 25});
    const auto divider = palette->colours().value(QStringLiteral("dark")).value<QColor>();
    const auto checkDivider = [&] {
        SCOPED_TRACE(page->property("fullScreen").toBool() ? "full screen" : "windowed");
        ASSERT_TRUE(waitUntil([&] { return view.isExposed() && page->property("panelShown").toBool(); }));
        const auto frame = view.grabWindow();
        const int edge = qRound(withPanel * frame.devicePixelRatio());
        const int inside = qRound((withPanel + 1) * frame.devicePixelRatio());
        const int y = frame.height() / 2;
        EXPECT_EQ(frame.pixelColor(edge, y), divider);
        EXPECT_NE(frame.pixelColor(edge - 1, y), divider);
        EXPECT_NE(frame.pixelColor(inside, y), divider);
    };
    checkDivider();

    // At full screen the panel goes over the image, shown or not.
    page->setProperty("fullScreen", true);
    EXPECT_TRUE(waitUntil([&] { return image->width() == 1000; }));
    QTest::mouseMove(&view, QPoint(view.width() - 2, view.height() / 2));
    page->setProperty("panelRevealed", true);
    QCoreApplication::processEvents();
    EXPECT_EQ(image->width(), 1000);
    checkDivider();

    page->setProperty("fullScreen", false);
    EXPECT_TRUE(waitUntil([&] { return image->width() == withPanel; }));
    page->setProperty("panelPinned", false);  // the settings outlive the test
}

// Why: a setting the program has dropped (sharp resampling, now always on) must not linger
// in the file with the value an older version saved. Input: a settings file with a retired
// key and one still in use. The truth: the retired one is gone, the other kept as it was.
TEST(Settings, ThoseNoLongerUsedAreForgottenAndTheOthersKept) {
    const QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("InfoPanel/sharpResampling"), false);
    settings.setValue(QStringLiteral("InfoPanel/panelPinned"), true);
    iv::forgetRetiredSettings(settings);
    EXPECT_FALSE(settings.contains(QStringLiteral("InfoPanel/sharpResampling")));
    EXPECT_TRUE(settings.value(QStringLiteral("InfoPanel/panelPinned")).toBool());
}

TEST(Main, LoadsWithItsFileActionsWithoutWarnings) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    waitUntil([] { return false; }, 200);
    EXPECT_EQ(f.warnings, QStringList());
}

// Why: browser details belong beside their panes, while the viewer still needs them in
// the app status bar. Input: a loaded image switched browser -> viewer -> browser;
// the same details are visible in the app bar only in viewer mode, with a dot between them,
// as without one the zoom and the position read as one number.
TEST(Main, ImageStatusDetailsBelongToTheViewerRatherThanDuplicatingThePreview) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    auto* preview = f.window->property("activeView").value<ImageView*>();
    ASSERT_NE(preview, nullptr);
    ASSERT_TRUE(waitUntil([&] { return preview->status() == ImageView::Status::Ready; }));
    auto* details = qobject_cast<QQuickItem*>(f.find("statusDetails"));
    ASSERT_NE(details, nullptr);
    EXPECT_FALSE(details->isVisible());
    f.window->setProperty("viewing", true);
    ASSERT_TRUE(waitUntil([&] {
        auto* view = f.window->property("activeView").value<ImageView*>();
        return view && view->status() == ImageView::Status::Ready;
    }));
    EXPECT_TRUE(details->isVisible());
    const QString text = details->property("text").toString();
    EXPECT_TRUE(QRegularExpression(QStringLiteral("^\\d+ x \\d+  ·  \\d+%  ·  1 / 1$")).match(text).hasMatch()) << text.toStdString();
    f.window->setProperty("viewing", false);
    EXPECT_FALSE(details->isVisible());
}

// Why: the tool bar's buttons show icons instead of words, so their names and keys must still
// be found, in the tip, and an icon name that is not in the resources would leave a blank
// button. Input: the whole window; the truth is the actions' names and shortcuts, with the
// mnemonic and a menu's "..." left out.
TEST(Main, ToolBarButtonsShowIconsAndNameThemselvesInTheirTips) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    const QList<std::pair<QString, QString>> buttons = {
        {QStringLiteral("modeButton"), QStringLiteral("View")},
        {QStringLiteral("previousButton"), QStringLiteral("Previous")},
        {QStringLiteral("nextButton"), QStringLiteral("Next")},
        {QStringLiteral("previousPageButton"), QStringLiteral("Prev Page")},
        {QStringLiteral("nextPageButton"), QStringLiteral("Next Page")},
        {QStringLiteral("zoomInButton"), QStringLiteral("Zoom In (+)")},
        {QStringLiteral("zoomOutButton"), QStringLiteral("Zoom Out (-)")},
        {QStringLiteral("fitButton"), QStringLiteral("Fit (F)")},
        {QStringLiteral("actualSizeButton"), QStringLiteral("1:1 (1)")},
        {QStringLiteral("autoContrastButton"), QStringLiteral("Auto Contrast")},
        {QStringLiteral("cropButton"), QStringLiteral("Crop (X)")},
        {QStringLiteral("straightenButton"), QStringLiteral("Straighten (S)")},
        {QStringLiteral("rotateAnticlockwiseButton"), QStringLiteral("Rotate 90° Anticlockwise")},
        {QStringLiteral("rotateClockwiseButton"), QStringLiteral("Rotate 90° Clockwise")},
        {QStringLiteral("annotateButton"), QStringLiteral("Annotate (D)")},
        {QStringLiteral("resizeButton"), QStringLiteral("Resize (Ctrl+R)")},
        {QStringLiteral("adjustButton"), QStringLiteral("Adjust Colours (A)")},
        {QStringLiteral("beforeAfterButton"), QStringLiteral("Before and After (B)")},
        {QStringLiteral("originalButton"), QStringLiteral("Original (hold)")},
        {QStringLiteral("probeButton"), QStringLiteral("Probe Colours (P)")},
        {QStringLiteral("fullScreenButton"), QStringLiteral("Full Screen (F11)")},
    };
    for (const auto& [name, tip] : buttons) {
        QObject* button = f.find(name);
        ASSERT_NE(button, nullptr) << name.toStdString();
        EXPECT_EQ(button->property("tip").toString(), tip) << name.toStdString();
        auto* icon = button->property("contentItem").value<QQuickItem*>();
        ASSERT_NE(icon, nullptr) << name.toStdString();
        EXPECT_TRUE(icon->property("valid").toBool()) << name.toStdString();
    }
    EXPECT_EQ(f.warnings, QStringList());

    // Set IV_TOOLBAR_PNG to a file name to have the window saved, to look at the icons.
    if (const QString file = qEnvironmentVariable("IV_TOOLBAR_PNG"); !file.isEmpty()) {
        f.window->grabWindow().save(file);
    }
}

TEST(Main, EditingThePathTurnsOffShortcutsForKeysATextFieldLeaves) {
    MainFixture f(0);
    ASSERT_NE(f.window, nullptr);
    QObject* window = f.window;
    auto* bar = f.find(QStringLiteral("pathBar"));
    ASSERT_NE(bar, nullptr);

    EXPECT_FALSE(window->property("typing").toBool());
    QMetaObject::invokeMethod(bar, "edit");
    EXPECT_TRUE(window->property("typing").toBool());
    bar->setProperty("editing", false);
    EXPECT_FALSE(window->property("typing").toBool());
}

TEST(KeyNames, WritesShortcutsAsTheSystemDoes) {
    EXPECT_EQ(iv::KeyNames::text(QStringLiteral("Ctrl+Shift+N")), QKeySequence(QStringLiteral("Ctrl+Shift+N")).toString(QKeySequence::NativeText));
    EXPECT_EQ(iv::KeyNames::text(QStringLiteral("F5")), QStringLiteral("F5"));
    EXPECT_EQ(iv::KeyNames::text(static_cast<int>(QKeySequence::Copy)), QKeySequence::keyBindings(QKeySequence::Copy).value(0).toString(QKeySequence::NativeText));
    EXPECT_FALSE(iv::KeyNames::text(static_cast<int>(QKeySequence::Copy)).isEmpty());
    EXPECT_EQ(iv::KeyNames::text(QVariant()), QString());
    EXPECT_EQ(iv::KeyNames::text(QString()), QString());
}

TEST(AppMenuItem, ShowsTheShortcutOfItsAction) {
    QQmlEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const QQmlError& warning : warnings) {
            ADD_FAILURE() << warning.toString().toStdString();
        }
    });
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 400; visible: true
            property alias menu: menu
            property alias plain: plain
            property alias standard: standard
            property alias none: none
            property alias longest: longest
            Action { id: renameAction; text: "&Rename"; shortcut: "F2" }
            Action { id: longAction; text: "Delete Permanently Something Rather Long..."; shortcut: "Ctrl+Shift+Alt+Del" }
            Action { id: copyAction; text: "&Copy"; shortcut: StandardKey.Copy }
            Action { id: modeAction; text: "View" }
            AppMenu {
                id: menu
                AppMenuItem { id: longest; action: longAction }
                AppMenuItem { id: plain; action: renameAction }
                AppMenuItem { id: standard; action: copyAction }
                AppMenuItem { id: none; action: modeAction }
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    QMetaObject::invokeMethod(root->property("menu").value<QObject*>(), "open");
    const auto label = [&](const char* name) { return findNamed(root->property(name).value<QQuickItem*>(), QStringLiteral("shortcutText")); };
    ASSERT_NE(label("plain"), nullptr);
    EXPECT_EQ(label("plain")->property("text").toString(), QStringLiteral("F2"));
    EXPECT_TRUE(label("plain")->isVisible());
    EXPECT_LT(label("plain")->opacity(), 1);
    EXPECT_FALSE(label("standard")->property("text").toString().isEmpty());
    EXPECT_FALSE(label("none")->isVisible());
    // The menu makes room for it beside the longest name.
    auto* item = root->property("plain").value<QQuickItem*>();
    EXPECT_GE(item->property("implicitWidth").toReal(), label("plain")->implicitWidth() + 32);
    auto* menu = root->property("menu").value<QObject*>();
    auto* longest = root->property("longest").value<QQuickItem*>();
    EXPECT_GE(menu->property("width").toReal(), longest->implicitWidth());
    EXPECT_GE(longest->width(), longest->implicitWidth()) << "nothing runs into the shortcut";
}

TEST(MessageBox, TakesTheHeightOfAllItsText) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 400; visible: true
            property alias box: box
            MessageBox { id: box; title: "A caption"; standardButtons: Dialog.Ok }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* box = root->property("box").value<QObject*>();
    box->setProperty("text", QStringLiteral("one"));
    const qreal oneLine = box->property("implicitContentHeight").toReal();
    box->setProperty("text", QStringLiteral("one\n\nthree\nfour\nfive"));
    QMetaObject::invokeMethod(box, "open");
    EXPECT_TRUE(waitUntil([&] { return box->property("opened").toBool(); }));
    auto* content = box->property("contentItem").value<QQuickItem*>();
    EXPECT_TRUE(waitUntil([&] { return content->height() > std::max(oneLine, 32.0) + 30; }, 1000))
        << "the names of files to delete are in there, but it is " << content->height();
}

// Why: each kind of message shows its own sign, in its colour, so that a warning or an error
// is told from news at a glance; a name missing from the resources would leave a blank space.
// Input: a message box of each kind. The truth: the icon is found, named for the kind, in the
// accent for info and questions and in Theme's warning and danger fills for the others.
TEST(MessageBox, EachKindShowsItsSignInItsColour) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 400; visible: true
            property alias box: box
            MessageBox { id: box; title: "A caption"; text: "Text"; standardButtons: Dialog.Ok }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* box = root->property("box").value<QObject*>();
    QObject* theme = engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    const auto colour = [&](const char* role) { return theme->property(role).value<QColor>(); };
    const QList<std::pair<QString, QColor>> kinds = {
        {QStringLiteral("info"), colour("accent")},
        {QStringLiteral("question"), colour("accent")},
        {QStringLiteral("warning"), colour("warningFill")},
        {QStringLiteral("error"), colour("dangerFill")},
    };
    for (const auto& [kind, ink] : kinds) {
        box->setProperty("kind", kind);
        auto* icon = box->findChild<QQuickItem*>(QStringLiteral("messageIcon"));
        ASSERT_NE(icon, nullptr);
        EXPECT_EQ(icon->property("name").toString(), QStringLiteral("message-") + kind);
        EXPECT_TRUE(icon->property("valid").toBool()) << kind.toStdString();
        EXPECT_EQ(icon->property("ink").value<QColor>(), ink) << kind.toStdString();
    }
}

TEST(MessageBox, KeysWorkAsInAStandardMessageBox) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 400; visible: true
            property int accepts: 0
            property int rejects: 0
            property int outside: 0
            property alias box: box
            Shortcut { sequences: [StandardKey.Copy, "Return"]; onActivated: outside++ }
            MessageBox {
                id: box
                kind: "warning"
                title: "A caption"
                text: "Some text."
                standardButtons: Dialog.Yes | Dialog.No
                onAccepted: accepts++
                onRejected: rejects++
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* box = root->property("box").value<QObject*>();
    const auto show = [&] {
        QMetaObject::invokeMethod(box, "open");
        EXPECT_TRUE(waitUntil([&] { return box->property("opened").toBool(); }));
    };

    show();
    QGuiApplication::clipboard()->clear();
    QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(QGuiApplication::clipboard()->text(), QStringLiteral("A caption\n\nSome text."));
    EXPECT_TRUE(box->property("visible").toBool()) << "copying leaves it open";

    // Enter presses the button in focus, the first one unless the dialog says otherwise.
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_EQ(root->property("accepts").toInt(), 1);
    EXPECT_TRUE(waitUntil([&] { return !box->property("visible").toBool(); }));

    box->setProperty("focusedButton", QQuickDialogNoButton());
    show();
    // What Enter will press is seen: that button alone is filled with the accent.
    auto* footer = box->property("footer").value<QObject*>();
    int highlighted = 0;
    for (auto* button : footer->findChildren<QQuickItem*>()) {
        if (button->inherits("QQuickAbstractButton") && button->property("highlighted").toBool()) {
            ++highlighted;
            EXPECT_EQ(button->property("text").toString(), QStringLiteral("No"));
        }
    }
    EXPECT_EQ(highlighted, 1);
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_EQ(root->property("rejects").toInt(), 1) << "a dangerous question can start at No";
    EXPECT_TRUE(waitUntil([&] { return !box->property("visible").toBool(); }));

    show();
    QTest::keyClick(window, Qt::Key_Escape);
    EXPECT_EQ(root->property("rejects").toInt(), 2);
    EXPECT_EQ(root->property("outside").toInt(), 0) << "none of these reach the window's shortcuts";
}

TEST(MessageBox, EnterOnACheckBoxPressesTheDefaultButton) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 400; visible: true
            property int accepts: 0
            property alias box: box
            property alias check: check
            MessageBox {
                id: box
                title: "A caption"
                text: "Some text."
                standardButtons: Dialog.Ok | Dialog.Cancel
                extras: [CheckBox { id: check; text: "An option" }]
                onAccepted: accepts++
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* box = root->property("box").value<QObject*>();
    auto* check = root->property("check").value<QQuickItem*>();
    QMetaObject::invokeMethod(box, "open");
    ASSERT_TRUE(waitUntil([&] { return box->property("opened").toBool(); }));

    check->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    EXPECT_TRUE(check->property("checked").toBool()) << "Space toggles";
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(check->property("checked").toBool()) << "Enter does not";
    EXPECT_EQ(root->property("accepts").toInt(), 1);
}

TEST(ViewerPage, WheelMovesThroughTheImages) {
    QTemporaryDir dir;
    for (const char* name : {"a.jpg", "b.jpg", "c.jpg"}) {
        writeJpeg(dir.filePath(QString::fromLatin1(name)));
    }
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(600, 400);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    ASSERT_NE(view.rootObject(), nullptr);
    auto* image = view.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(image, nullptr);
    // The info panel starts by sliding out of the way, and the image has no width until then.
    ASSERT_TRUE(waitUntil([&] { return view.isExposed() && image->width() > 500; }));
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return context.fileCount() == 3 && context.currentIndex() == 0; }));
    const auto wheel = [&](int delta) {
        const QPointF at(100, 100);
        QWheelEvent event(at, view.mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&view, &event);
    };
    wheel(120);
    EXPECT_EQ(context.currentIndex(), 0) << "stays at the first";
    wheel(-120);
    EXPECT_EQ(context.currentIndex(), 1);
    wheel(-360);
    EXPECT_EQ(context.currentIndex(), 2) << "stops at the last";
    wheel(120);
    EXPECT_EQ(context.currentIndex(), 1);
}

TEST(Main, StraightenFromTheBrowserOpensTheImageFirst) {
    MainFixture f([](const QTemporaryDir& dir) {
        writeTiltedJpeg(dir);
        QFile::copy(dir.filePath(QStringLiteral("tilted.jpg")), dir.filePath(QStringLiteral("tilted2.jpg")));
    }, QString());
    ASSERT_NE(f.window, nullptr);
    QQuickWindow* window = f.window;
    BrowseContext* context = f.context;
    ASSERT_TRUE(waitUntil([&] { return context->fileCount() == 2; }));
    ASSERT_FALSE(window->property("viewing").toBool());

    // Two chosen: nothing to straighten.
    context->selectAll();
    QTest::keyClick(window, Qt::Key_S);
    EXPECT_FALSE(window->property("viewing").toBool());

    context->clickFile(1);
    ASSERT_EQ(context->selectedPaths().size(), 1);
    QTest::keyClick(window, Qt::Key_S);
    EXPECT_TRUE(window->property("viewing").toBool());
    auto* image = window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return window->property("straightening").toBool(); }));
    EXPECT_TRUE(image->source().endsWith(QStringLiteral("tilted2.jpg")));
    EXPECT_EQ(image->status(), ImageView::Status::Ready);
}

// Why: like Crop and Straighten, rotating from the browser opens the one chosen picture in the
// viewer and turns it there; with two chosen, or while a tool is at work, there is nothing it
// could turn. Input: a folder of two JPEGs, both chosen, then one, then Rotate 90° Clockwise, then
// Crop started. The truth: nothing happens with two; with one the viewer opens on it, turned
// (32 x 64 becomes 64 x 32) and modified; all five commands are off while cropping.
TEST(Main, RotateFromTheBrowserOpensTheImageAndTurnsIt) {
    MainFixture f([](const QTemporaryDir& dir) {
        writeTurnedJpeg(dir, QStringLiteral("a.jpg"));
        writeTurnedJpeg(dir, QStringLiteral("b.jpg"));
    }, QString());
    ASSERT_NE(f.window, nullptr);
    QQuickWindow* window = f.window;
    BrowseContext* context = f.context;
    ASSERT_TRUE(waitUntil([&] { return context->fileCount() == 2; }));
    QObject* rotate = f.find(QStringLiteral("rotateClockwiseAction"));
    ASSERT_NE(rotate, nullptr);

    context->selectAll();
    EXPECT_FALSE(rotate->property("enabled").toBool()) << "two chosen";

    context->clickFile(1);
    ASSERT_TRUE(rotate->property("enabled").toBool());
    QMetaObject::invokeMethod(rotate, "trigger");
    EXPECT_TRUE(window->property("viewing").toBool());
    auto* image = window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->modified(); }));
    EXPECT_TRUE(image->source().endsWith(QStringLiteral("b.jpg")));
    EXPECT_EQ(QSize(image->imageWidth(), image->imageHeight()), QSize(64, 32));

    QTest::keyClick(window, Qt::Key_X);
    ASSERT_TRUE(waitUntil([&] { return window->property("cropping").toBool(); }));
    for (const char* name : {"rotateClockwiseAction", "rotateAnticlockwiseAction", "rotate180Action", "flipHorizontalAction",
                             "flipVerticalAction"}) {
        QObject* action = f.find(QLatin1String(name));
        ASSERT_NE(action, nullptr) << name;
        EXPECT_FALSE(action->property("enabled").toBool()) << name << " while cropping";
    }
    EXPECT_EQ(f.warnings, QStringList());
}

// Why: a tool's key pressed in another tool switched to it at once, and dropped what was done
// there. A tool is left by Apply or Cancel first: view, tool, back. Input: Crop open on an image,
// then the keys of Straighten, Annotate, Adjust and Probe, then Esc and Adjust's key. The truth:
// Crop stays open through the keys, and its actions are off; once it is left, Adjust starts.
TEST(Main, AnotherToolsKeyDoesNothingWhileAToolIsOpen) {
    MainFixture f([](const QTemporaryDir& dir) { writeTiltedJpeg(dir); }, QStringLiteral("tilted.jpg"));
    ASSERT_NE(f.window, nullptr);
    QQuickWindow* window = f.window;
    auto* image = window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));

    QTest::keyClick(window, Qt::Key_X);
    ASSERT_TRUE(waitUntil([&] { return window->property("cropping").toBool(); }));
    for (const char* name : {"straightenAction", "annotateAction", "adjustAction", "probeAction"}) {
        QObject* action = f.find(QLatin1String(name));
        ASSERT_NE(action, nullptr) << name;
        EXPECT_FALSE(action->property("enabled").toBool()) << name << " while cropping";
    }
    for (const Qt::Key key : {Qt::Key_S, Qt::Key_D, Qt::Key_A, Qt::Key_P}) {
        QTest::keyClick(window, key);
        EXPECT_TRUE(window->property("cropping").toBool()) << "after key " << key;
    }

    QTest::keyClick(window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !window->property("toolActive").toBool(); }));
    QTest::keyClick(window, Qt::Key_A);
    EXPECT_TRUE(waitUntil([&] { return window->property("adjusting").toBool(); }));
    EXPECT_EQ(f.warnings, QStringList());
}

TEST(Main, DeleteWhileStraighteningRemovesTheLineNotTheFile) {
    MainFixture f([](const QTemporaryDir& dir) { writeTiltedJpeg(dir); }, QStringLiteral("tilted.jpg"));
    ASSERT_NE(f.window, nullptr);
    QQuickWindow* window = f.window;
    const QString path = f.dir.filePath(QStringLiteral("tilted.jpg"));
    auto* image = window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 400; }));

    QTest::keyClick(window, Qt::Key_S);
    ASSERT_TRUE(window->property("straightening").toBool());
    auto* overlay = window->findChild<QQuickItem*>(QStringLiteral("straightenOverlay"));
    ASSERT_NE(overlay, nullptr);
    waitUntil([] { return false; }, 300);
    const auto at = [&](double x, double y) { return image->mapToScene(image->imageToItem(QPointF(x, y))).toPoint(); };
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at(50, 100));
    QTest::mouseMove(window, at(200, 110));
    QTest::mouseMove(window, at(350, 121));
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at(350, 121));
    ASSERT_EQ(overlay->property("lines").toList().size(), 1);
    ASSERT_EQ(overlay->property("selected").toInt(), 0);

    QTest::keyClick(window, Qt::Key_Delete);
    EXPECT_EQ(overlay->property("lines").toList().size(), 0);
    waitUntil([] { return false; }, 300);
    EXPECT_TRUE(QFile::exists(path));
    EXPECT_TRUE(window->property("straightening").toBool());
}

TEST(Main, LeavingAnEditedImageAsksFirst) {
    MainFixture f([](const QTemporaryDir& dir) {
        writeTurnedJpeg(dir, QStringLiteral("a.jpg"));
        writeTurnedJpeg(dir, QStringLiteral("b.jpg"));
    }, QStringLiteral("a.jpg"));
    ASSERT_NE(f.window, nullptr);
    QObject* window = f.window;
    BrowseContext* context = f.context;
    ASSERT_TRUE(waitUntil([&] { return context->fileCount() == 2; }));
    auto* image = window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->source().endsWith(QStringLiteral("a.jpg")); }));
    auto* dialog = window->findChild<QObject*>(QStringLiteral("unsavedDialog"));
    ASSERT_NE(dialog, nullptr);

    // Without changes it just goes.
    QMetaObject::invokeMethod(window, "next");
    EXPECT_EQ(context->currentIndex(), 1);
    EXPECT_FALSE(dialog->property("opened").toBool());
    QMetaObject::invokeMethod(window, "previous");
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->source().endsWith(QStringLiteral("a.jpg")); }));

    image->crop(QRect(0, 0, 16, 16));
    ASSERT_TRUE(waitUntil([&] { return image->modified() && image->status() == ImageView::Status::Ready; }));
    EXPECT_TRUE(window->property("title").toString().startsWith(QLatin1Char('*')));

    QMetaObject::invokeMethod(window, "next");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(context->currentIndex(), 0) << "stays until answered";
    QMetaObject::invokeMethod(dialog, "reject");
    ASSERT_TRUE(waitUntil([&] { return !dialog->property("visible").toBool(); }));
    EXPECT_EQ(context->currentIndex(), 0);
    EXPECT_TRUE(image->modified());

    QMetaObject::invokeMethod(window, "next");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    QMetaObject::invokeMethod(dialog, "discarded");
    EXPECT_EQ(context->currentIndex(), 1);
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->source().endsWith(QStringLiteral("b.jpg")); }));
    EXPECT_FALSE(image->modified());
}

namespace {

// Many small files outside the window's folder, so that copying them takes long enough to close
// the window while the copy runs.
QStringList manySmallFiles(const QTemporaryDir& dir, int count) {
    QStringList paths;
    for (int i = 0; i < count; ++i) {
        const QString path = dir.filePath(QStringLiteral("f%1.txt").arg(i, 4, 10, QLatin1Char('0')));
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write("x");
        }
        paths << path;
    }
    return paths;
}

int filesIn(const QString& folder) { return int(QDir(folder).entryList(QDir::Files).size()); }

}  // namespace

// Why: closing the window used to stop a running file job silently, half done, and hang on its
// last file meanwhile. Now it asks first, keeps the window open while the job ends, then closes.
// Input: a copy of 2000 small files, the window closed during it, answered Cancel, then Stop and
// Close, then (in a new window) Close When Done. Truth: the window stays after Cancel and the
// copy completes; Stop and Close closes it with the copy stopped part way; Close When Done closes
// it once every file is copied.
// Why: the command palette finds any command of the menus by name, and full screen, where the
// menu bar is hidden, is where it is needed most. Input: the window in full screen, Ctrl+Shift+P,
// "about" typed and Enter; then F1 and Escape. The truth: the menu bar hidden, the palette open with
// the keys in its field, the About dialog shown once it has closed, and after Escape the keys back
// where they were.
TEST(Main, CommandPaletteRunsACommandAlsoInFullScreen) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    auto* palette = f.find(QStringLiteral("commandPalette"));
    auto* about = f.find(QStringLiteral("aboutDialog"));
    ASSERT_NE(palette, nullptr);
    ASSERT_NE(about, nullptr);
    f.window->setProperty("visibility", QWindow::FullScreen);
    ASSERT_TRUE(waitUntil([&] { return f.window->windowStates() & Qt::WindowFullScreen; }));
    auto* menuBar = f.window->property("menuBar").value<QQuickItem*>();
    ASSERT_NE(menuBar, nullptr);
    EXPECT_FALSE(menuBar->isVisible());

    QTest::keyClick(f.window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitUntil([&] { return palette->property("opened").toBool(); }));
    EXPECT_TRUE(f.focused().endsWith(QStringLiteral(" commandPaletteField"))) << f.focused().toStdString();
    typeText(f.window, QStringLiteral("about"));
    auto* list = f.find(QStringLiteral("commandPaletteList"));
    ASSERT_NE(list, nullptr);
    ASSERT_TRUE(waitUntil([&] { return list->property("count").toInt() >= 1; }));
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_TRUE(waitUntil([&] { return about->property("opened").toBool(); }));
    EXPECT_FALSE(palette->property("visible").toBool());
    QMetaObject::invokeMethod(about, "close");
    ASSERT_TRUE(waitUntil([&] { return !about->property("visible").toBool(); }));

    const QString before = f.focused();
    QTest::keyClick(f.window, Qt::Key_F1);
    ASSERT_TRUE(waitUntil([&] { return palette->property("opened").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !palette->property("visible").toBool(); }));
    EXPECT_EQ(f.focused(), before) << "Escape gives the keys back";
    EXPECT_TRUE(f.window->windowStates() & Qt::WindowFullScreen) << "Escape closed the palette only";
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// Why: some commands are looked for by another word than their name (level for Straighten, gps
// for the location), so their actions carry keywords, and a name that fits still comes first.
// Input: the window's own menus, read by the palette's list, filtered by "level", "exit", "gps"
// and "rotate". The truth: the commands found, and which comes first.
TEST(Main, CommandPaletteFindsCommandsByTheirKeywords) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    auto* palette = f.find(QStringLiteral("commandPalette"));
    ASSERT_NE(palette, nullptr);
    auto* list = palette->findChild<iv::CommandList*>();
    ASSERT_NE(list, nullptr);
    list->refresh();
    const auto first = [&](const QString& filter) {
        list->setFilter(filter);
        return list->data(list->index(0), iv::CommandList::TextRole).toString();
    };
    EXPECT_EQ(first(QStringLiteral("level")), QStringLiteral("Straighten..."));
    EXPECT_EQ(first(QStringLiteral("exit")), QStringLiteral("Quit"));
    list->setFilter(QStringLiteral("gps"));
    ASSERT_EQ(list->rowCount(), 2) << "both location commands, by their keyword";
    const QStringList gps{list->data(list->index(0), iv::CommandList::TextRole).toString(),
                          list->data(list->index(1), iv::CommandList::TextRole).toString()};
    EXPECT_TRUE(gps.contains(QStringLiteral("Add Location from GPX...")));
    EXPECT_TRUE(gps.contains(QStringLiteral("Remove Geolocation...")));
    EXPECT_TRUE(first(QStringLiteral("rotate")).startsWith(QStringLiteral("Rotate"))) << "a name before a keyword";
}

TEST(Main, ClosingDuringAFileJobAsksFirst) {
    constexpr int kCount = 2000;
    QTemporaryDir source;
    const QStringList paths = manySmallFiles(source, kCount);
    {
        MainFixture f(1, {QStringLiteral("kept"), QStringLiteral("stopped")});
        ASSERT_NE(f.window, nullptr);
        auto* dialog = f.find(QStringLiteral("runningJobDialog"));
        ASSERT_NE(dialog, nullptr);

        const QString kept = f.dir.filePath(QStringLiteral("kept"));
        f.context->copyTo(paths, kept, BrowseContext::SkipExisting);
        ASSERT_TRUE(f.context->busy());
        f.window->close();
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        EXPECT_TRUE(f.window->isVisible());
        QMetaObject::invokeMethod(dialog, "reject");
        ASSERT_TRUE(waitUntil([&] { return !f.context->busy(); }, 20000));
        waitUntil([] { return false; }, 100);
        EXPECT_TRUE(f.window->isVisible()) << "Cancel keeps the window";
        EXPECT_EQ(filesIn(kept), kCount);

        const QString stopped = f.dir.filePath(QStringLiteral("stopped"));
        f.context->copyTo(paths, stopped, BrowseContext::SkipExisting);
        ASSERT_TRUE(f.context->busy());
        f.window->close();
        ASSERT_TRUE(waitUntil([&] { return dialog->property("visible").toBool(); }));
        QMetaObject::invokeMethod(dialog, "applied");
        ASSERT_TRUE(waitUntil([&] { return !f.window->isVisible(); }, 20000));
        EXPECT_FALSE(f.context->busy());
        EXPECT_LT(filesIn(stopped), kCount) << "stopped before the next file";
    }
    MainFixture f(1, {QStringLiteral("done")});
    ASSERT_NE(f.window, nullptr);
    auto* dialog = f.find(QStringLiteral("runningJobDialog"));
    const QString done = f.dir.filePath(QStringLiteral("done"));
    f.context->copyTo(paths, done, BrowseContext::SkipExisting);
    ASSERT_TRUE(f.context->busy());
    f.window->close();
    ASSERT_TRUE(waitUntil([&] { return dialog->property("visible").toBool(); }));
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return !f.window->isVisible(); }, 20000));
    EXPECT_EQ(filesIn(done), kCount) << "closed only once the copy was done";
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(QLatin1Char('\n')).toStdString();
}

// With Confirm Exit chosen, closing the window asks first: No keeps it, Yes closes it. Off, it
// closes at once. Input: the window on four test files. Truth: whether the window is visible.
TEST(Main, ConfirmExitAsksBeforeClosing) {
    struct Choice {
        Choice() { iv::Preferences::instance()->setConfirmExit(true); }
        ~Choice() { iv::Preferences::instance()->setConfirmExit(false); }
    };
    {
        Choice choice;
        MainFixture f;
        ASSERT_NE(f.window, nullptr);
        auto* dialog = f.find(QStringLiteral("exitDialog"));
        ASSERT_NE(dialog, nullptr);
        f.window->close();
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        QMetaObject::invokeMethod(dialog, "reject");
        waitUntil([] { return false; }, 100);
        EXPECT_TRUE(f.window->isVisible()) << "No keeps the window";

        f.window->close();
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        QMetaObject::invokeMethod(dialog, "accept");
        EXPECT_TRUE(waitUntil([&] { return !f.window->isVisible(); }));
    }
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    f.window->close();
    EXPECT_TRUE(waitUntil([&] { return !f.window->isVisible(); }));
    EXPECT_FALSE(f.find(QStringLiteral("exitDialog"))->property("visible").toBool());
}

TEST(Compare, TwoFilesZoomAndScrollTogether) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    EXPECT_EQ(f.comparing(), QStringLiteral("files"));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    EXPECT_EQ(f.splitter->property("firstLabel").toString(), QStringLiteral("Favourite: b.jpg"));

    // Far enough to scroll, from whatever fit the layout gave so far.
    for (int i = 0; i < 8 && f.image->visibleArea().width() >= 0.8; ++i) {
        f.image->zoomIn();
    }
    ASSERT_LT(f.image->visibleArea().width(), 0.8);
    EXPECT_DOUBLE_EQ(f.other->zoom(), f.image->zoom());
    EXPECT_EQ(f.other->visibleArea(), f.image->visibleArea());
    f.other->panBy(-40, -30);
    EXPECT_EQ(f.image->visibleArea(), f.other->visibleArea()) << "either one leads";

    // A drag left of the line reaches the picture under it, and both follow.
    const QRectF before = f.image->visibleArea();
    const QPoint start = f.image->mapToScene(QPointF(f.image->width() * 0.2, f.image->height() / 2)).toPoint();
    QTest::mousePress(&f.view, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&f.view, start + QPoint(30, 20));
    QTest::mouseMove(&f.view, start + QPoint(60, 40));
    QTest::mouseRelease(&f.view, Qt::LeftButton, Qt::NoModifier, start + QPoint(60, 40));
    EXPECT_NE(f.image->visibleArea(), before);
    EXPECT_EQ(f.image->visibleArea(), f.other->visibleArea());

    // Another image ends it.
    f.image->setSource(b);
    EXPECT_EQ(f.comparing(), QString());
    EXPECT_EQ(f.image->linkedView(), nullptr);
}

// The list behind comparing several pictures, alone: which is the favourite and which the
// candidate after each step. Input: four paths with a repeat. Truth: the order given, with the
// picture on screen as the first candidate so that it stays where it is.
TEST(CompareSet, StepsThroughTheCandidatesAndKeepsTheFavourite) {
    iv::CompareSet set;
    EXPECT_FALSE(set.start({QStringLiteral("a")}, QStringLiteral("a"))) << "one picture is nothing to compare";
    EXPECT_FALSE(set.active());

    ASSERT_TRUE(set.start({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("d")},
                          QStringLiteral("c")));
    EXPECT_EQ(set.favourite(), QStringLiteral("a"));
    EXPECT_EQ(set.candidate(), QStringLiteral("c"));
    EXPECT_EQ(set.candidateCount(), 3);
    EXPECT_EQ(set.candidateNumber(), 2);

    set.step(1);
    EXPECT_EQ(set.candidate(), QStringLiteral("d"));
    set.step(1);
    EXPECT_EQ(set.candidate(), QStringLiteral("b")) << "round the ring, passing over the favourite";
    set.step(-1);
    EXPECT_EQ(set.candidate(), QStringLiteral("d"));

    set.makeFavourite();
    EXPECT_EQ(set.favourite(), QStringLiteral("d"));
    EXPECT_EQ(set.candidate(), QStringLiteral("a")) << "the old favourite is the one against it now";

    set.drop();
    EXPECT_EQ(set.candidate(), QStringLiteral("b")) << "the next one takes the place of the one left out";
    EXPECT_EQ(set.candidateCount(), 2);
    set.drop();
    EXPECT_EQ(set.candidate(), QStringLiteral("c"));
    EXPECT_EQ(set.candidateCount(), 1);
    set.drop();
    set.step(1);
    EXPECT_EQ(set.candidate(), QStringLiteral("c")) << "the last candidate stays";
    EXPECT_EQ(set.favourite(), QStringLiteral("d"));
}

// Several selected pictures are compared against a favourite, and ending leaves the favourite
// shown and selected alone. Inputs: three pictures of one size, all selected. Truth: the files
// shown each side of the line, the current file and the selection after each step.
TEST(Compare, TheSelectedPicturesAreComparedWithAFavourite) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    const QString c = writeGradient(dir, QStringLiteral("c.jpg"), 400, 300, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    f.context.selectAll();
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, f.context.selectedPaths()));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    EXPECT_EQ(f.other->source(), b);
    EXPECT_EQ(f.image->source(), a);

    QMetaObject::invokeMethod(f.page, "stepCandidate", Q_ARG(QVariant, 1));
    EXPECT_EQ(f.context.currentPath(), c);
    EXPECT_EQ(f.comparing(), QStringLiteral("files")) << "another candidate is no other image";
    EXPECT_EQ(f.context.selectedCount(), 3) << "the selection stays while comparing";
    EXPECT_EQ(f.splitter->property("secondLabel").toString(), QStringLiteral("c.jpg  \u00b7  2 of 2"));

    QMetaObject::invokeMethod(f.page, "makeFavourite");
    EXPECT_EQ(f.other->source(), c);
    EXPECT_EQ(f.context.currentPath(), b);
    QMetaObject::invokeMethod(f.page, "dropCandidate");
    EXPECT_EQ(f.context.currentPath(), a);
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));

    QMetaObject::invokeMethod(f.page, "finishCompare");
    EXPECT_EQ(f.comparing(), QString());
    EXPECT_EQ(f.context.currentPath(), c);
    EXPECT_EQ(f.context.selectedPaths(), QStringList{c});
}

// Pictures compared are of one size, so stepping to another candidate keeps the zoom and the
// part shown, to look at the same detail in each. Inputs: three pictures of 1600 x 1200, zoomed
// in to 400% and scrolled, then the next candidate loaded. Truth: the zoom and visible area of both views
// before and after.
TEST(Compare, AnotherCandidateKeepsTheZoomAndPlace) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 1600, 1200, false);
    writeGradient(dir, QStringLiteral("b.jpg"), 1600, 1200, true);
    writeGradient(dir, QStringLiteral("c.jpg"), 1600, 1200, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    f.context.selectAll();
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, f.context.selectedPaths()));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    ASSERT_TRUE(settled(f.other));
    for (int i = 0; i < 30 && f.image->zoom() < 4.0; ++i) {
        f.image->zoomIn();
    }
    f.image->panBy(-150, -100);
    const double zoom = f.image->zoom();
    const QRectF area = f.image->visibleArea();
    ASSERT_GE(zoom, 4.0);

    const QString before = f.image->source();
    QMetaObject::invokeMethod(f.page, "stepCandidate", Q_ARG(QVariant, 1));
    ASSERT_NE(f.image->source(), before);
    ASSERT_TRUE(settled(f.image));
    ASSERT_EQ(f.comparing(), QStringLiteral("files"));
    EXPECT_DOUBLE_EQ(f.image->zoom(), zoom);
    EXPECT_DOUBLE_EQ(f.other->zoom(), zoom);
    EXPECT_NEAR(f.image->visibleArea().center().x(), area.center().x(), 0.01);
    EXPECT_NEAR(f.image->visibleArea().center().y(), area.center().y(), 0.01);
    EXPECT_NEAR(f.other->visibleArea().center().x(), area.center().x(), 0.01);

    // Both pictures change places at once.
    QMetaObject::invokeMethod(f.page, "makeFavourite");
    ASSERT_TRUE(settled(f.image));
    ASSERT_TRUE(settled(f.other));
    EXPECT_DOUBLE_EQ(f.image->zoom(), zoom) << "after making a favourite";
    EXPECT_DOUBLE_EQ(f.other->zoom(), zoom) << "after making a favourite";
    EXPECT_NEAR(f.image->visibleArea().center().y(), area.center().y(), 0.01);
}

// Side by side, each picture has half the room and the two still zoom and scroll together; the
// choice is remembered. Inputs: two pictures of one size. Truth: where each view lies, the second
// view not clipped, and the zoom and part shown of both.
TEST(Compare, SideBySideGivesEachPictureHalfTheRoom) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    {
        ComparePage f(a);
        ASSERT_TRUE(settled(f.image));
        f.page->setProperty("sideBySide", true);
        QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
        ASSERT_TRUE(waitUntil([&] { return f.active(); }));
        auto* left = f.page->findChild<QQuickItem*>(QStringLiteral("otherSurface"));
        const QRectF right = f.image->mapRectToScene(QRectF(0, 0, f.image->width(), f.image->height()));
        const QRectF other = left->mapRectToScene(QRectF(0, 0, left->width(), left->height()));
        EXPECT_NEAR(right.left(), f.view.width() / 2.0, 1.0);
        EXPECT_LE(other.right(), right.left()) << "beside it, not under it";
        EXPECT_NEAR(other.width(), right.width(), 1.0);
        EXPECT_EQ(f.image->parentItem()->property("clipLeft").toReal(), 0.0);

        f.image->zoomIn();
        f.image->zoomIn();
        EXPECT_DOUBLE_EQ(f.other->zoom(), f.image->zoom());
        EXPECT_NEAR(f.other->visibleArea().center().x(), f.image->visibleArea().center().x(), 0.01);
        EXPECT_NEAR(f.other->visibleArea().center().y(), f.image->visibleArea().center().y(), 0.01);
    }
    {
        ComparePage again(a);
        EXPECT_TRUE(again.page->property("sideBySide").toBool()) << "remembered";
        again.page->setProperty("sideBySide", false);
    }
}

// Panoramas side by side are larger one over the other. Inputs: two pictures of 400 x 100 in the
// window of the comparison tests, about as wide as tall. Truth: the second view below the first,
// each half the height, the line across between them, and the second's label at its own top.
TEST(Compare, SideBySideStacksPanoramas) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 100, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 100, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("sideBySide", true);
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    auto* top = f.page->findChild<QQuickItem*>(QStringLiteral("otherSurface"));
    const QRectF lower = f.image->mapRectToScene(QRectF(0, 0, f.image->width(), f.image->height()));
    const QRectF upper = top->mapRectToScene(QRectF(0, 0, top->width(), top->height()));
    EXPECT_LE(upper.bottom(), lower.top()) << "over it";
    EXPECT_NEAR(upper.height(), lower.height(), 1.0);
    EXPECT_NEAR(upper.width(), lower.width(), 1.0);
    auto* line = f.page->findChild<QQuickItem*>(QStringLiteral("compareStackedLine"));
    ASSERT_NE(line, nullptr);
    EXPECT_TRUE(line->isVisible());
    auto* label = f.page->findChild<QQuickItem*>(QStringLiteral("compareSecondLabel"));
    EXPECT_GE(label->mapToScene({0, 0}).y(), lower.top());
    f.page->setProperty("sideBySide", false);
}

// K and N are not in the menu, only buttons over the candidate, yet their keys work while
// comparing. Input: three of the four test files, as with two K would do nothing. Truth: the favourite after K.
TEST(Compare, TheKeysWorkWithoutAMenuLine) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    f.window->setProperty("viewing", true);
    auto* page = f.find("viewerPage");
    ASSERT_NE(page, nullptr);
    ASSERT_TRUE(waitUntil([&] {
        auto* view = f.window->property("activeView").value<ImageView*>();
        return view && view->status() == ImageView::Status::Ready;
    }));
    const QString shown = f.context->currentPath();
    QStringList paths{shown};
    for (const QChar name : {u'a', u'b', u'c'}) {
        const QString path = f.dir.filePath(QString(name) + QStringLiteral(".jpg"));
        if (path != shown && paths.size() < 3) {
            paths.append(path);
        }
    }
    const QString other = paths[1];
    QMetaObject::invokeMethod(page, "compareSelected", Q_ARG(QVariant, QVariant(paths)));
    auto* set = page->property("compareSet").value<QObject*>();
    ASSERT_EQ(set->property("favourite").toString(), other);
    f.window->requestActivate();
    QTest::keyClick(f.window, Qt::Key_K);
    EXPECT_EQ(set->property("favourite").toString(), shown);
}

// A drag with Shift moves one picture alone, to line up two taken a little apart; after that
// the two move together again, still that far apart, until lined up again. Inputs: two pictures
// of 1600 x 1200 at 100%, then fitted. Truth: the part of each picture shown, and where its corner
// lies.
TEST(Compare, AShiftDragMovesOnePictureAlone) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 1600, 1200, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 1600, 1200, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    f.image->actualSize();
    const auto drag = [&](Qt::KeyboardModifiers keys, QPoint by) {
        const QPoint from(700, 300);
        QTest::mousePress(&f.view, Qt::LeftButton, keys, from);
        QTest::mouseEvent(QTest::MouseMove, &f.view, Qt::NoButton, keys, from + by / 2);
        QTest::mouseEvent(QTest::MouseMove, &f.view, Qt::NoButton, keys, from + by);
        QTest::mouseRelease(&f.view, Qt::LeftButton, keys, from + by);
    };
    const QRectF before = f.other->visibleArea();
    ASSERT_EQ(f.image->visibleArea(), before);

    drag(Qt::ShiftModifier, QPoint(-80, -40));
    EXPECT_EQ(f.other->visibleArea(), before) << "the other picture stays";
    const QPointF apart = f.image->visibleArea().topLeft() - before.topLeft();
    EXPECT_GT(apart.x(), 0.0);
    EXPECT_GT(apart.y(), 0.0);
    EXPECT_TRUE(f.image->property("shifted").toBool());

    drag(Qt::NoModifier, QPoint(-60, 0));
    EXPECT_NE(f.other->visibleArea(), before) << "together again";
    const QPointF still = f.image->visibleArea().topLeft() - f.other->visibleArea().topLeft();
    EXPECT_NEAR(still.x(), apart.x(), 1.0 / 1600);
    EXPECT_NEAR(still.y(), apart.y(), 1.0 / 1200);

    // Fitted whole, as after the loupe of a click lets go, the picture stays moved.
    f.image->fitToView();
    const double fitted = f.image->zoom();
    EXPECT_NEAR(f.image->imageToItem(QPointF()).x() - f.other->imageToItem(QPointF()).x(), -apart.x() * 1600 * fitted, 1.0);
    EXPECT_TRUE(f.image->property("shifted").toBool());

    f.image->resetShift();
    EXPECT_FALSE(f.image->property("shifted").toBool());
    EXPECT_EQ(f.other->visibleArea(), f.image->visibleArea());
    EXPECT_EQ(f.image->imageToItem(QPointF()), f.other->imageToItem(QPointF()));
}

// The usual way: a click on a picture shown whole zooms in while held, a drag with Shift moves it
// there, and letting go returns to the whole picture, still moved. Inputs: two pictures of
// 1600 x 1200, fitted. Truth: where each picture's corner lies after letting go.
TEST(Compare, AShiftDragUnderTheLoupeStaysAfterLettingGo) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 1600, 1200, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 1600, 1200, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    const double fitted = f.image->zoom();
    const QPoint from(700, 300);
    QTest::mousePress(&f.view, Qt::LeftButton, Qt::ShiftModifier, from);
    EXPECT_GT(f.image->zoom(), fitted) << "the loupe";
    QTest::mouseEvent(QTest::MouseMove, &f.view, Qt::NoButton, Qt::ShiftModifier, from + QPoint(20, 10));
    QTest::mouseEvent(QTest::MouseMove, &f.view, Qt::NoButton, Qt::ShiftModifier, from + QPoint(40, 20));
    QTest::mouseRelease(&f.view, Qt::LeftButton, Qt::ShiftModifier, from + QPoint(40, 20));
    EXPECT_DOUBLE_EQ(f.image->zoom(), fitted);
    EXPECT_DOUBLE_EQ(f.other->zoom(), fitted);
    const QPointF apart = f.image->imageToItem(QPointF()) - f.other->imageToItem(QPointF());
    EXPECT_GT(apart.x(), 0.0) << "moved right under the loupe, and still";
    EXPECT_GT(apart.y(), 0.0);
}

// Comparing files shows each picture's focal length and exposure under its name, to tell the
// frames of a series apart; a picture without them shows its name alone. Inputs: one JPEG with
// the example EXIF (50mm, 1/250 s, f/2.8, ISO 400, -2/3 EV) and one without. Truth: that EXIF.
TEST(Compare, EachPictureShowsItsExposureUnderItsName) {
    QTemporaryDir dir;
    const QString a = dir.filePath(QStringLiteral("a.jpg"));
    const QString b = dir.filePath(QStringLiteral("b.jpg"));
    JpegOptions camera;
    camera.exif = iv::test::exampleExifBlock(true);
    writeJpeg(a, camera);
    JpegOptions plain;
    plain.width = camera.height;  // upright as the other, which EXIF turns a quarter
    plain.height = camera.width;
    writeJpeg(b, plain);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    const auto tag = [&](const char* name) { return f.page->findChild<QObject*>(QString::fromLatin1(name))->property("text").toString(); };
    EXPECT_EQ(tag("compareSecondLabel"), QStringLiteral("a.jpg\n50mm · 1/250s · f/2.8 · ISO-400 · EV -0.67"));
    EXPECT_EQ(tag("compareFirstLabel"), QStringLiteral("Favourite: b.jpg"));
}

// Pictures of another size among several are left out, and the comparison goes on; a warning
// names them together, below the labels so as to cover none of them. Inputs: two pictures of
// 400 x 300 and two of 300 x 300, one the first candidate. Truth: the pictures compared, and the
// notice's kind, text and place.
TEST(Compare, PicturesOfAnotherSizeAreLeftOutOfSeveral) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 300, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    const QString c = writeGradient(dir, QStringLiteral("c.jpg"), 300, 300, false);
    const QString d = writeGradient(dir, QStringLiteral("d.jpg"), 400, 300, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b, c, d})));
    ASSERT_TRUE(waitUntil([&] { return f.active() && f.image->source() == d; }));
    EXPECT_EQ(f.other->source(), b);
    auto* notice = f.page->findChild<QQuickItem*>(QStringLiteral("compareNotice"));
    ASSERT_NE(notice, nullptr);
    EXPECT_TRUE(notice->isVisible());
    EXPECT_EQ(notice->property("kind").toString(), QStringLiteral("warning"));
    EXPECT_EQ(notice->property("text").toString(), QStringLiteral("a.jpg and c.jpg differ in size from the favourite, so they are left out."));
    EXPECT_GT(notice->y(), f.splitter->property("labelsBottom").toReal()) << "below the labels";
}

TEST(Compare, PicturesOfDifferentSizesAreRefused) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 300, 300, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.comparing().isEmpty(); }));
    auto* notice = f.page->findChild<QObject*>(QStringLiteral("compareNotice"));
    EXPECT_EQ(notice->property("kind").toString(), QStringLiteral("error"));
    EXPECT_EQ(notice->property("text").toString(), QStringLiteral("The pictures differ in size, so they cannot be compared."));
    EXPECT_FALSE(f.active());
}

TEST(Compare, BeforeAndAfterShowTheOriginalLeftOfTheLine) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    EXPECT_FALSE(f.page->property("canCompareEdit").toBool()) << "nothing to compare yet";
    f.image->grayscale(0);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "toggleBeforeAfter");
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    waitUntil([] { return false; }, 200);
    const QImage shot = f.view.grabWindow();
    const auto colourAt = [&](double x) {
        return shot.pixelColor(f.image->mapToScene(f.image->imageToItem(QPointF(x, 150))).toPoint() * f.view.devicePixelRatio());
    };
    const double line = f.splitter->property("lineX").toDouble();
    const double leftX = f.image->itemToImage(QPointF(line - 40, 0)).x();
    const double rightX = f.image->itemToImage(QPointF(line + 40, 0)).x();
    const QColor left = colourAt(leftX);
    const QColor right = colourAt(rightX);
    EXPECT_GT(left.blue() - left.red(), 40) << "the original, in colour";
    EXPECT_NEAR(right.red(), right.blue(), 3) << "the edit, gray";

    QMetaObject::invokeMethod(f.page, "toggleBeforeAfter");
    EXPECT_EQ(f.comparing(), QString());

    // Holding shows the original alone, for as long as it is held.
    f.page->setProperty("holdingOriginal", true);
    EXPECT_EQ(f.comparing(), QStringLiteral("edit"));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    EXPECT_GE(f.splitter->property("lineX").toDouble(), f.image->width() - 1);
    f.page->setProperty("holdingOriginal", false);
    EXPECT_EQ(f.comparing(), QString());
}

TEST(KeyHold, TellsWhileAKeyIsHeldAndIgnoresRepeats) {
    QQuickWindow window;
    iv::KeyHold hold;
    hold.setWindow(&window);
    hold.setKey(Qt::Key_O);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_O, Qt::NoModifier, QStringLiteral("o"));
    QKeyEvent repeat(QEvent::KeyRelease, Qt::Key_O, Qt::NoModifier, QStringLiteral("o"), true);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_O, Qt::NoModifier, QStringLiteral("o"));
    QKeyEvent other(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"));
    QCoreApplication::sendEvent(&window, &press);
    EXPECT_TRUE(hold.held());
    QCoreApplication::sendEvent(&window, &repeat);
    EXPECT_TRUE(hold.held()) << "an auto-repeated release is not letting go";
    QCoreApplication::sendEvent(&window, &other);
    EXPECT_TRUE(hold.held());
    QCoreApplication::sendEvent(&window, &release);
    EXPECT_FALSE(hold.held());
    hold.setEnabled(false);
    QCoreApplication::sendEvent(&window, &press);
    EXPECT_FALSE(hold.held());
}

// Why: letters typed into the name must not crop, straighten or move between images, as the
// main window's shortcuts would. The chooser is a window of its own, so its keys are its own.
// Input: the save chooser over a browser with one image, and S, X, Space and Backspace typed in
// it. The truth is the name holding what was typed and the main window still browsing.
TEST(Main, TypingASaveNameDoesNotReachTheWindowShortcuts) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    QQuickWindow* window = f.window;
    BrowseContext* context = f.context;
    const QTemporaryDir& dir = f.dir;
    ASSERT_TRUE(waitUntil([&] { return context->fileCount() == 1 && context->selectedCount() == 1; }));

    auto* chooser = window->findChild<QObject*>(QStringLiteral("saveDialog"));
    ASSERT_NE(chooser, nullptr);
    auto* chooserWindow = qobject_cast<QQuickWindow*>(chooser);
    ASSERT_NE(chooserWindow, nullptr);
    QMetaObject::invokeMethod(chooser, "start", Q_ARG(QVariant, dir.path()), Q_ARG(QVariant, QStringLiteral("a.jpg")));
    auto* field = chooser->property("nameField").value<QQuickItem*>();
    ASSERT_TRUE(waitUntil([&] { return field->hasActiveFocus() && chooserWindow->isExposed(); }));
    // S straightens and X crops the selected image, Space and Backspace move between images.
    QTest::keyClick(chooserWindow, Qt::Key_End);
    typeText(chooserWindow, QStringLiteral("sx p"));
    QTest::keyClick(chooserWindow, Qt::Key_Backspace);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("a.jpgsx "));
    EXPECT_FALSE(window->property("viewing").toBool());
    EXPECT_TRUE(chooser->property("opened").toBool());
    QTest::keyClick(chooserWindow, Qt::Key_Escape);
}

// Why: the thumbnails are the longest thing scrolled, and a touchpad swipe over them should
// coast on as in a browser. How it coasts is ScrollFeel's own test, in the kit's; this
// checks the grid has it, and that a wheel's notch goes a row, where it went a quarter of one.
// Source of truth: the attached object on the grid, and the grid's own cells.
TEST(Browse, TheThumbnailsCoastAfterASwipeAndScrollByRows) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    QObject* grid = f.find(QStringLiteral("thumbnailGrid"));
    ASSERT_NE(grid, nullptr);
    auto* feel = qobject_cast<iv::ScrollFeel*>(qmlAttachedPropertiesObject<iv::ScrollFeel>(grid, false));
    ASSERT_NE(feel, nullptr);
    EXPECT_TRUE(feel->enabled());
    EXPECT_GT(feel->notch(), 0);
    EXPECT_EQ(feel->notch(), grid->property("cellHeight").toDouble());
}

TEST(Keys, TheThumbnailsHaveTheKeysAfterEditingThePathOrAName) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    QObject* grid = f.find(QStringLiteral("thumbnailGrid"));
    ASSERT_TRUE(waitUntil([&] { return grid->property("activeFocus").toBool(); })) << "they start with them";
    f.context->setCurrentIndex(0);
    QTest::keyClick(f.window, Qt::Key_Right);
    EXPECT_EQ(f.context->currentIndex(), 1);

    // A hidden path field used to keep the focus, and with it the arrows.
    QTest::keyClick(f.window, Qt::Key_L, Qt::ControlModifier);
    ASSERT_TRUE(f.window->property("typing").toBool());
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(grid->property("activeFocus").toBool());
    QTest::keyClick(f.window, Qt::Key_Right);
    EXPECT_EQ(f.context->currentIndex(), 2);

    QTest::keyClick(f.window, Qt::Key_F2);
    QObject* names = f.action(QStringLiteral("nameDialog"));
    ASSERT_TRUE(waitUntil([&] { return names->property("opened").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !names->property("visible").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Left);
    EXPECT_EQ(f.context->currentIndex(), 1);
}

TEST(Keys, ThumbnailsMoveByRowPageAndEndAndChooseWithShift) {
    MainFixture f(6);
    ASSERT_NE(f.window, nullptr);
    f.context->setCurrentIndex(0);
    QTest::keyClick(f.window, Qt::Key_End);
    EXPECT_EQ(f.context->currentIndex(), 5);
    QTest::keyClick(f.window, Qt::Key_Home, Qt::ShiftModifier);
    EXPECT_EQ(f.context->currentIndex(), 0);
    EXPECT_EQ(f.context->selectedPaths().size(), 6);
    QTest::keyClick(f.window, Qt::Key_Down);
    const int columns = f.find(QStringLiteral("thumbnailGrid"))->property("columns").toInt();
    EXPECT_EQ(f.context->currentIndex(), columns < 6 ? columns : 0);
    EXPECT_EQ(f.context->selectedPaths().size(), 1);
}

TEST(Keys, EnterOpensTheImageAndGoesBack) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    f.context->setCurrentIndex(1);
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_TRUE(f.window->property("viewing").toBool());
    QTest::keyClick(f.window, Qt::Key_Right);
    EXPECT_EQ(f.context->currentIndex(), 2) << "the large view moves on";
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_FALSE(f.window->property("viewing").toBool());
    EXPECT_TRUE(waitUntil([&] { return f.find(QStringLiteral("thumbnailGrid"))->property("activeFocus").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Backspace);
    EXPECT_TRUE(waitUntil([&] { return f.context->directory() == QFileInfo(f.dir.path()).absolutePath(); }))
        << "Backspace in the browser goes to the parent folder";
}

// Why: in the browser, / opens the filter over the thumbnails; letters typed there go to the
// field even where they are window shortcuts (F fits the preview), the thumbnails narrow, Enter
// views the best fit and the viewer walks through the files left. Esc in the field clears it
// and gives the thumbnails back the keys. Input: a.jpg to d.jpg. The truth is the field's
// text, the files counted and current, and whether the window is viewing.
TEST(Keys, SlashFiltersTheThumbnailsAndEnterViewsTheBestFit) {
    MainFixture f(4);
    ASSERT_NE(f.window, nullptr);
    auto* grid = f.find(QStringLiteral("thumbnailGrid"));
    ASSERT_TRUE(waitUntil([&] { return grid->property("activeFocus").toBool(); }));
    auto* field = f.find(QStringLiteral("browserFilter"))->property("field").value<QQuickItem*>();
    ASSERT_NE(field, nullptr);
    EXPECT_FALSE(field->isVisible());

    QTest::keyClick(f.window, Qt::Key_Slash);
    EXPECT_TRUE(field->hasActiveFocus());
    QTest::keyClick(f.window, Qt::Key_F);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("f")) << "not taken by the Fit shortcut";
    EXPECT_EQ(f.context->fileCount(), 0);
    QTest::keyClick(f.window, Qt::Key_Backspace);
    QTest::keyClick(f.window, Qt::Key_C);
    EXPECT_EQ(f.context->fileCount(), 1);
    EXPECT_EQ(f.context->currentName(), QStringLiteral("c.jpg"));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_FALSE(field->isVisible());
    EXPECT_EQ(f.context->fileCount(), 4);
    EXPECT_EQ(f.context->currentName(), QStringLiteral("c.jpg")) << "the file found stays current";
    EXPECT_TRUE(grid->property("activeFocus").toBool());

    QTest::keyClick(f.window, Qt::Key_Slash);
    QTest::keyClick(f.window, Qt::Key_B);
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_TRUE(waitUntil([&] { return f.window->property("viewing").toBool(); }));
    EXPECT_EQ(f.context->currentName(), QStringLiteral("b.jpg"));
    EXPECT_FALSE(f.context->hasNext()) << "the viewer walks through the files the filter left";
}

// Why: the filter's field has a cross at its end that does what Esc does, for the mouse: the
// whole list back, the field gone and the keys with the thumbnails. Input: "c" typed, then a
// click on the cross. The truth is the field, the files counted and where the keys are.
TEST(Keys, TheFiltersCrossClosesIt) {
    MainFixture f(4);
    ASSERT_NE(f.window, nullptr);
    auto* grid = f.find(QStringLiteral("thumbnailGrid"));
    ASSERT_TRUE(waitUntil([&] { return grid->property("activeFocus").toBool(); }));
    QObject* filter = f.find(QStringLiteral("browserFilter"));
    auto* field = filter->property("field").value<QQuickItem*>();
    QTest::keyClick(f.window, Qt::Key_Slash);
    QTest::keyClick(f.window, Qt::Key_C);
    ASSERT_EQ(f.context->fileCount(), 1);
    auto* cross = filter->findChild<QQuickItem*>(QStringLiteral("filterClose"));
    ASSERT_NE(cross, nullptr);
    ASSERT_TRUE(cross->isVisible());
    QTest::mouseClick(f.window, Qt::LeftButton, Qt::NoModifier, cross->mapToScene(QPointF(cross->width() / 2, cross->height() / 2)).toPoint());
    EXPECT_FALSE(field->isVisible());
    EXPECT_EQ(f.context->fileCount(), 4);
    EXPECT_TRUE(grid->property("activeFocus").toBool());
}

// Why: Ctrl+Q quits on every system. It was StandardKey.Quit, which Qt leaves without keys on
// Windows, so there it did nothing. Input: Ctrl+Q in the browser. The truth is the window
// closed.
TEST(Keys, CtrlQQuitsOnEverySystem) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(f.window->isVisible());
    QTest::keyClick(f.window, Qt::Key_Q, Qt::ControlModifier);
    EXPECT_TRUE(waitUntil([&] { return !f.window->isVisible(); }));
}

namespace {

// The global preference for one test, put back after it.
struct EscapeChoice {
    QString before = iv::Preferences::instance()->escapeAction();
    explicit EscapeChoice(const char* choice) { iv::Preferences::instance()->setEscapeAction(QString::fromLatin1(choice)); }
    ~EscapeChoice() { iv::Preferences::instance()->setEscapeAction(before); }
};

// Four images, the program started on b.jpg as a file manager starts it.
std::unique_ptr<MainFixture> startedOnFile() {
    return std::make_unique<MainFixture>([](const QTemporaryDir& dir) {
        for (const char* name : {"a.jpg", "b.jpg", "c.jpg", "d.jpg"}) {
            writeJpeg(dir.filePath(QString::fromLatin1(name)));
        }
    }, QStringLiteral("b.jpg"));
}

}  // namespace

// Why: opened on a picture, as from a file manager, the program shows it at once, and by
// default Esc closes the window, back to where the picture was chosen; once the browser has
// been shown, Esc from the viewer returns to it instead. Input: started on b.jpg; Esc; then,
// started again, Return to the browser, Return to the viewer and Esc. Truth: viewing at the
// start, the window closed, and back in the browser.
TEST(Keys, StartedOnAPictureEscClosesUntilTheBrowserIsShown) {
    EscapeChoice choice("auto");
    {
        auto f = startedOnFile();
        ASSERT_NE(f->window, nullptr);
        EXPECT_TRUE(f->window->property("viewing").toBool()) << "the picture, not the browser";
        EXPECT_EQ(f->context->currentName(), QStringLiteral("b.jpg"));
        QTest::keyClick(f->window, Qt::Key_Escape);
        EXPECT_TRUE(waitUntil([&] { return !f->window->isVisible(); }));
    }
    auto f = startedOnFile();
    ASSERT_NE(f->window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return f->context->fileCount() == 4; }));
    QTest::keyClick(f->window, Qt::Key_Return);
    ASSERT_FALSE(f->window->property("viewing").toBool());
    QTest::keyClick(f->window, Qt::Key_Return);
    ASSERT_TRUE(f->window->property("viewing").toBool());
    QTest::keyClick(f->window, Qt::Key_Escape);
    EXPECT_FALSE(f->window->property("viewing").toBool());
    EXPECT_TRUE(f->window->isVisible());
}

// Why: the other two choices: "browser" keeps Esc going back even when started on a picture,
// and "close" closes even when started on a folder. Esc in the browser never closes. Input:
// each choice with the start it overrides. Truth: viewing and whether the window is shown.
TEST(Keys, TheEscapeChoiceOverridesHowItWasStarted) {
    {
        EscapeChoice choice("browser");
        auto f = startedOnFile();
        ASSERT_NE(f->window, nullptr);
        QTest::keyClick(f->window, Qt::Key_Escape);
        EXPECT_FALSE(f->window->property("viewing").toBool());
        EXPECT_TRUE(f->window->isVisible());
    }
    EscapeChoice choice("close");
    MainFixture f(2);
    ASSERT_NE(f.window, nullptr);
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(f.window->isVisible()) << "Esc in the browser does nothing";
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_TRUE(f.window->property("viewing").toBool());
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !f.window->isVisible(); }));
}

// Why: Esc ends a tool before anything else, so a window started on a picture is not closed
// from under a crop. Input: started on b.jpg, Crop started, Esc. Truth: the crop ended, the
// window still shown and viewing.
TEST(Keys, EscEndsAToolBeforeItCloses) {
    EscapeChoice choice("auto");
    auto f = startedOnFile();
    ASSERT_NE(f->window, nullptr);
    auto* image = f->window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));
    QTest::keyClick(f->window, Qt::Key_X);
    ASSERT_TRUE(waitUntil([&] { return f->window->property("cropping").toBool(); }));
    QTest::keyClick(f->window, Qt::Key_Escape);
    EXPECT_FALSE(f->window->property("cropping").toBool());
    EXPECT_TRUE(f->window->isVisible());
    EXPECT_TRUE(f->window->property("viewing").toBool());
}

// Why: revealing a folder in the tree reads every folder above it on this thread, which slowed
// the start. Started on a picture the tree is hidden behind the viewer, so it waits until the
// browser is shown. Input: started on b.jpg, the picture shown and the window drawn, then
// Return to the browser. Truth: the tree's revealedPath, empty while viewing and the folder after.
TEST(Start, OnAPictureTheFolderTreeWaitsForTheBrowser) {
    auto f = startedOnFile();
    ASSERT_NE(f->window, nullptr);
    auto* image = f->window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));
    ASSERT_TRUE(waitUntil([&] { return f->window->property("windowDrawn").toBool(); }));
    QObject* tree = f->find(QStringLiteral("folderTree"));
    ASSERT_NE(tree, nullptr);
    EXPECT_EQ(tree->property("revealedPath").toString(), QString()) << "nothing read behind the viewer";
    QTest::keyClick(f->window, Qt::Key_Return);
    ASSERT_FALSE(f->window->property("viewing").toBool());
    EXPECT_EQ(tree->property("revealedPath").toString(), f->context->directory());
}

// Why: started on a folder, the tree still reveals it, only after the window has drawn its first
// content. Input: the program started on a folder. Truth: windowDrawn turns true and the tree's
// revealedPath is the folder.
TEST(Start, OnAFolderTheTreeRevealsItOnceTheWindowIsDrawn) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    EXPECT_TRUE(waitUntil([&] { return f.window->property("windowDrawn").toBool(); }));
    QObject* tree = f.find(QStringLiteral("folderTree"));
    ASSERT_NE(tree, nullptr);
    EXPECT_TRUE(waitUntil([&] { return tree->property("revealedPath").toString() == f.context->directory(); }));
}

TEST(Keys, WindowShortcutsStillWorkWhileThePanesHaveTheKeys) {
    MainFixture f(1, {QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    const QString sub = f.dir.filePath(QStringLiteral("sub"));
    f.context->openPath(sub);
    ASSERT_TRUE(waitUntil([&] { return f.context->directory() == sub; }));
    ASSERT_TRUE(f.find(QStringLiteral("thumbnailGrid"))->property("activeFocus").toBool());
    QTest::keyClick(f.window, Qt::Key_Left, Qt::AltModifier);
    EXPECT_TRUE(waitUntil([&] { return f.context->directory() == f.dir.path(); })) << "Alt+Left from the thumbnails";
    qobject_cast<QQuickItem*>(f.find(QStringLiteral("folderTree")))->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_Right, Qt::AltModifier);
    EXPECT_TRUE(waitUntil([&] { return f.context->directory() == sub; })) << "Alt+Right from the tree";
}

TEST(Keys, TheTreeMovesBetweenFoldersAsAFileManagerDoes) {
    MainFixture f(1, {QStringLiteral("one/deep"), QStringLiteral("two")});
    ASSERT_NE(f.window, nullptr);
    const QString root = f.dir.path();
    auto* tree = qobject_cast<QQuickItem*>(f.find(QStringLiteral("folderTree")));
    ASSERT_NE(tree, nullptr);
    const auto key = [&](Qt::Key k, const QString& expected) {
        QTest::keyClick(f.window, k);
        return waitUntil([&] { return f.context->directory() == expected; });
    };
    auto* model = qobject_cast<iv::DirectoryTreeModel*>(tree->property("model").value<QObject*>());
    const auto rowOf = [&](const QString& path) {
        int row = -1;
        QMetaObject::invokeMethod(tree, "rowAtIndex", Q_RETURN_ARG(int, row), Q_ARG(QModelIndex, model->indexForPath(path)));
        return row;
    };
    const auto isExpanded = [&](const QString& path) {
        const int row = rowOf(path);
        bool open = false;
        QMetaObject::invokeMethod(tree, "isExpanded", Q_RETURN_ARG(bool, open), Q_ARG(int, row));
        return open;
    };
    const QString one = root + QStringLiteral("/one");
    // The model lists folders in the background.
    // And the tree active, having revealed the folder: it does so only after the window's first
    // frame, which may come after the rows are listed, and would then unfold the folder moved
    // to. And its row count caught up with them, which the keys go by. Focused only now, as
    // while the test waits, the window's start focuses the page.
    const QString two = root + QStringLiteral("/two");
    ASSERT_TRUE(waitUntil([&] {
        return tree->property("active").toBool() && tree->property("revealedPath").toString() == root
                && isExpanded(root) && rowOf(one) > rowOf(root) && rowOf(two) > rowOf(one)
                && tree->property("rows").toInt() > rowOf(two);
    }));
    tree->forceActiveFocus();
    EXPECT_TRUE(key(Qt::Key_Down, one));
    EXPECT_FALSE(isExpanded(one)) << "moving does not unfold";
    EXPECT_TRUE(key(Qt::Key_Down, root + QStringLiteral("/two"))) << "so the next is beside it, not in it";
    EXPECT_TRUE(key(Qt::Key_Up, one));
    QTest::keyClick(f.window, Qt::Key_Right);
    EXPECT_TRUE(waitUntil([&] { return isExpanded(one); })) << "Right unfolds";
    ASSERT_TRUE(waitUntil([&] { return rowOf(one + QStringLiteral("/deep")) > rowOf(one); })) << "its subfolders are listed";
    EXPECT_TRUE(key(Qt::Key_Right, one + QStringLiteral("/deep"))) << "then goes in";
    EXPECT_TRUE(key(Qt::Key_Left, one)) << "Left on a closed folder goes to its parent";
    QTest::keyClick(f.window, Qt::Key_Left);
    EXPECT_TRUE(waitUntil([&] { return !isExpanded(one); })) << "and folds an open one";
    EXPECT_EQ(f.context->directory(), one);
    EXPECT_TRUE(key(Qt::Key_Backspace, root));
    EXPECT_TRUE(tree->hasActiveFocus());
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_TRUE(f.find(QStringLiteral("thumbnailGrid"))->property("activeFocus").toBool()) << "Enter goes to the files";
}

TEST(Keys, RenameAndDeleteInTheTreeAreForTheFolder) {
    MainFixture f(2, {QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    const QString folder = f.dir.filePath(QStringLiteral("sub"));
    writeJpeg(folder + QStringLiteral("/x.jpg"));
    f.context->openPath(folder);
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 1; }));
    f.context->setCurrentIndex(0);
    auto* tree = qobject_cast<QQuickItem*>(f.find(QStringLiteral("folderTree")));
    tree->forceActiveFocus();

    QTest::keyClick(f.window, Qt::Key_F2);
    QObject* names = f.action(QStringLiteral("nameDialog"));
    ASSERT_TRUE(waitUntil([&] { return names->property("opened").toBool(); }));
    EXPECT_EQ(names->property("title").toString(), QStringLiteral("Rename Folder"));
    EXPECT_EQ(names->property("initialText").toString(), QStringLiteral("sub"));
    QTest::keyClick(f.window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !names->property("visible").toBool(); }));
    EXPECT_TRUE(tree->hasActiveFocus()) << "the keys come back to the tree";

    QTest::keyClick(f.window, Qt::Key_Delete);
    QObject* trash = f.action(QStringLiteral("trashFolderDialog"));
    ASSERT_NE(trash, nullptr);
    EXPECT_TRUE(waitUntil([&] { return trash->property("opened").toBool(); })) << "it asks about the folder";
    QTest::keyClick(f.window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !trash->property("visible").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Delete, Qt::ShiftModifier);
    waitUntil([] { return false; }, 200);
    EXPECT_TRUE(QFile::exists(folder + QStringLiteral("/x.jpg"))) << "Shift+Del does not delete the files of the folder";
}

// Why: retained selections in two panes must not make Delete's target ambiguous.
// Input: a temporary folder containing one file, focus moved tree -> path -> toolbar
// -> thumbnails. Frames must follow the keys without resizing; Delete asks
// about the folder, edits text, does nothing, then trashes only the selected file.
TEST(Keys, DeleteFollowsThePaneFrameAndTextEditingNeverTrashesFiles) {
    MainFixture f(1, QStringList{QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    const QString folder = f.dir.filePath(QStringLiteral("sub"));
    const QString file = folder + QStringLiteral("/image.jpg");
    writeJpeg(file);
    ASSERT_TRUE(QFile::exists(file));
    f.context->openPath(folder);
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 1; }))
        << "directory=" << f.context->directory().toStdString() << " files=" << f.context->fileCount()
        << " expected=" << folder.toStdString() << " disk=" << QDir(folder).entryList(QDir::Files).join(",").toStdString()
        << " exists=" << QFile::exists(file);
    f.context->setCurrentIndex(0);
    auto* tree = qobject_cast<QQuickItem*>(f.find("folderTree"));
    auto* grid = qobject_cast<QQuickItem*>(f.find("thumbnailGrid"));
    auto* foldersFrame = qobject_cast<QQuickItem*>(f.find("foldersFrame"));
    auto* filesFrame = qobject_cast<QQuickItem*>(f.find("thumbnailsFrame"));
    ASSERT_NE(tree, nullptr);
    ASSERT_NE(grid, nullptr);
    ASSERT_NE(foldersFrame, nullptr);
    ASSERT_NE(filesFrame, nullptr);
    const QSizeF size = filesFrame->size();
    tree->forceActiveFocus();
    EXPECT_TRUE(foldersFrame->property("focused").toBool());
    EXPECT_FALSE(filesFrame->property("focused").toBool());
    QTest::keyClick(f.window, Qt::Key_Delete);
    auto* question = f.action(QStringLiteral("trashFolderDialog"));
    ASSERT_TRUE(waitUntil([&] { return question->property("opened").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Escape);
    ASSERT_TRUE(waitUntil([&] { return !question->property("visible").toBool(); }));
    EXPECT_TRUE(QFile::exists(file));

    QTest::keyClick(f.window, Qt::Key_L, Qt::ControlModifier);
    ASSERT_TRUE(f.window->property("typing").toBool());
    EXPECT_FALSE(foldersFrame->property("focused").toBool());
    EXPECT_FALSE(filesFrame->property("focused").toBool());
    QTest::keyClick(f.window, Qt::Key_Delete);
    EXPECT_EQ(f.find("pathBar")->property("editText").toString(), QString());
    EXPECT_TRUE(QFile::exists(file));
    QTest::keyClick(f.window, Qt::Key_Escape);

    auto* toolbarButton = qobject_cast<QQuickItem*>(f.find("modeButton"));
    ASSERT_NE(toolbarButton, nullptr);
    toolbarButton->forceActiveFocus();
    EXPECT_FALSE(filesFrame->property("focused").toBool());
    QTest::keyClick(f.window, Qt::Key_Delete);
    QTest::keyClick(f.window, Qt::Key_Delete, Qt::ShiftModifier);
    EXPECT_TRUE(QFile::exists(file));
    auto* permanent = f.find("permanentDeleteDialog");
    ASSERT_NE(permanent, nullptr);
    EXPECT_FALSE(permanent->property("opened").toBool());

    grid->forceActiveFocus();
    EXPECT_TRUE(filesFrame->property("focused").toBool());
    EXPECT_FALSE(foldersFrame->property("focused").toBool());
    EXPECT_EQ(filesFrame->size(), size) << "focus changes paint, not layout";
    QTest::keyClick(f.window, Qt::Key_Delete);
    ASSERT_TRUE(waitUntil([&] { return !QFile::exists(file); }));
    EXPECT_TRUE(QDir(folder).exists()) << "the folder was not the target";
    EXPECT_EQ(f.warnings, QStringList());
}

// Why: Show Hidden Folders is one switch, under Ctrl+H, kept between sessions, which every
// listing follows. Input: the window on a folder with a hidden subfolder. The truth is the
// menu action, the saved setting and the browser's folder count.
TEST(Main, CtrlHShowsHiddenFoldersAndKeepsIt) {
    MainFixture f([](const QTemporaryDir& dir) {
        writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
        ASSERT_TRUE(QDir(dir.path()).mkpath(QStringLiteral(".hidden")));
        hideOnWindows(dir.filePath(QStringLiteral(".hidden")));
    }, QString());
    ASSERT_NE(f.window, nullptr);
    QObject* settings = f.engine.singletonInstance<QObject*>("ImageViewer", "Preferences");
    ASSERT_NE(settings, nullptr);
    ASSERT_FALSE(settings->property("showHiddenFolders").toBool());
    ASSERT_TRUE(waitUntil([&] { return f.context->summary().startsWith(QStringLiteral("0 directories")); }))
        << f.context->summary().toStdString();

    QTest::keyClick(f.window, Qt::Key_H, Qt::ControlModifier);
    EXPECT_TRUE(settings->property("showHiddenFolders").toBool());
    EXPECT_TRUE(f.context->showHiddenFolders());
    EXPECT_TRUE(waitUntil([&] { return f.context->summary().startsWith(QStringLiteral("1 directory")); }))
        << f.context->summary().toStdString();

    QTest::keyClick(f.window, Qt::Key_H, Qt::ControlModifier);
    EXPECT_FALSE(settings->property("showHiddenFolders").toBool());
    EXPECT_FALSE(f.context->showHiddenFolders());
}

// Why: Auto Contrast is one toggle that stays as it is set: turned on, the next images have it
// too, and turned off, they do not, with no second button to keep it. The button is lit
// while the image shown has it. Input: two dim 16-bit gray images, which load without it,
// stepped between. The truth is the view's auto contrast, the button's state and the setting
// that is kept between sessions.
TEST(Main, AutoContrastStaysAsItIsSetForTheNextImages) {
    MainFixture f([](const QTemporaryDir& dir) {
        TiffImage gray;
        gray.width = 100;
        gray.height = 100;
        gray.bits = 16;
        gray.samples = 1;
        gray.pixel = [](int x, int) { return x < 50 ? Rgb{2, 2, 2} : Rgb{4, 4, 4}; };
        iv::test::writeTiff(QFileInfo(dir.filePath(QStringLiteral("a.tif"))).filesystemFilePath(), {gray});
        iv::test::writeTiff(QFileInfo(dir.filePath(QStringLiteral("b.tif"))).filesystemFilePath(), {gray});
    }, QStringLiteral("a.tif"));
    ASSERT_NE(f.window, nullptr);
    auto* view = f.window->property("activeView").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(waitUntil([&] { return view->contrastAdjustable(); }));
    QObject* button = f.find(QStringLiteral("autoContrastButton"));
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(f.find(QStringLiteral("keepAutoContrastButton")), nullptr) << "no second button";
    ASSERT_FALSE(view->autoContrast());
    EXPECT_FALSE(button->property("checked").toBool());

    QMetaObject::invokeMethod(button, "click");
    EXPECT_TRUE(view->autoContrast());
    EXPECT_TRUE(button->property("checked").toBool());
    EXPECT_TRUE(view->keepAutoContrast());
    QTest::keyClick(f.window, Qt::Key_Right);
    ASSERT_TRUE(waitUntil([&] { return view->source().endsWith(QStringLiteral("b.tif")) && view->contrastAdjustable(); }));
    EXPECT_TRUE(view->autoContrast()) << "on for the next image";
    EXPECT_TRUE(button->property("checked").toBool());

    QMetaObject::invokeMethod(button, "click");
    EXPECT_FALSE(view->autoContrast());
    EXPECT_FALSE(view->keepAutoContrast());
    QTest::keyClick(f.window, Qt::Key_Left);
    ASSERT_TRUE(waitUntil([&] { return view->source().endsWith(QStringLiteral("a.tif")) && view->contrastAdjustable(); }));
    EXPECT_FALSE(view->autoContrast()) << "off for the next image";
    EXPECT_FALSE(button->property("checked").toBool());
}

TEST(Main, AboutListsWhatItIsBuiltWithAndTheLicenceTextsWhenInstalled) {
    QCoreApplication::setApplicationVersion(QStringLiteral("1.2.3"));
    {
        MainFixture f(0);
        ASSERT_NE(f.window, nullptr);
        QObject* dialog = f.find(QStringLiteral("aboutDialog"));
        ASSERT_NE(dialog, nullptr);
        QMetaObject::invokeMethod(dialog, "open");
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        EXPECT_EQ(f.find(QStringLiteral("aboutVersion"))->property("text").toString(), QStringLiteral("Version 1.2.3"));
        EXPECT_TRUE(f.find(QStringLiteral("aboutOk"))->property("highlighted").toBool()) << "what Enter presses";
        // Without the installer's folder, as in a build folder, there is nothing to open.
        EXPECT_FALSE(f.find(QStringLiteral("licenceTextsButton"))->property("visible").toBool());

        QVariant text;
        QMetaObject::invokeMethod(dialog, "plainText", Q_RETURN_ARG(QVariant, text));
        const QString copied = text.toString();
        EXPECT_TRUE(copied.startsWith(QStringLiteral("Image Viewer 1.2.3\n"))) << copied.toStdString();
        EXPECT_TRUE(copied.contains(QStringLiteral("\nQt ") + QString::fromLatin1(qVersion()) + QStringLiteral(" (LGPL-3.0)")));
        EXPECT_TRUE(copied.contains(QStringLiteral("\nLittle CMS ")));
        EXPECT_TRUE(copied.contains(QStringLiteral("\nInter typeface 4.1 (SIL OFL 1.1)")));
        QTest::keyClick(f.window, Qt::Key_Return);
        EXPECT_TRUE(waitUntil([&] { return !dialog->property("visible").toBool(); }));
        EXPECT_EQ(f.warnings, QStringList());
    }
    QTemporaryDir licences;
    iv::AppInfo::setLicencesFolderForTesting(licences.path());
    {
        MainFixture f(0);
        ASSERT_NE(f.window, nullptr);
        QObject* dialog = f.find(QStringLiteral("aboutDialog"));
        QMetaObject::invokeMethod(dialog, "open");
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        EXPECT_TRUE(f.find(QStringLiteral("licenceTextsButton"))->property("visible").toBool());
    }
    iv::AppInfo::setLicencesFolderForTesting({});
    QCoreApplication::setApplicationVersion({});
}

// Why: the Windows installer puts the licence texts beside the program, and the AppImage in the
// usual Linux place, share/imageviewer/licenses beside bin. Input: a program folder with neither,
// with the Linux one, and with both. The truth: none found, then the Linux one, then the one
// beside the program first.
// Why: on Linux a window shows the program's icon only if the program gives one, unless the
// desktop finds an installed desktop entry; the AppImage and the Windows build had theirs, the
// running program did not. Input: the icon drawn from the picture the installers use. Truth:
// every size window managers ask for, each with the picture in it, not blank.
TEST(AppInfo, ProgramIconComesAtTheSizesWindowManagersAskFor) {
    const QIcon icon = iv::AppInfo::programIcon();
    ASSERT_FALSE(icon.isNull()) << "the picture is in the resources";
    const QList<QSize> sizes = icon.availableSizes();
    for (const int size : {16, 32, 48, 256}) {
        EXPECT_TRUE(sizes.contains(QSize(size, size))) << size;
    }
    const QImage image = icon.pixmap(QSize(64, 64)).toImage();
    int drawn = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            drawn += qAlpha(image.pixel(x, y)) > 0 ? 1 : 0;
        }
    }
    EXPECT_GT(drawn, 64 * 64 / 20) << "the picture is drawn, not left transparent";
}

#ifndef Q_OS_WIN
// Why: Qt registers the desktop file name with the desktop portal, which warns when no desktop
// entry of that name is installed, as when the program runs from a build folder or an AppImage
// not installed. So the name is given only when the entry is where desktops look. Input: the
// tests' own data folders, without the entry, then with it in the applications folder. The
// truth is the name: none, then imageviewer.
TEST(AppInfo, TheDesktopEntryIsNamedOnlyWhenInstalled) {
    const QByteArray dirs = qgetenv("XDG_DATA_DIRS");
    QTemporaryDir system;
    qputenv("XDG_DATA_DIRS", system.path().toLocal8Bit());  // not the machine's own entries
    const QString applications = qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/applications");
    const QString entry = applications + QStringLiteral("/imageviewer.desktop");
    QFile::remove(entry);
    EXPECT_EQ(iv::AppInfo::installedDesktopEntry(), QString());

    ASSERT_TRUE(QDir().mkpath(applications));
    touchFile(entry);
    EXPECT_EQ(iv::AppInfo::installedDesktopEntry(), QStringLiteral("imageviewer"));
    QFile::remove(entry);
    if (dirs.isNull()) {
        qunsetenv("XDG_DATA_DIRS");
    } else {
        qputenv("XDG_DATA_DIRS", dirs);
    }
}
#endif

TEST(AboutDialog, LicenceTextsAreFoundBesideTheProgramOrInShare) {
    QTemporaryDir root;
    const QString bin = root.filePath(QStringLiteral("usr/bin"));
    ASSERT_TRUE(QDir().mkpath(bin));
    EXPECT_EQ(iv::AppInfo::licencesFolderFor(bin), QString());
    const QString shared = root.filePath(QStringLiteral("usr/share/imageviewer/licenses"));
    ASSERT_TRUE(QDir().mkpath(shared));
    EXPECT_EQ(iv::AppInfo::licencesFolderFor(bin), QDir::cleanPath(shared));
    ASSERT_TRUE(QDir().mkpath(bin + QStringLiteral("/licenses")));
    EXPECT_EQ(iv::AppInfo::licencesFolderFor(bin), QDir::cleanPath(bin + QStringLiteral("/licenses")));
}

// Why: Enter and Esc are one rule for every tool, kept by the page, not a shortcut per tool.
// Input: the window showing a picture, each tool started in turn. The truth is the window's
// own state: Esc leaves the tool and stays on the image, Enter applies an edit and stays too,
// and Enter in a field of the tool's panel is the field's, so the tool goes on.
TEST(Main, EnterAppliesAndEscLeavesWhicheverToolIsAtWork) {
    MainFixture f([](const QTemporaryDir& dir) { writeTiltedJpeg(dir); }, QStringLiteral("tilted.jpg"));
    ASSERT_NE(f.window, nullptr);
    auto* image = f.window->property("activeView").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 400; }));
    auto* adjust = f.window->findChild<QQuickItem*>(QStringLiteral("adjustPanel"));
    auto* straighten = f.window->findChild<QQuickItem*>(QStringLiteral("straightenPanel"));
    ASSERT_NE(adjust, nullptr);
    ASSERT_NE(straighten, nullptr);
    QQuickItem* page = adjust->parentItem();

    for (const char* start : {"startCrop", "startStraighten", "startAdjust", "startAnnotate", "startProbe"}) {
        QMetaObject::invokeMethod(page, start);
        ASSERT_TRUE(f.window->property("toolActive").toBool()) << start;
        QTest::keyClick(f.window, Qt::Key_Escape);
        EXPECT_FALSE(f.window->property("toolActive").toBool()) << start;
        EXPECT_TRUE(f.window->property("viewing").toBool()) << start;
    }
    EXPECT_FALSE(image->modified());

    // A field with the keys keeps Enter.
    QMetaObject::invokeMethod(page, "startStraighten");
    QQuickItem* field = nullptr;
    // The panel slides in, and its fields show only once it is in view.
    waitUntil([&] {
        for (QQuickItem* item : straighten->findChildren<QQuickItem*>()) {
            if (item->inherits("QQuickTextField") && item->isVisible()) {
                field = item;
                return true;
            }
        }
        return false;
    });
    ASSERT_NE(field, nullptr);
    field->forceActiveFocus();
    ASSERT_TRUE(straighten->property("editing").toBool());
    EXPECT_FALSE(page->property("enterApplies").toBool());
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_TRUE(f.window->property("straightening").toBool());
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_FALSE(f.window->property("toolActive").toBool());

    // Enter applies, and does not go on to leave the image.
    QMetaObject::invokeMethod(page, "startAdjust");
    adjust->setProperty("midtones", 1.5);
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_FALSE(f.window->property("toolActive").toBool());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->modified(); }));
    EXPECT_TRUE(f.window->property("viewing").toBool());
}

// Why: the colours are worked out from a few choices, and changing one must reach everything
// bound to Theme at once, Fusion's palette included, with no page doing anything. Input: the
// main window, its hue turned from willow to a blue. The truth is Theme's window colour, the
// window's own palette, and that the willow comes back with the hue.
// Why: probing is a tool at work, as cropping is, not an option to tick, so the Edit menu shows
// no box for it; the toolbar's Probe is down while it is at work. Input: the main window. The
// truth is the action behind the toolbar's Probe: not checkable.
TEST(Main, TheProbeIsAToolAndNotAnOptionToTick) {
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    QObject* button = f.find(QStringLiteral("probeButton"));
    ASSERT_NE(button, nullptr);
    QObject* action = button->property("action").value<QObject*>();
    ASSERT_NE(action, nullptr);
    EXPECT_FALSE(action->property("checkable").toBool());
}

// Why: a dialog in a window of its own does not inherit the main window's palette, and a role
// it lacks comes from the system theme (white menus on a light desktop). The roles are the
// application's, so any window has them. Input: a bare window with a button, apart from the
// main window, and a change of hue. The truth is the window's palette against Theme, at once.
TEST(Main, AWindowOfItsOwnHasTheThemesColours) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        Window {
            width: 200; height: 100; visible: true
            property color expected: Theme.window
            property color expectedHighlight: Theme.highlight
            property alias button: button
            Button { id: button; text: "Save" }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr);
    auto* button = root->property("button").value<QQuickItem*>();
    const auto paletteColour = [&](const char* role) {
        return button->property("palette").value<QObject*>()->property(role).value<QColor>();
    };
    EXPECT_EQ(paletteColour("window"), root->property("expected").value<QColor>());
    EXPECT_EQ(paletteColour("highlight"), root->property("expectedHighlight").value<QColor>());

    auto* palette = engine.singletonInstance<iv::ThemePalette*>("ImageViewer", "ThemePalette");
    const double willow = palette->hue();
    palette->setHue(250);
    QCoreApplication::processEvents();
    EXPECT_EQ(paletteColour("window"), root->property("expected").value<QColor>()) << "followed at once";
    EXPECT_EQ(paletteColour("highlight"), root->property("expectedHighlight").value<QColor>()) << "accent followed at once";
    EXPECT_GT(paletteColour("highlight").blue(), paletteColour("highlight").green());
    EXPECT_EQ(paletteColour("window").blue(), paletteColour("window").green()) << "default surface stays neutral";
    palette->setHue(willow);
}

// Why: hue changes must reach accents immediately without tinting neutral default surfaces.
// An explicitly chosen surface tint must still propagate to the window and reset cleanly.
TEST(Main, ChangingTheHueRecoloursAccentsAndOnlyTintsSurfacesWhenChosen) {
    MainFixture f(0);
    ASSERT_NE(f.window, nullptr);
    auto* palette = f.engine.singletonInstance<iv::ThemePalette*>("ImageViewer", "ThemePalette");
    QObject* theme = f.engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    ASSERT_NE(palette, nullptr);
    ASSERT_NE(theme, nullptr);
    const double willow = palette->hue();
    const QColor before = theme->property("window").value<QColor>();
    const QColor accentBefore = theme->property("accent").value<QColor>();
    EXPECT_EQ(before.green(), before.blue()) << "default surfaces are neutral";
    EXPECT_GT(accentBefore.green(), accentBefore.blue()) << "willow accent is green";
    EXPECT_EQ(f.window->color(), before) << "the window is painted in it";

    palette->setHue(250);
    EXPECT_EQ(theme->property("window").value<QColor>(), before);
    EXPECT_NE(theme->property("accent").value<QColor>(), accentBefore);
    const double originalTint = palette->surfaceChroma();
    palette->setSurfaceChroma(0.014);
    const QColor blue = theme->property("window").value<QColor>();
    EXPECT_GT(blue.blue(), blue.green());
    EXPECT_EQ(f.window->color(), blue) << "followed by the binding alone";

    palette->setHue(willow);
    palette->setSurfaceChroma(originalTint);
    EXPECT_EQ(theme->property("window").value<QColor>(), before);
    EXPECT_EQ(f.warnings, QStringList());
}

// Why: the window's depth decides the dither step, and 10 bits are asked for by name only.
// Input: surface formats as drivers report them and values of IV_OUTPUT_BITS. The truth is the
// least of the three colour channels, and 8 where a format gives no sizes. About names the API,
// to show whether OpenGL was taken.
TEST(DisplayOutput, ReadsTheLeastColourChannelAndAsksOnlyForTen) {
    QSurfaceFormat format;
    EXPECT_EQ(iv::outputBits(format), 8) << "no sizes given";
    format.setRedBufferSize(10);
    format.setGreenBufferSize(10);
    format.setBlueBufferSize(10);
    EXPECT_EQ(iv::outputBits(format), 10);
    format.setBlueBufferSize(8);
    EXPECT_EQ(iv::outputBits(format), 8);

    EXPECT_EQ(iv::requestedOutputBits("10"), 10);
    EXPECT_EQ(iv::requestedOutputBits(" 10\n"), 10);
    EXPECT_EQ(iv::requestedOutputBits(""), 8);
    EXPECT_EQ(iv::requestedOutputBits("12"), 8) << "nothing Qt Quick could give";

    EXPECT_EQ(iv::graphicsApiName(QSGRendererInterface::OpenGL), QStringLiteral("OpenGL"));
    EXPECT_EQ(iv::graphicsApiName(QSGRendererInterface::Direct3D11), QStringLiteral("Direct3D 11"));
}

// Why: the last pass dithers by one step of the window's output, and IV_NO_DITHER=1 turns that
// off to show whether 10 bits arrive. Input: the window offscreen, which has 8 bits, with and
// without the variable. The truth is ViewSettings.ditherStep and the line in About.
TEST(Main, DithersByOneStepOfTheOutputUnlessTurnedOff) {
    const auto check = [](double step, const QString& about) {
        MainFixture f(0);
        ASSERT_NE(f.window, nullptr);
        QObject* settings = f.engine.singletonInstance<QObject*>("ImageViewer", "ViewSettings");
        ASSERT_NE(settings, nullptr);
        EXPECT_EQ(settings->property("outputBits").toInt(), 8);
        EXPECT_DOUBLE_EQ(settings->property("ditherStep").toDouble(), step);
        QObject* dialog = f.find(QStringLiteral("aboutDialog"));
        ASSERT_NE(dialog, nullptr);
        QMetaObject::invokeMethod(dialog, "open");
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        const QString shown = f.find(QStringLiteral("aboutOutput"))->property("text").toString();
        EXPECT_TRUE(shown.startsWith(QStringLiteral("Display output: ")) && shown.endsWith(about)) << shown.toStdString();
        EXPECT_EQ(f.warnings, QStringList());
    };
    check(1.0 / 255, QStringLiteral("8 bits per channel, dithered"));
    qputenv("IV_NO_DITHER", "1");
    check(0, QStringLiteral("8 bits per channel, not dithered"));
    qunsetenv("IV_NO_DITHER");
}

// Why: the open dialog's list of image types used to be written out in QML and missed formats
// the program had learnt to read. Input: the main window's open dialog. The truth: its image
// types are those core reads, among them the read-only BMP, GIF, TGA and Netpbm.
TEST(Main, TheOpenDialogOffersEveryFormatItReads) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    auto* dialog = f.find(QStringLiteral("openDialog"));
    ASSERT_NE(dialog, nullptr);
    const QVariantList types = dialog->property("types").toList();
    ASSERT_FALSE(types.isEmpty());
    const QStringList extensions = types.first().toMap().value(QStringLiteral("extensions")).toStringList();
    EXPECT_EQ(extensions, BrowseContext::imageExtensions());
    for (const char* wanted : {"jpg", "bmp", "gif", "tga", "pgm", "pfm"}) {
        EXPECT_TRUE(extensions.contains(QLatin1String(wanted))) << wanted;
    }
}

// Why: a dialog in a window of its own is a transient child of the main window, and Qt counts
// the main window as active while it has the keys, so the main window's shortcuts used to fire
// too: Escape in the save dialog left the image and asked about unsaved changes, below it.
// Input: the large view showing an image, the save dialog open over it. The truth: Escape, Enter
// and a menu key (F11) in the dialog reach the dialog only, the main window still shows the
// image, and once the dialog is closed Escape works in the main window again.
TEST(Keys, ADialogWindowKeepsItsKeysFromTheMainWindow) {
    MainFixture f;
    ASSERT_NE(f.window, nullptr);
    f.context->setCurrentIndex(1);
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_TRUE(f.window->property("viewing").toBool());
    auto* dialog = qobject_cast<QQuickWindow*>(f.find(QStringLiteral("saveDialog")));
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(QTest::qWaitForWindowActive(dialog));
    QTest::keyClick(dialog, Qt::Key_Return);
    EXPECT_TRUE(f.window->property("viewing").toBool()) << "Enter in the dialog left the image";
    QTest::keyClick(dialog, Qt::Key_F11);
    EXPECT_FALSE(f.window->windowStates() & Qt::WindowFullScreen) << "a menu key in the dialog acted on the main window";
    QTest::keyClick(dialog, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !dialog->isVisible(); })) << "Escape closes the dialog";
    EXPECT_TRUE(f.window->property("viewing").toBool()) << "Escape in the dialog left the image";
    // The system gives the keys back to the main window; the offscreen platform does not.
    auto* blocker = dialog->findChild<QObject*>(QStringLiteral("keyBlocker"));
    ASSERT_NE(blocker, nullptr);
    EXPECT_FALSE(blocker->property("visible").toBool()) << "the blocker goes with the dialog";
    f.window->requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(f.window));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !f.window->property("viewing").toBool(); }))
        << "once the dialog is closed, the main window has its keys back";
}

// Why: while adjusting, "before" is the picture as it was before the colour preview, and a
// second view holds it. Apply closed the panel but left the split and that picture, which was
// then neither the original nor the result; Cancel already ended it.
// Input: a picture in Adjust, with a change and before and after shown, then Apply. The truth:
// the comparison ends, the second view lets go of its picture, and the change is applied.
TEST(Compare, ApplyingAnAdjustmentEndsBeforeAndAfter) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    ASSERT_EQ(f.page->property("tool").toString(), QStringLiteral("adjust"));
    f.page->findChild<QObject*>(QStringLiteral("adjustPanel"))->setProperty("midtones", 1.5);
    QMetaObject::invokeMethod(f.page, "toggleBeforeAfter");
    ASSERT_EQ(f.comparing(), QStringLiteral("edit"));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));

    QMetaObject::invokeMethod(f.page, "applyTool");
    EXPECT_EQ(f.page->property("tool").toString(), QString());
    EXPECT_EQ(f.comparing(), QString()) << "the split went with the panel";
    EXPECT_EQ(f.other->status(), iv::ImageView::Status::Null) << "and the picture it held";
    EXPECT_TRUE(waitUntil([&] { return f.image->modified(); })) << "the change is applied";
}


// Why: while a tool is open, how before and after are compared is chosen in the window's bar, so
// nothing is left over the picture; the page does what the bar's buttons ask.
// Input: Adjust with a change, each mode in turn, then the original held with one picture.
// Truth: the comparison and its layout for each mode, no buttons over the picture, and the original
// shown alone while held.
TEST(Compare, WhileEditingTheModesComeFromTheBar) {
    QTemporaryDir dir;
    ComparePage f(writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false));
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("sideBySide", false);
    QMetaObject::invokeMethod(f.page, "startAdjust");
    f.page->findChild<QObject*>(QStringLiteral("adjustPanel"))->setProperty("midtones", 1.5);
    const auto mode = [&](const char* name) { QMetaObject::invokeMethod(f.page, "showCompareMode", Q_ARG(QVariant, QString::fromLatin1(name))); };

    mode("over");
    EXPECT_EQ(f.comparing(), QStringLiteral("edit"));
    EXPECT_FALSE(f.page->property("showingSideBySide").toBool());
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    EXPECT_FALSE(f.page->findChild<QQuickItem*>(QStringLiteral("compareButtons"))->isVisible()) << "nothing over the picture";
    mode("side");
    EXPECT_TRUE(f.page->property("showingSideBySide").toBool());
    EXPECT_EQ(f.page->property("compareMode").toString(), QStringLiteral("side"));
    mode("one");
    EXPECT_EQ(f.comparing(), QString());
    EXPECT_EQ(f.page->property("compareMode").toString(), QStringLiteral("one"));
    EXPECT_EQ(f.page->property("tool").toString(), QStringLiteral("adjust")) << "still adjusting";

    f.page->setProperty("holdingOriginal", true);
    EXPECT_EQ(f.comparing(), QStringLiteral("edit"));
    EXPECT_EQ(f.page->property("compareMode").toString(), QStringLiteral("one")) << "held, not chosen";
    f.page->setProperty("holdingOriginal", false);
    EXPECT_EQ(f.comparing(), QString());
    f.page->setProperty("sideBySide", false);
}

// Why: zoomed in and panned, a picture reaches past its half of the room side by side, and its
// frame and shadow, drawn around the whole picture, lay over the other half: a white line and a
// dark band across the other picture. Input: Adjust, side by side, a picture larger than its half
// at 1:1, panned. Truth: the other half looks the same with the frame and shadow as without them;
// and the line between the halves only without a surround, which parts them by itself.
TEST(Compare, SideBySideAPictureDrawsNothingOverTheOther) {
    QTemporaryDir dir;
    // Tall, so that side by side keeps the pictures next to each other.
    ComparePage f(writeGradient(dir, QStringLiteral("a.jpg"), 600, 1600, false));
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("surround", QStringLiteral("gray"));
    const int widthBefore = f.page->property("frameWidth").toInt();
    const bool shadowBefore = f.page->property("frameShadow").toBool();
    f.page->setProperty("frameWidth", 3);
    f.page->setProperty("frameShadow", true);
    QMetaObject::invokeMethod(f.page, "startAdjust");
    QMetaObject::invokeMethod(f.page, "showCompareMode", Q_ARG(QVariant, QStringLiteral("side")));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    f.image->actualSize();
    // Panned as far as it goes to the picture's left edge, which then lies at the view's, and its
    // frame and shadow just outside, over the parting and the other half.
    f.image->panBy(2000, 0);
    if (f.image->imageRect().left() < -1)
        f.image->panBy(-4000, 0);
    ASSERT_GE(f.image->imageRect().left(), -1.0) << "the left edge in view";
    ASSERT_FALSE(f.page->findChild<QQuickItem*>(QStringLiteral("comparisonView"))->property("stacked").toBool());
    waitUntil([] { return false; }, 1000);  // the scroll bars, shown by panning, gone again
    auto* other = f.page->findChild<QQuickItem*>(QStringLiteral("otherSurface"));
    const QRect half = other->mapRectToScene(QRectF(0, 0, other->width(), other->height())).toRect();
    const QImage with = f.view.grabWindow().copy(half);
    f.page->setProperty("frameWidth", 0);
    f.page->setProperty("frameShadow", false);
    waitUntil([] { return false; }, 1000);
    const QImage without = f.view.grabWindow().copy(half);
    EXPECT_TRUE(with == without) << "nothing of the right picture over the left";
    auto* handle = f.page->findChild<QQuickItem*>(QStringLiteral("compareHandle"));
    EXPECT_FALSE(handle->isVisible()) << "the surround parts the pictures, so no line";
    f.page->setProperty("surround", QStringLiteral("room"));
    EXPECT_TRUE(handle->isVisible()) << "pictures touching are parted by the line";

    f.page->setProperty("frameWidth", widthBefore);
    f.page->setProperty("frameShadow", shadowBefore);
    f.page->setProperty("surround", QStringLiteral("room"));
    f.page->setProperty("sideBySide", false);
}

// Why: files are compared in the same three ways as before and after, from the same buttons over
// the pictures; the menu has only Compare Selected. Input: two files compared, each mode chosen
// from the buttons, and in one picture the favourite held. Truth: the layout, the candidate alone
// and named, the comparison going on, the favourite while held, and the choice forgotten at the end.
TEST(Compare, FilesHaveTheThreeModes) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("sideBySide", false);
    QMetaObject::invokeMethod(f.page, "compareSelected", Q_ARG(QVariant, QVariant(QStringList{a, b})));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    auto* modes = f.page->findChild<QQuickItem*>(QStringLiteral("floatingCompareModes"));
    ASSERT_NE(modes, nullptr);
    ASSERT_TRUE(waitUntil([&] { return modes->isVisible() && modes->width() > 0; }));
    const auto click = [&](const char* name) {
        auto* button = modes->findChild<QQuickItem*>(QString::fromLatin1(name));
        QTest::mouseClick(&f.view, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
    };
    auto* hold = modes->findChild<QQuickItem*>(QStringLiteral("modeOriginalButton"));
    EXPECT_TRUE(hold->isVisible());
    EXPECT_FALSE(hold->isEnabled()) << "the favourite is shown already";
    auto* other = f.page->findChild<QQuickItem*>(QStringLiteral("otherSurface"));
    const auto shown = [&](const char* name) { return f.page->findChild<QQuickItem*>(QString::fromLatin1(name))->isVisible(); };

    click("modeSideButton");
    EXPECT_TRUE(f.page->property("showingSideBySide").toBool());
    click("modeOneButton");
    EXPECT_EQ(f.page->property("compareMode").toString(), QStringLiteral("one"));
    EXPECT_EQ(f.comparing(), QStringLiteral("files")) << "still comparing";
    EXPECT_FALSE(f.page->property("showingSideBySide").toBool()) << "one over the other";
    EXPECT_EQ(f.image->property("clipLeft").toDouble(), 0) << "the candidate alone";
    EXPECT_TRUE(shown("compareSecondLabel")) << "named";
    EXPECT_FALSE(shown("compareFirstLabel"));
    EXPECT_FALSE(shown("compareHandle"));
    ASSERT_TRUE(waitUntil([&] { return hold->isEnabled(); }));
    waitUntil([] { return false; }, 200);  // the buttons laid out anew, the eye in its place

    // Held, the favourite instead, named.
    // The window binds holdingOriginal to the button, among the key and others.
    QTest::mousePress(&f.view, Qt::LeftButton, Qt::NoModifier, hold->mapToScene(QPointF(hold->width() / 2, hold->height() / 2)).toPoint());
    EXPECT_TRUE(f.page->property("favouriteHeld").toBool());
    f.page->setProperty("holdingOriginal", true);
    EXPECT_GE(f.page->property("surface").value<QQuickItem*>()->property("clipLeft").toDouble(), f.image->width() - 1);
    EXPECT_TRUE(shown("compareFirstLabel"));
    EXPECT_FALSE(shown("compareSecondLabel"));
    QTest::mouseRelease(&f.view, Qt::LeftButton, Qt::NoModifier, hold->mapToScene(QPointF(hold->width() / 2, hold->height() / 2)).toPoint());
    EXPECT_FALSE(f.page->property("favouriteHeld").toBool());
    f.page->setProperty("holdingOriginal", false);
    EXPECT_EQ(f.comparing(), QStringLiteral("files")) << "letting go keeps comparing";
    EXPECT_TRUE(shown("compareSecondLabel"));
    click("modeOverButton");
    EXPECT_EQ(f.page->property("compareMode").toString(), QStringLiteral("over"));
    EXPECT_TRUE(other->isVisible());
    EXPECT_FALSE(f.page->property("sideBySide").toBool());

    click("modeOneButton");
    QMetaObject::invokeMethod(f.page, "stopCompare");
    EXPECT_FALSE(f.page->property("candidateAlone").toBool()) << "the next comparison starts with both";
}

// Why: the shadow is half transparent, and with before and after over each other both pictures lie
// at one place, so two shadows made the side of the main picture darker than the other.
// Input: Adjust on a gray surround with the shadow, over each other, then side by side.
// Truth: one shadow over each other, from the picture underneath; side by side, each its own.
TEST(Compare, OverEachOtherOneShadowIsDrawn) {
    QTemporaryDir dir;
    ComparePage f(writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false));
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("surround", QStringLiteral("gray"));
    const bool shadowBefore = f.page->property("frameShadow").toBool();
    f.page->setProperty("frameShadow", true);
    QMetaObject::invokeMethod(f.page, "startAdjust");
    QMetaObject::invokeMethod(f.page, "showCompareMode", Q_ARG(QVariant, QStringLiteral("over")));
    ASSERT_TRUE(waitUntil([&] { return f.active(); }));
    auto* top = f.page->findChild<QQuickItem*>(QStringLiteral("otherSurface"));
    auto* main = f.page->property("surface").value<QQuickItem*>();
    ASSERT_NE(main, nullptr);
    EXPECT_TRUE(top->property("shadow").toBool()) << "the picture underneath";
    EXPECT_FALSE(main->property("shadow").toBool()) << "not a second time over it";

    QMetaObject::invokeMethod(f.page, "showCompareMode", Q_ARG(QVariant, QStringLiteral("side")));
    EXPECT_TRUE(top->property("shadow").toBool());
    EXPECT_TRUE(main->property("shadow").toBool()) << "apart, each has its own";

    QMetaObject::invokeMethod(f.page, "showCompareMode", Q_ARG(QVariant, QStringLiteral("one")));
    EXPECT_TRUE(main->property("shadow").toBool()) << "alone again";
    f.page->setProperty("sideBySide", false);
    f.page->setProperty("frameShadow", shadowBefore);
    f.page->setProperty("surround", QStringLiteral("room"));
}

// Why: while a tool is open, the other tools cannot be started, so the bar holds instead how the
// result is compared and what it is shown on, in two groups. Input: the window on a picture, Adjust
// opened and closed. Truth: which buttons are shown, and the bar's buttons acting on the page.
TEST(Main, WhileEditingTheBarHoldsTheViewNotTheTools) {
    MainFixture f([](const QTemporaryDir& dir) { writeJpeg(dir.filePath(QStringLiteral("a.jpg"))); }, QStringLiteral("a.jpg"));
    ASSERT_NE(f.window, nullptr);
    QObject* page = f.find(QStringLiteral("viewerPage"));
    ASSERT_NE(page, nullptr);
    ASSERT_TRUE(waitUntil([&] { return f.window->property("viewing").toBool(); }));
    auto* image = page->property("view").value<ImageView*>();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));
    const auto shown = [&](const char* name) {
        auto* item = qobject_cast<QQuickItem*>(f.find(QString::fromLatin1(name)));
        return item && item->isVisible();
    };
    EXPECT_TRUE(shown("cropButton"));
    EXPECT_FALSE(shown("compareModeButtons"));

    QMetaObject::invokeMethod(page, "startAdjust");
    ASSERT_TRUE(waitUntil([&] { return shown("compareModeButtons"); }));
    EXPECT_TRUE(shown("surroundButtons"));
    for (const char* name : {"cropButton", "adjustButton", "nextButton", "beforeAfterButton", "originalButton"}) {
        EXPECT_FALSE(shown(name)) << name;
    }
    for (const char* name : {"zoomInButton", "fitButton", "actualSizeButton"}) {
        EXPECT_TRUE(shown(name)) << name;
    }
    auto* side = qobject_cast<QQuickItem*>(f.find(QStringLiteral("modeSideButton")));
    EXPECT_TRUE(side->isEnabled()) << "in Adjust, before is the picture without the preview";
    QTest::mouseClick(f.window, Qt::LeftButton, Qt::NoModifier, side->mapToScene(QPointF(side->width() / 2, side->height() / 2)).toPoint());
    EXPECT_EQ(page->property("compareMode").toString(), QStringLiteral("side"));
    QTest::mouseClick(f.window, Qt::LeftButton, Qt::NoModifier, side->mapToScene(QPointF(side->width() / 2, side->height() / 2)).toPoint());
    EXPECT_EQ(page->property("compareMode").toString(), QStringLiteral("side")) << "a second click leaves it on";
    EXPECT_TRUE(side->property("checked").toBool());

    for (const char* name : {"surround-room", "surround-black", "surround-gray", "surround-white"}) {
        QObject* item = f.find(QString::fromLatin1(name));
        ASSERT_NE(item, nullptr) << name;
        EXPECT_TRUE(item->property("exclusive").toBool()) << name << ": one of them only, as radio buttons";
    }
    auto* shadow = qobject_cast<QQuickItem*>(f.find(QStringLiteral("pictureShadowButton")));
    EXPECT_FALSE(shadow->isEnabled()) << "nothing around the picture on the whole room";
    page->setProperty("surround", QStringLiteral("gray"));
    EXPECT_TRUE(shadow->isEnabled());
    const bool before = page->property("frameShadow").toBool();
    QTest::mouseClick(f.window, Qt::LeftButton, Qt::NoModifier, shadow->mapToScene(QPointF(shadow->width() / 2, shadow->height() / 2)).toPoint());
    EXPECT_NE(page->property("frameShadow").toBool(), before);
    page->setProperty("frameShadow", before);
    page->setProperty("surround", QStringLiteral("room"));
    page->setProperty("sideBySide", false);

    QMetaObject::invokeMethod(page, "cancelAdjust");
    ASSERT_TRUE(waitUntil([&] { return shown("cropButton"); }));
    EXPECT_FALSE(shown("compareModeButtons"));

    // The tools of shape have only the zoom: nothing to compare, and no surround.
    QMetaObject::invokeMethod(page, "startCrop");
    ASSERT_TRUE(waitUntil([&] { return !shown("cropButton"); }));
    EXPECT_FALSE(shown("compareModeButtons"));
    EXPECT_FALSE(shown("surroundButtons"));
    EXPECT_TRUE(shown("fitButton"));
    QMetaObject::invokeMethod(page, "cancelCrop");
    EXPECT_EQ(f.warnings, QStringList());
}

// Why: the folder tree's menu offers the folder to the system's file manager (Explorer,
// Dolphin), for what the program does not do itself.
// Input: a folder "sub" beside the pictures, its menu opened as a right click opens it.
// Truth: the item hands over that folder, not the one being browsed, as a local file URL.
TEST(FolderTree, MenuOpensTheFolderInTheFileManager) {
    MainFixture f(1, QStringList{QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    UrlCatcher catcher(QStringLiteral("file"));
    const QString folder = f.dir.filePath(QStringLiteral("sub"));
    QObject* menu = f.action(QStringLiteral("folderMenu"));
    ASSERT_NE(menu, nullptr);
    menu->setProperty("path", folder);
    QMetaObject::invokeMethod(menu, "popup");
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QObject* item = f.action(QStringLiteral("openFolderInFileManagerItem"));
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->property("enabled").toBool());
    QMetaObject::invokeMethod(item, "click");
    ASSERT_EQ(catcher.opened.size(), 1);
    EXPECT_EQ(catcher.opened.first(), QUrl::fromLocalFile(folder));
    EXPECT_TRUE(waitUntil([&] { return !menu->property("visible").toBool(); })) << "the menu closes";
}
