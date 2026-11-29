// SearchCombo: a combo box for long lists, which opens with a field to type a few letters in
// and the names that fit below it, best first. Input: a window with the combo and a made-up
// list of names; keys typed into it. The truth is what the list shows and what is picked.

#include "ui_test_support.h"

#include "kit/search/fuzzy_list_model.h"

using namespace iv;
using namespace iv::test;

namespace {

struct ComboFixture {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    QObject* combo = nullptr;
    std::unique_ptr<QSignalSpy> picked;

    ComboFixture() {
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
                width: 600; height: 500; visible: true
                property alias combo: combo
                SearchCombo {
                    id: combo
                    x: 20; y: 20; width: 240
                    names: ["Harmonious", "Iosevka", "Iosevka Term", "Liberation Mono", "Open Sans", "PT Sans"]
                    currentName: "Open Sans"
                }
            }
        )", QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        combo = root->property("combo").value<QObject*>();
        picked = std::make_unique<QSignalSpy>(combo, SIGNAL(picked(QString)));
        EXPECT_TRUE(waitUntil([&] { return window->isExposed(); }));
    }

    QObject* popup() const { return combo->findChild<QObject*>(QStringLiteral("searchComboPopup")); }
    QQuickItem* field() const { return combo->findChild<QQuickItem*>(QStringLiteral("searchComboField")); }
    QQuickItem* list() const { return combo->findChild<QQuickItem*>(QStringLiteral("searchComboList")); }
    FuzzyListModel* matches() const { return combo->findChild<FuzzyListModel*>(); }

    void open() {
        QMetaObject::invokeMethod(popup(), "open");
        ASSERT_TRUE(waitUntil([&] { return popup()->property("opened").toBool() && field()->hasActiveFocus(); }));
    }

    // QTest::keyClicks is for widgets; a window takes the keys one at a time.
    void type(const char* text) const {
        for (const char* c = text; *c; ++c) {
            QTest::keyClick(window, *c);
        }
    }

    // The names shown, top to bottom.
    QStringList shown() const {
        QStringList out;
        for (int row = 0; row < matches()->rowCount(); ++row) {
            out.append(matches()->textAt(row));
        }
        return out;
    }
    QString marked() const { return matches()->textAt(list()->property("currentIndex").toInt()); }
};

}  // namespace

// Why: the whole use once. It opens on the name chosen with the field ready for typing;
// letters narrow the list to the names that fit, best first and marked, and Enter takes it.
TEST(SearchCombo, TypingNarrowsTheListAndEnterTakesTheBestFit) {
    ComboFixture f;
    EXPECT_EQ(f.combo->property("displayText").toString(), QStringLiteral("Open Sans"));
    f.open();
    EXPECT_EQ(f.shown().size(), 6) << "all, while nothing is typed";
    EXPECT_EQ(f.marked(), QStringLiteral("Open Sans")) << "it opens on the name chosen";

    f.type("mono");
    EXPECT_EQ(f.shown(), (QStringList{"Liberation Mono", "Harmonious"}));
    EXPECT_EQ(f.marked(), QStringLiteral("Liberation Mono"));
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_EQ(f.picked->count(), 1);
    EXPECT_EQ(f.picked->at(0).at(0).toString(), QStringLiteral("Liberation Mono"));
    EXPECT_TRUE(waitUntil([&] { return !f.popup()->property("visible").toBool(); }));
}

// Why: the field stays on top and the list is moved with the keys, as in a menu.
TEST(SearchCombo, ArrowsMoveTheMarkAndEscapeLeavesTheChoice) {
    ComboFixture f;
    f.open();
    f.type("iose");
    EXPECT_EQ(f.shown(), (QStringList{"Iosevka", "Iosevka Term"}));
    QTest::keyClick(f.window, Qt::Key_Down);
    EXPECT_EQ(f.marked(), QStringLiteral("Iosevka Term"));
    QTest::keyClick(f.window, Qt::Key_Up);
    EXPECT_EQ(f.marked(), QStringLiteral("Iosevka"));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !f.popup()->property("visible").toBool(); }));
    EXPECT_EQ(f.picked->count(), 0);

    f.open();
    EXPECT_EQ(f.field()->property("text").toString(), QString()) << "it opens with nothing typed";
}

// Why: a list may show and match one text and stand for another, as a zone shown with its
// country. Input: two items with values, a filter. Truth: valueAt gives the value of the row
// shown, and the text without values.
TEST(SearchCombo, AnItemStandsForItsValue) {
    FuzzyListModel model;
    model.setItems({QStringLiteral("Europe/Berlin — Germany"), QStringLiteral("Europe/Prague — Czechia")});
    model.setValues({QStringLiteral("Europe/Berlin"), QStringLiteral("Europe/Prague")});
    model.setFilter(QStringLiteral("czech"));
    ASSERT_EQ(model.rowCount(), 1);
    EXPECT_EQ(model.valueAt(0), QStringLiteral("Europe/Prague"));
    EXPECT_EQ(model.valueAt(1), QString()) << "past the end";
    model.setValues({});
    EXPECT_EQ(model.valueAt(0), QStringLiteral("Europe/Prague — Czechia")) << "without values, the text";
}

namespace {

// SuggestField: a text field that suggests names as it is typed and keeps what is typed
// otherwise. Input: a window with the field, made-up names with values; keys typed into it.
// The truth is the list shown, the field's text and the signals.
struct SuggestFixture {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    QQuickItem* field = nullptr;
    std::unique_ptr<QSignalSpy> picked;
    std::unique_ptr<QSignalSpy> accepted;

    SuggestFixture() {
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
                width: 600; height: 500; visible: true
                property alias field: field
                SuggestField {
                    id: field
                    x: 20; y: 20; width: 300
                    names: ["America/Lima — Peru", "America/Los_Angeles — United States",
                            "Europe/Berlin — Germany", "Europe/Busingen — Germany"]
                    values: ["America/Lima", "America/Los_Angeles", "Europe/Berlin", "Europe/Busingen"]
                }
            }
        )", QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        field = root->property("field").value<QQuickItem*>();
        picked = std::make_unique<QSignalSpy>(field, SIGNAL(picked(QString)));
        accepted = std::make_unique<QSignalSpy>(field, SIGNAL(accepted()));
        EXPECT_TRUE(waitUntil([&] { return window->isExposed(); }));
        window->requestActivate();
        field->forceActiveFocus();
        EXPECT_TRUE(waitUntil([&] { return field->hasActiveFocus(); }));
    }

    QObject* popup() const { return field->findChild<QObject*>(QStringLiteral("suggestFieldPopup")); }
    bool listShown() const { return popup()->property("visible").toBool(); }
    FuzzyListModel* matches() const { return field->findChild<FuzzyListModel*>(); }
    QString marked() const {
        auto* list = field->findChild<QQuickItem*>(QStringLiteral("suggestFieldList"));
        return matches()->textAt(list->property("currentIndex").toInt());
    }
    QString text() const { return field->property("text").toString(); }
    void type(const char* text) const {
        for (const char* c = text; *c; ++c) {
            QTest::keyClick(window, *c);
        }
    }
};

}  // namespace

// Why: the whole use once, as for America/Los_Angeles, which is long to type. Words typed match
// anywhere, best first; Enter copies the name the row stands for, without its country.
TEST(SuggestField, TypingSuggestsBestFirstAndEnterCopiesTheName) {
    SuggestFixture f;
    f.type("los ang");
    ASSERT_TRUE(waitUntil([&] { return f.listShown(); }));
    EXPECT_EQ(f.marked(), QStringLiteral("America/Los_Angeles — United States"));
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_EQ(f.text(), QStringLiteral("America/Los_Angeles"));
    EXPECT_EQ(f.picked->count(), 1);
    EXPECT_EQ(f.accepted->count(), 0) << "the Enter went to the list";
    EXPECT_TRUE(waitUntil([&] { return !f.listShown(); }));
}

// Why: the country is matched too, as there is no Europe/Germany; Down marks the next fit.
TEST(SuggestField, TheShownTextIsMatchedAndArrowsMoveTheMark) {
    SuggestFixture f;
    f.type("germ");
    ASSERT_TRUE(waitUntil([&] { return f.listShown(); }));
    EXPECT_EQ(f.matches()->rowCount(), 2);
    QTest::keyClick(f.window, Qt::Key_Down);
    const QString second = f.marked();
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_EQ(f.text(), f.matches()->valueAt(f.matches()->rowOf(second)));
}

// Why: an offset is written by hand; it must not be replaced by a suggestion, and Enter accepts
// it as the field always did. Escape closes the list and leaves the text.
TEST(SuggestField, AnOffsetIsKeptAsTypedAndEscapeLeavesTheText) {
    SuggestFixture f;
    f.type("+01:00");
    EXPECT_FALSE(f.listShown()) << "nothing suggested for an offset";
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_EQ(f.text(), QStringLiteral("+01:00"));
    EXPECT_EQ(f.accepted->count(), 1);
    EXPECT_EQ(f.picked->count(), 0);

    QTest::keyClick(f.window, Qt::Key_A, Qt::ControlModifier);
    f.type("lim");
    ASSERT_TRUE(waitUntil([&] { return f.listShown(); }));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !f.listShown(); }));
    EXPECT_EQ(f.text(), QStringLiteral("lim"));
    EXPECT_EQ(f.picked->count(), 0);
}

// Why: the letters matched are shown bold and underlined, and a name is escaped, so that one with '&' or
// '<' shows as written.
TEST(SearchCombo, TheLettersMatchedAreBold) {
    FuzzyListModel model;
    model.setItems({QStringLiteral("PT Sans"), QStringLiteral("A&B <x>")});
    model.setFilter(QStringLiteral("ps"));
    ASSERT_EQ(model.rowCount(), 1);
    EXPECT_EQ(model.data(model.index(0), FuzzyListModel::MarkedRole).toString(), QStringLiteral("<b><u>P</u></b>T <b><u>S</u></b>ans"));
    model.setFilter(QStringLiteral("ab"));
    EXPECT_EQ(model.data(model.index(0), FuzzyListModel::MarkedRole).toString(), QStringLiteral("<b><u>A</u></b>&amp;<b><u>B</u></b> &lt;x&gt;"));
}
