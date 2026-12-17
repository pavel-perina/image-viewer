// The controls' own style (src/ui/controls): buttons, check boxes, radio buttons, text fields,
// combo boxes, spin boxes, sliders and menus. Input: a gallery window with each control in its
// states, made up here, in the palette the program uses. The truth is what the controls
// promise people: the default button stands out, a check box shows when it is off, menu lines
// start their words at one place, a decimal spin box keeps its decimals, and so on. Set IV_GALLERY_PNG to a file name to have the
// gallery saved as a picture, to look at the style.

#include "ui_test_support.h"

#include <optional>
#include "kit/controls/color_ramp.h"
#include "kit/look/theme_palette.h"
#include <QScopeGuard>

#include <QDir>
#include <QFontInfo>
#include <QFontMetricsF>

#include "kit/look/themed_icon.h"

namespace {

// Every control in the states worth seeing, in the window's palette from Theme, as Main.qml gives it.
constexpr const char* galleryQml = R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

ApplicationWindow {
    id: window
    width: 640; height: 480; visible: true
    color: Theme.window
    palette.window: Theme.window
    palette.windowText: Theme.text
    palette.base: Theme.base
    palette.text: Theme.text
    palette.button: Theme.button
    palette.buttonText: Theme.text
    palette.highlight: Theme.highlight
    palette.highlightedText: Theme.highlightedText
    palette.light: Theme.light
    palette.mid: Theme.mid
    palette.dark: Theme.dark

    property alias apply: apply
    property alias buttonsCaption: buttonsCaption
    property alias cancel: cancel
    property alias off: off
    property alias on: on
    property alias offLimits: offLimits
    property alias radioOff: radioOff
    property alias radioOn: radioOn
    property alias field: field
    property alias decimal: decimal
    property alias combo: combo
    property alias slider: slider
    property alias menu: menu

    ActionGroup { id: sortGroup }

    GridLayout {
        x: 16; y: 16
        columns: 2
        columnSpacing: 32
        rowSpacing: 12

        ColumnLayout {
            spacing: 10
            Label { id: buttonsCaption; text: "BUTTONS"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            RowLayout {
                spacing: 8
                Button { text: "Reset" }
                Button { id: cancel; text: "Cancel" }
                Button { id: apply; text: "Apply"; highlighted: true }
            }
            RowLayout {
                spacing: 8
                Button { text: "Quiet"; flat: true }
                Button { text: "Disabled"; enabled: false }
                Button { text: "Apply"; highlighted: true; enabled: false }
            }
            Label { text: "CHECK BOXES"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            RowLayout {
                spacing: 12
                CheckBox { id: off; text: "Off" }
                CheckBox { id: on; text: "On"; checked: true }
                CheckBox { text: "Partly"; tristate: true; checkState: Qt.PartiallyChecked }
                CheckBox { text: "Disabled"; enabled: false }
            }
            RowLayout {
                spacing: 12
                CheckBox { id: offLimits; text: "Disabled, on"; checked: true; enabled: false }
            }
            Label { text: "RADIO BUTTONS"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            RowLayout {
                spacing: 12
                RadioButton { id: radioOn; text: "Fit"; checked: true }
                RadioButton { id: radioOff; text: "Fill" }
                RadioButton { text: "Disabled, on"; checked: true; enabled: false; autoExclusive: false }
            }
            Label { text: "SLIDER"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            Slider { id: slider; Layout.preferredWidth: 260; value: 0.72 }
        }

        ColumnLayout {
            spacing: 10
            Label { text: "COMBO BOX"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            ComboBox { id: combo; Layout.preferredWidth: 220; model: ["Lanczos", "Bicubic", "Nearest"] }
            Label { text: "TEXT FIELD"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            TextField { id: field; Layout.preferredWidth: 220; placeholderText: "Name" }
            Label { text: "SPIN BOXES"; color: Theme.textMuted; font.pointSize: Theme.smallSize }
            RowLayout {
                spacing: 8
                SpinBox { from: 0; to: 1000; value: 128; editable: true }
                DecimalSpinBox { id: decimal; realFrom: 0; realTo: 10; realValue: 1.25; realStepSize: 0.25 }
            }
        }
    }

    AppMenu {
        id: menu
        x: 360; y: 200
        AppMenuItem { text: "Open..." }
        AppMenuItem { text: "Go Up"; icon.source: "qrc:/icons/go-up.svg" }
        AppMenuItem { text: "Show Info"; checkable: true; checked: true }
        AppMenuItem { text: "Show Thumbnails"; checkable: true }
        AppMenuItem { text: "Show Hidden"; checkable: true; checked: true; enabled: false }
        MenuSeparator {}
        Action { text: "By Name"; checkable: true; checked: true; ActionGroup.group: sortGroup }
        Action { text: "By Date"; checkable: true; ActionGroup.group: sortGroup }
        AppMenu { title: "Recent"; AppMenuItem { text: "holiday" } }
    }
}
)";

struct Gallery {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    QStringList warnings;

    Gallery() {
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError>& list) {
            for (const QQmlError& warning : list) {
                warnings << warning.toString();
            }
        });
        QQmlComponent component(&engine);
        component.setData(galleryQml, QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        EXPECT_TRUE(waitUntil([&] { return window && window->isExposed(); }));
    }

    QQuickItem* item(const char* name) const { return root->property(name).value<QQuickItem*>(); }
    QObject* object(const char* name) const { return root->property(name).value<QObject*>(); }

    QColor pixelAt(QQuickItem* in, QPointF at) const {
        return window->grabWindow().pixelColor(in->mapToScene(at).toPoint());
    }
};

double distance(const QColor& a, const QColor& b) {
    return std::hypot(a.red() - b.red(), a.green() - b.green(), a.blue() - b.blue());
}

}  // namespace

// Why: the button that does the job must be found at a glance among the others (Apply among
// Reset and Cancel). Measured in the picture: the middle of Apply, beside its text, differs
// clearly from the same place in Cancel, and from the window.
TEST(Controls, TheDefaultButtonStandsOut) {
    Gallery g;
    QQuickItem* apply = g.item("apply");
    QQuickItem* cancel = g.item("cancel");
    const QColor applied = g.pixelAt(apply, QPointF(4, apply->height() / 2));
    const QColor cancelled = g.pixelAt(cancel, QPointF(4, cancel->height() / 2));
    const QColor window = g.window->color();
    // Neutral ordinary buttons reduce RGB distance slightly; also require a visible green
    // accent so a plain gray button cannot pass just by being a little lighter.
    EXPECT_GT(distance(applied, cancelled), 35) << applied.name().toStdString() << " " << cancelled.name().toStdString();
    EXPECT_GT(applied.green() - applied.red(), 20) << "the primary action carries the green accent";
    EXPECT_GT(distance(applied, window), 60);
    EXPECT_EQ(g.warnings, QStringList());

    if (const QString file = qEnvironmentVariable("IV_GALLERY_PNG"); !file.isEmpty()) {
        QMetaObject::invokeMethod(g.object("menu"), "open");
        waitUntil([] { return false; }, 300);
        g.window->grabWindow().save(file);
    }
}

// Why: Fusion's box hardly shows when off on a dark palette, so it is not seen as one. Off, the
// box has an edge that stands out from the window; on, it is filled.
TEST(Controls, ACheckBoxShowsWhenItIsOff) {
    Gallery g;
    auto* off = g.item("off")->property("indicator").value<QQuickItem*>();
    auto* on = g.item("on")->property("indicator").value<QQuickItem*>();
    ASSERT_NE(off, nullptr);
    // The strongest difference along the box's middle row, its edges included.
    const QImage picture = g.window->grabWindow();
    const QPoint left = off->mapToScene(QPointF(0, off->height() / 2)).toPoint();
    double strongest = 0;
    for (int x = left.x() - 1; x <= left.x() + static_cast<int>(off->width()) + 1; ++x) {
        strongest = std::max(strongest, distance(picture.pixelColor(x, left.y()), g.window->color()));
    }
    EXPECT_GT(strongest, 80);
    const QColor filled = g.pixelAt(on, QPointF(3, 3));
    EXPECT_GT(distance(filled, g.window->color()), 120) << filled.name().toStdString();
}

// A shaded rim can lose the top of a small mark. Compare the opposite edges
// at the centre, then sample the surfaces clear of the tick and dot.
TEST(Controls, ChoiceIndicatorsKeepAnEvenOutlineAndShadeOnlyTheInside) {
    Gallery g;
    for (const char* name : {"off", "radioOff", "on", "radioOn"}) {
        SCOPED_TRACE(name);
        auto* button = g.item(name);
        auto* mark = button->property("indicator").value<QQuickItem*>();
        ASSERT_NE(mark, nullptr);
        const auto shade = [&](double y) { return g.pixelAt(mark, {mark->width() / 2, y}).lightness(); };
        if (button->property("checked").toBool()) {
            EXPECT_GT(shade(2), shade(mark->height() - 3));
        } else {
            EXPECT_NEAR(shade(0), shade(mark->height() - 1), 5);
            EXPECT_LT(shade(2), shade(mark->height() - 3));
        }
    }
}

// Why: words in a menu start at one place, whether a line has a check box, is a plain action,
// opens a submenu, or has nothing; before, a checkable line pushed its words right. And a
// plain Action in an AppMenu shows its check box like an AppMenuItem does.
TEST(Controls, MenuLinesStartTheirWordsAtOnePlace) {
    Gallery g;
    auto* menu = g.object("menu");
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QList<double> starts;
    int checkable = 0;
    for (int i = 0; i < menu->property("count").toInt(); ++i) {
        QQuickItem* line = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, line), Q_ARG(int, i));
        auto* words = line ? line->property("contentItem").value<QQuickItem*>() : nullptr;
        if (!words || line->inherits("QQuickMenuSeparator")) {
            continue;
        }
        starts << words->mapToScene(QPointF(0, 0)).x();
        checkable += line->property("checkable").toBool();
    }
    ASSERT_EQ(starts.size(), 8);
    for (double start : starts) {
        EXPECT_DOUBLE_EQ(start, starts.front());
    }
    EXPECT_EQ(checkable, 5) << "the three AppMenuItems and the two Actions";
}

// Why: text, combo and spin boxes stand on one shared background, so they look alike. Input: one
// of each in the gallery. Truth: the colour of each one's edge and inside, sampled clear of the
// text and arrows, is the same for all three, and the inside is a plain colour, top to bottom.
TEST(Controls, TextComboAndSpinFieldsLookAlike) {
    Gallery g;
    std::optional<std::pair<QColor, QColor>> first;
    for (const char* name : {"field", "combo", "decimal"}) {
        SCOPED_TRACE(name);
        auto* field = g.item(name);
        ASSERT_NE(field, nullptr);
        const auto at = [&](double y) { return g.pixelAt(field, {field->width() - 32, y}); };
        const double height = field->height();
        const QColor edge = at(0.5);
        const QColor inside = at(height / 2);
        EXPECT_EQ(at(2.5), inside) << "flat, not shaded";
        EXPECT_EQ(at(height - 2.5), inside) << "flat, not shaded";
        if (!first) {
            first = std::pair{edge, inside};
        } else {
            EXPECT_EQ(edge, first->first);
            EXPECT_EQ(inside, first->second);
        }
    }
}

// Why: Qt's SpinBox counts in whole numbers. The decimal one shows and steps its decimals, and
// takes them typed. It reports the value and leaves realValue to its owner: setting its own
// cut realValue off from what it was bound to, so a reset elsewhere no longer reached the box.
TEST(Controls, ADecimalSpinBoxKeepsItsDecimals) {
    Gallery g;
    QObject* box = g.item("decimal");
    EXPECT_EQ(box->property("displayText").toString(), QStringLiteral("1.25"));
    QMetaObject::invokeMethod(box, "increase");
    EXPECT_EQ(box->property("displayText").toString(), QStringLiteral("1.50"));
    QSignalSpy modified(box, SIGNAL(realValueModified(double)));
    g.item("decimal")->forceActiveFocus();
    QTest::keyClick(g.window, Qt::Key_Up);
    EXPECT_EQ(box->property("displayText").toString(), QStringLiteral("1.75"));
    ASSERT_EQ(modified.count(), 1);
    EXPECT_DOUBLE_EQ(modified.first().first().toDouble(), 1.75);
    EXPECT_DOUBLE_EQ(box->property("realValue").toDouble(), 1.25) << "left to the owner";
}

// Why: the list opens below the field with its entries, and the one picked is shown.
TEST(Controls, AComboBoxListsItsEntriesAndShowsThePickedOne) {
    Gallery g;
    QQuickItem* combo = g.item("combo");
    EXPECT_EQ(combo->property("displayText").toString(), QStringLiteral("Lanczos"));
    combo->forceActiveFocus();
    QTest::keyClick(g.window, Qt::Key_Down);
    EXPECT_EQ(combo->property("displayText").toString(), QStringLiteral("Bicubic"));
    auto* popup = combo->property("popup").value<QObject*>();
    QMetaObject::invokeMethod(popup, "open");
    ASSERT_TRUE(waitUntil([&] { return popup->property("opened").toBool(); }));
    EXPECT_GE(popup->property("y").toDouble(), combo->height()) << "below the field";
}

// Why: the groove is filled with the accent up to the handle, and not beyond it.
TEST(Controls, ASliderIsFilledUpToItsHandle) {
    Gallery g;
    QQuickItem* slider = g.item("slider");
    auto* handle = slider->property("handle").value<QQuickItem*>();
    const double middle = handle->y() + handle->height() / 2;
    const QColor before = g.pixelAt(slider, QPointF(handle->x() - 10, middle));
    const QColor after = g.pixelAt(slider, QPointF(handle->x() + handle->width() + 10, middle));
    QObject* theme = g.engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    const QColor accent = theme->property("accent").value<QColor>();
    EXPECT_LT(distance(before, accent), 30) << before.name().toStdString();
    EXPECT_GT(distance(after, accent), 80) << after.name().toStdString();
}

// The keyboard ring stays outside the handle. Hover outlines the light disc and
// pressing fills it, even after changing the theme away from the default green.
TEST(Controls, SliderHandleShowsFocusHoverAndPressInTheCurrentAccent) {
    Gallery g;
    auto* palette = iv::ThemePalette::instance();
    const auto restore = qScopeGuard([palette] { palette->clearPreview(); });
    palette->preview({.hue = 290});
    const auto accent = palette->colours().value(QStringLiteral("accent")).value<QColor>();
    auto* slider = g.item("slider");
    auto* handle = slider->property("handle").value<QQuickItem*>();
    ASSERT_NE(handle, nullptr);
    const QPointF centre = handle->boundingRect().center();
    const auto at = [&](double y) { return g.pixelAt(handle, {centre.x(), y}); };
    EXPECT_GT(at(4).lightnessF(), at(11).lightnessF());
    slider->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_LT(distance(at(-2), accent), 25);
    const QPoint mouse = handle->mapToScene(centre).toPoint();
    QTest::mouseMove(g.window, mouse);
    ASSERT_TRUE(waitUntil([&] { return slider->property("hovered").toBool(); }));
    EXPECT_LT(distance(at(1), accent), 25);
    EXPECT_GT(distance(at(centre.y()), accent), 40);
    QTest::mousePress(g.window, Qt::LeftButton, {}, mouse);
    EXPECT_LT(distance(at(centre.y()), accent), 10);
    QTest::mouseRelease(g.window, Qt::LeftButton, {}, mouse);
    slider->setEnabled(false);
    EXPECT_LT(distance(at(centre.y()), palette->colours().value(QStringLiteral("textDisabled")).value<QColor>()), 10);
}

// Why: the first and last colours of a colour slider must be reachable, and the colour under the
// handle must be its value. Input: an ordinary slider, a colour slider, a vertical one and a
// mirrored one, at two widths. Truth: the centre of each handle at both limits lies on the ends of
// its track, the colour ramp itself for the colour slider.
TEST(Controls, SliderHandlesReachBothEndsOfTheirTracks) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        Window {
            width: 410; height: 240; visible: true
            Slider { objectName: "ordinary"; width: parent.width }
            GradientSlider { y: 40; width: parent.width; label: "R"; boxName: "red" }
            Slider { objectName: "vertical"; y: 80; height: 150; orientation: Qt.Vertical }
            Slider { objectName: "mirrored"; y: 80; x: 40; LayoutMirroring.enabled: true }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_TRUE(window && waitUntil([&] { return window->isExposed(); }));
    for (const int width : {410, 319}) {
        window->resize(width, 240);
        QCoreApplication::processEvents();
        for (const QString& name : {QStringLiteral("ordinary"), QStringLiteral("redSlider"),
                                    QStringLiteral("vertical"), QStringLiteral("mirrored")}) {
            SCOPED_TRACE(name.toStdString());
            auto* slider = findNamed(window->contentItem(), name);
            ASSERT_NE(slider, nullptr);
            auto* handle = slider->property("handle").value<QQuickItem*>();
            auto* track = slider->property("background").value<QQuickItem*>();
            if (name == QStringLiteral("redSlider")) track = slider->findChild<iv::ColorRamp*>();
            ASSERT_TRUE(handle && track);
            const bool vertical = name == QStringLiteral("vertical");
            for (const bool maximum : {false, true}) {
                slider->setProperty("value", slider->property(maximum ? "to" : "from"));
                const QPointF centre = handle->mapToItem(track, handle->boundingRect().center());
                if (vertical) {
                    EXPECT_NEAR(centre.y(), maximum ? 0 : track->height(), 0.01);
                } else {
                    const bool right = maximum != (name == QStringLiteral("mirrored"));
                    EXPECT_NEAR(centre.x(), right ? track->width() : 0, 0.01);
                }
            }
        }
    }
}

// Why: a large solid selection competes with the thumbnail, and current is not the same
// as selected. Render every combination on a neutral window: selection has a visible fill
// and a visible edge, current keeps a bright independent frame, and loss of grid focus
// softens selection without hiding current. Pixel differences are the visual promise;
// the exact fill formula is deliberately not asserted.
TEST(Controls, ThumbnailSelectionIsVisibleAndCurrentRemainsDistinctAcrossHues) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 200; height: 220; visible: true
            color: Theme.window
            property alias cell: cell
            ThumbnailCell { id: cell; width: 180; height: 200; name: "sample.png" }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* cell = root->property("cell").value<QQuickItem*>();
    ASSERT_NE(cell, nullptr);
    const QColor background = window->color();
    auto* palette = iv::ThemePalette::instance();
    const auto restore = qScopeGuard([palette] { palette->clearPreview(); });
    for (const double hue : {150.0, 40.0, 230.0, 300.0}) {
        SCOPED_TRACE(testing::Message() << "hue=" << hue);
        palette->preview({.hue = hue});
        double focusedFill = 0;
        for (bool focused : {true, false}) {
            for (bool selected : {false, true}) {
                for (bool current : {false, true}) {
                    SCOPED_TRACE(testing::Message() << "focus=" << focused << " selected=" << selected << " current=" << current);
                    cell->setProperty("keysHere", focused);
                    cell->setProperty("selected", selected);
                    cell->setProperty("current", current);
                    const QImage picture = grabIfShown(*window);
                    ASSERT_FALSE(picture.isNull());
                    const QColor fill = picture.pixelColor(90, 20);
                    const QColor outside = picture.pixelColor(2, 90);
                    const QColor currentEdge = picture.pixelColor(selected ? 5 : 2, 90);
                    if (selected) {
                        const double strength = distance(fill, background);
                        EXPECT_GT(strength, focused ? 40 : 24) << "selected items must remain easy to find";
                        EXPECT_LT(strength, 85) << "the picture should dominate the fill";
                        EXPECT_GT(distance(outside, fill), 35) << "selection edge stays visible";
                        if (!current) {
                            if (focused) focusedFill = strength;
                            else EXPECT_LT(strength, focusedFill);
                        }
                    } else {
                        EXPECT_LT(distance(fill, background), 2);
                    }
                    if (current) {
                        EXPECT_GT(distance(currentEdge, fill), 200);
                    } else if (!selected) {
                        EXPECT_LT(distance(outside, background), 2);
                    }
                }
            }
        }
    }
}

// Why: what the style does not redo is to come from Fusion, which suits a dense desktop
// program, and not from Basic, made for touch: Basic's tree rows are 50 pixels high and its
// tab buttons and list rows 40. It once fell to Basic unnoticed, as the fallback was declared
// in a way Qt does not take. Input: a tab button and a list row, neither of them redone. The
// truth is Fusion's own sizes, well below Basic's.
// Why: a long tip was as wide as the window allows, a sentence read along one line across the
// screen; it is wrapped into lines of about 60 characters, and a short tip keeps its own width.
// Input: a long tip and a short one. The truth: their widths against the tip's lineWidth, and
// the long one taking several lines.
TEST(Controls, ALongTipIsWrappedIntoLinesOfReadableLength) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        Window {
            width: 1200; height: 400; visible: true
            property alias long: long
            property alias short: short
            Item {
                x: 400; y: 200; width: 50; height: 20
                ToolTip { id: long; visible: true; text: "Colours pushed beyond what the image can hold, here or by white balance, lose saturation rather than turn into another hue, so that a strong edit keeps its colours." }
            }
            Item {
                x: 100; y: 200; width: 50; height: 20
                ToolTip { id: short; visible: true; text: "Reset" }
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr);
    auto* longTip = root->property("long").value<QObject*>();
    auto* shortTip = root->property("short").value<QObject*>();
    const double limit = longTip->property("lineWidth").toDouble() + 12;  // and the padding
    EXPECT_GT(limit, 250);
    EXPECT_LT(limit, 600);
    ASSERT_TRUE(waitUntil([&] { return longTip->property("opened").toBool() && shortTip->property("opened").toBool(); }));
    EXPECT_LE(longTip->property("width").toDouble(), limit);
    EXPECT_GT(longTip->property("width").toDouble(), limit * 0.8) << "fills the width before wrapping";
    EXPECT_GT(longTip->property("height").toDouble(), 1.8 * shortTip->property("height").toDouble()) << "on more lines than one";
    EXPECT_LT(shortTip->property("width").toDouble(), limit / 3);
}

TEST(Controls, WhatTheStyleDoesNotRedoComesFromFusion) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        Item {
            property alias tool: tool
            property alias row: row
            TabButton { id: tool; text: "Fit" }
            ItemDelegate { id: row; text: "Home" }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr);
    auto* tool = root->property("tool").value<QQuickItem*>();
    auto* row = root->property("row").value<QQuickItem*>();
    EXPECT_LE(tool->implicitHeight(), 28);
    EXPECT_LE(row->implicitHeight(), 28);
}

namespace {

// The line of a menu that reads text, once the menu is open.
QQuickItem* menuLine(QObject* menu, const QString& text) {
    for (int i = 0; i < menu->property("count").toInt(); ++i) {
        QQuickItem* line = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, line), Q_ARG(int, i));
        if (line && line->property("text").toString() == text) {
            return line;
        }
    }
    return nullptr;
}

// The images drawn inside an item, at any depth.
int iconImagesIn(QQuickItem* item) {
    int count = item->inherits("QQuickIconImage") ? 1 : 0;
    for (QQuickItem* child : item->childItems()) {
        count += iconImagesIn(child);
    }
    return count;
}

}  // namespace

// Why: making an icon image for every line of every menu took half the program's start, about
// 0.7 s of 1.5, while only a few lines have an icon. Input: the gallery's menu, with a plain
// line and one with an icon. The truth is the images in each line: none in the plain one, one
// shown in the other.
TEST(Controls, OnlyMenuLinesWithAnIconMakeAnImage) {
    Gallery g;
    auto* menu = g.object("menu");
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QQuickItem* plain = menuLine(menu, QStringLiteral("Open..."));
    QQuickItem* withIcon = menuLine(menu, QStringLiteral("Go Up"));
    ASSERT_NE(plain, nullptr);
    ASSERT_NE(withIcon, nullptr);
    EXPECT_EQ(iconImagesIn(plain), 0);
    EXPECT_TRUE(waitUntil([&] { return iconImagesIn(withIcon) == 1; }));
}

// Why: a disabled option that is on must still read as a box, ticked; filled with nothing,
// as it once was, its tick floated with no edge, while one that is off kept its edge. Input:
// a disabled check box that is on, and a disabled ticked line of a menu. The truth is their
// marks: each keeps an edge of at least a pixel, and its tick shows.
TEST(Controls, ADisabledOptionThatIsOnKeepsItsEdge) {
    Gallery g;
    auto* box = g.item("offLimits")->property("indicator").value<QQuickItem*>();
    ASSERT_NE(box, nullptr);
    EXPECT_GE(box->property("border").value<QObject*>()->property("width").toDouble(), 1.0);

    auto* menu = g.object("menu");
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QQuickItem* line = menuLine(menu, QStringLiteral("Show Hidden"));
    ASSERT_NE(line, nullptr);
    auto* mark = line->property("indicator").value<QQuickItem*>();
    EXPECT_TRUE(mark->isVisible());
    EXPECT_GE(mark->property("border").value<QObject*>()->property("width").toDouble(), 1.0);
}

// Why: where only one of a group can be chosen (Sort By), its lines show round marks with a
// dot, as radio buttons do, so the menu says so before it is tried; a box with a tick says
// each can be turned on alone. Input: the gallery's menu, whose By Name and By Date are in an
// exclusive group and whose Show Info is not, and a radio button. The truth is the marks'
// shape: round (radius half the width) with the dot shown for the one chosen, square otherwise.
TEST(Controls, ChoicesOfOneShowRoundMarks) {
    Gallery g;
    auto* menu = g.object("menu");
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QQuickItem* byName = menuLine(menu, QStringLiteral("By Name"));
    QQuickItem* showInfo = menuLine(menu, QStringLiteral("Show Info"));
    ASSERT_NE(byName, nullptr);
    ASSERT_NE(showInfo, nullptr);
    auto* round = byName->property("indicator").value<QQuickItem*>();
    auto* square = showInfo->property("indicator").value<QQuickItem*>();
    EXPECT_DOUBLE_EQ(round->property("radius").toDouble(), round->width() / 2);
    EXPECT_LT(square->property("radius").toDouble(), square->width() / 2);
    auto* dot = round->findChild<QQuickItem*>(QStringLiteral("menuRadioDot"));
    ASSERT_NE(dot, nullptr);
    EXPECT_TRUE(dot->isVisible());

    auto* radio = g.item("radioOn")->property("indicator").value<QQuickItem*>();
    EXPECT_DOUBLE_EQ(radio->property("radius").toDouble(), radio->width() / 2);
}

// Why: the program brings its own font, so that it looks alike on every system and does not
// depend on what is installed (the tests run with an empty home, where nothing of the user's
// is). Input: the gallery, after useProgramFont as main() and the tests call it. The truth is
// the family a button's text is drawn in: the bundled Inter, at the size asked for.
TEST(Controls, TheControlsUseTheProgramsOwnFont) {
    Gallery g;
    const QFont font = g.item("apply")->property("font").value<QFont>();
    EXPECT_TRUE(QFontInfo(font).family().startsWith(QStringLiteral("Inter"))) << QFontInfo(font).family().toStdString();
    EXPECT_DOUBLE_EQ(font.pointSizeF(), 10);
}

// Why: Qt Quick draws labels from distance fields unless told otherwise, which never use
// ClearType and look soft at small sizes, while text fields and what QPainter draws use the
// platform's hinted rendering: the window mixed sharp and soft text, most visibly on Windows.
// Input: the gallery, after useProgramFont as main() and the tests call it. The truth: a label
// and a button's text drawn natively, as a text field already is.
TEST(Controls, AllTextIsDrawnByThePlatformsOwnRendering) {
    Gallery g;
    EXPECT_EQ(QQuickWindow::textRenderType(), QQuickWindow::NativeTextRendering);
    constexpr int kNative = 1;  // Text.NativeRendering
    QObject* caption = g.item("buttonsCaption");
    ASSERT_NE(caption, nullptr);
    EXPECT_EQ(caption->property("renderType").toInt(), kNative);
    QObject* apply = g.item("apply");
    ASSERT_NE(apply, nullptr);
    QQuickItem* buttonText = apply->property("contentItem").value<QQuickItem*>();
    ASSERT_NE(buttonText, nullptr);
    const QVariant type = buttonText->property("renderType");
    if (type.isValid()) {
        EXPECT_EQ(type.toInt(), kNative);
    }
}

// Numbers that change under the cursor (the probe, the zoom, fields being stepped) must not
// shift the text after them, and numbers in a column must line up: so every digit is as wide.
// Inter's own digits are not (a 1 is narrower than a 0); the font's tabular figures are. The
// widths are measured on a control's font, which is what people see, not on the app font.
TEST(Controls, EveryDigitIsAsWideAsTheOthers) {
    Gallery g;
    const QFontMetricsF metrics(g.item("apply")->property("font").value<QFont>());
    const double zero = metrics.horizontalAdvance(QStringLiteral("0000000000"));
    for (const QString& digits : {QStringLiteral("1111111111"), QStringLiteral("4444444444"), QStringLiteral("7777777777")}) {
        EXPECT_DOUBLE_EQ(metrics.horizontalAdvance(digits), zero) << digits.toStdString();
    }
}

// Why: icons follow the palette, so the drawings carry placeholder colours (white or
// currentColor for the ink, pure green for the accent; assets/icons/README.md) that must become
// the theme's however the editor wrote them, while a colour drawn on purpose stays. Input: a
// made-up SVG with each spelling of each placeholder and one red; the truth is the README's rule.
TEST(Icons, PlaceholdersTakeTheThemesColoursAndOtherColoursStay) {
    const QByteArray svg = R"svg(<svg><path style="fill:white;stroke:rgb(0,255,0);"/>)svg"
                           R"svg(<path fill="#FFFFFF" stroke="#00ff00"/><path style="fill:rgb(255, 255, 255)"/>)svg"
                           R"svg(<path style="fill:lime"/><path style="fill:#ff0000;stroke:whitesmoke"/>)svg"
                           R"svg(<path stroke="currentColor"/><path fill="currentcolor"/></svg>)svg";
    const QString result = QString::fromUtf8(iv::recolorIcon(svg, QColor(0x12, 0x34, 0x56), QColor(0xab, 0xcd, 0xef)));
    EXPECT_EQ(result.count(QStringLiteral("#123456")), 5) << result.toStdString();
    EXPECT_EQ(result.count(QStringLiteral("#abcdef")), 3) << result.toStdString();
    EXPECT_TRUE(result.contains(QStringLiteral("fill:#ff0000"))) << result.toStdString();
    EXPECT_TRUE(result.contains(QStringLiteral("stroke:whitesmoke"))) << result.toStdString();
}

// Why: an icon exported with a colour that is not a placeholder, or one that does not load,
// would show the wrong colour or nothing on some palette. Input: every icon in the resources,
// drawn in a red ink and a blue accent; no solid pixel may be left white, green or black (an
// unreplaced currentColor), and each icon must draw something, some of it in the ink.
TEST(Icons, EveryIconDrawsInTheThemesColours) {
    const QColor ink(200, 40, 30);
    const QColor accent(30, 80, 210);
    const QStringList names = QDir(QStringLiteral(":/icons")).entryList({QStringLiteral("*.svg")});
    EXPECT_GE(names.size(), 12);
    for (QString name : names) {
        name.chop(4);
        const QImage image = iv::renderIcon(name, QSize(24, 24), ink, accent);
        ASSERT_FALSE(image.isNull()) << name.toStdString();
        int drawn = 0, inInk = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() < 255) {
                    drawn += pixel.alpha() > 0;
                    continue;
                }
                ++drawn;
                EXPECT_NE(pixel, QColor(Qt::white)) << name.toStdString() << " at " << x << "," << y;
                EXPECT_NE(pixel, QColor(0, 255, 0)) << name.toStdString() << " at " << x << "," << y;
                // currentColor left as it is draws black
                EXPECT_NE(pixel, QColor(Qt::black)) << name.toStdString() << " at " << x << "," << y;
                inInk += distance(pixel, ink) < 4;
            }
        }
        EXPECT_GT(drawn, 10) << name.toStdString();
        EXPECT_GT(inInk, 0) << name.toStdString();  // the accent is only in icons drawn with it
    }
}

// A tool bar with the menu bar above it and buttons in each state, for the tests of the tool
// bar's own controls. Hover is turned on for the one under the mouse, as the offscreen platform
// turns hover effects off.
constexpr const char* toolBarQml = R"(
import QtQuick
import QtQuick.Controls
import ImageViewer
ApplicationWindow {
    width: 400; height: 120; visible: true
    color: Theme.window
    property alias bar: bar
    property alias rest: rest
    property alias hovered: hovered
    property alias pressed: pressed
    property alias on: on
    property alias separator: separator
    menuBar: MenuBar { Menu { title: "File" } }
    header: ToolBar {
        id: bar
        Row {
            IconButton { id: rest; iconName: "zoom-in"; text: "Zoom In" }
            IconButton { id: hovered; hoverEnabled: true; iconName: "zoom-out"; text: "Zoom Out" }
            IconButton { id: pressed; iconName: "zoom-fit-best"; text: "Fit"; down: true }
            IconButton { id: on; iconName: "auto-contrast"; text: "Auto Contrast"; checkable: true; checked: true }
            ToolSeparator { id: separator }
        }
    }
}
)";

struct ToolBarPage {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    QObject* theme = nullptr;

    ToolBarPage() {
        QQmlComponent component(&engine);
        component.setData(toolBarQml, QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        EXPECT_TRUE(waitUntil([&] { return window && window->isExposed(); }));
        theme = engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    }
    QQuickItem* item(const char* name) const { return root->property(name).value<QQuickItem*>(); }
    QColor colour(const char* role) const { return theme->property(role).value<QColor>(); }
    QColor pixelAt(QQuickItem* in, QPointF at) const {
        return window->grabWindow().pixelColor(in->mapToScene(at).toPoint());
    }
    // A button's background, above its icon, clear of the rounded corners.
    QColor backgroundOf(const char* name) const {
        QQuickItem* button = item(name);
        return pixelAt(button, QPointF(button->width() / 2, 2));
    }
};

// Why: tool bar buttons are flat, the icon alone, so that a bar of them is quiet; the mouse
// over one, pressing it and it being on each show, and on must read apart from pressed (a
// toggle such as Auto Contrast would otherwise look stuck mid-click). Input: one button in each
// state. The truth: at rest the bar's own colour; hovered and pressed lighter, pressed the
// more; on nearer the accent than at rest, and unlike pressed.
TEST(Controls, ToolButtonsAreFlatUntilHoveredPressedOrOn) {
    ToolBarPage page;
    QQuickItem* hovered = page.item("hovered");
    QTest::mouseMove(page.window, hovered->mapToScene(QPointF(hovered->width() / 2, hovered->height() / 2)).toPoint());
    ASSERT_TRUE(waitUntil([&] { return hovered->property("hovered").toBool(); }));
    const QColor window = page.colour("window");
    const QColor accent = page.colour("accent");
    const QColor rest = page.backgroundOf("rest");
    const QColor hover = page.backgroundOf("hovered");
    const QColor pressed = page.backgroundOf("pressed");
    const QColor on = page.backgroundOf("on");
    EXPECT_LT(distance(rest, window), 3) << rest.name().toStdString();
    EXPECT_GT(hover.lightnessF(), rest.lightnessF()) << hover.name().toStdString();
    EXPECT_GT(pressed.lightnessF(), hover.lightnessF()) << pressed.name().toStdString();
    EXPECT_LT(distance(on, accent), distance(rest, accent)) << on.name().toStdString();
    EXPECT_GT(distance(on, pressed), 10) << on.name().toStdString() << " " << pressed.name().toStdString();
}

// Why: groups of tool bar buttons are parted by a line that shows, as thin as the one between
// a spin box's number and its arrows; Fusion's was all but invisible. Input: a separator in the
// bar. The truth: one pixel of Theme.mid at its middle, the bar's colour beside it.
TEST(Controls, AToolSeparatorIsAThinLineThatShows) {
    ToolBarPage page;
    QQuickItem* separator = page.item("separator");
    const double middle = separator->height() / 2;
    const double line = std::floor(separator->width() / 2);
    EXPECT_LT(distance(page.pixelAt(separator, QPointF(line, middle)), page.colour("mid")), 3);
    EXPECT_LT(distance(page.pixelAt(separator, QPointF(line - 2, middle)), page.colour("window")), 3);
    EXPECT_LT(distance(page.pixelAt(separator, QPointF(line + 2, middle)), page.colour("window")), 3);
}

// Why: the line between the menu bar and the tool bar is to part them without standing out:
// Fusion's light line drew the eye on a dark window. Input: the bar at the top of a window,
// under its menu bar. The truth: the bar's top row is Theme.dark, darker than the window.
TEST(Controls, TheToolBarIsPartedFromTheMenuByADarkLine) {
    ToolBarPage page;
    QQuickItem* bar = page.item("bar");
    const QColor top = page.pixelAt(bar, QPointF(bar->width() / 2, 0));
    EXPECT_LT(distance(top, page.colour("dark")), 3) << top.name().toStdString();
    EXPECT_LT(top.lightnessF(), page.colour("window").lightnessF());
}

// Why: a dialog's buttons sat 6 pixels from its edge, Fusion's margin, below content kept 16
// from it, and looked cramped in the corner. Input: an AppDialog with OK and Cancel, as most
// dialogs have, opened in a window. Truth: Theme.dialogPadding, the margin of the content, also
// lies between the buttons and the dialog's right and bottom edges, and at least that much on
// their left, as they sit to the right.
TEST(Controls, ADialogsButtonsKeepItsMargin) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 640; height: 480; visible: true
            property alias dialog: dialog
            AppDialog {
                id: dialog
                title: "Margins"
                standardButtons: Dialog.Ok | Dialog.Cancel
                Label { text: "Content wider than the buttons, to see them sit to the right" }
            }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_TRUE(waitUntil([&] { return window->isExposed() && window->contentItem()->width() > 0; }));
    auto* dialog = root->property("dialog").value<QObject*>();
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    auto* box = dialog->property("footer").value<QQuickItem*>();
    auto* frame = dialog->property("background").value<QQuickItem*>();
    ASSERT_NE(box, nullptr);
    ASSERT_NE(frame, nullptr);
    const int margin = engine.singletonInstance<QObject*>("ImageViewerKit", "Theme")->property("dialogPadding").toInt();
    ASSERT_GT(margin, 6);

    // The buttons, laid out by the box's list, in the frame's coordinates.
    QRectF buttons;
    for (QQuickItem* item : box->findChildren<QQuickItem*>()) {
        if (item->inherits("QQuickAbstractButton") && item->isVisible()) {
            buttons |= item->mapRectToItem(frame, QRectF(0, 0, item->width(), item->height()));
        }
    }
    ASSERT_FALSE(buttons.isEmpty());
    EXPECT_NEAR(frame->width() - buttons.right(), margin, 1);
    EXPECT_NEAR(frame->height() - buttons.bottom(), margin, 1);
    EXPECT_GE(buttons.left(), margin);
}
