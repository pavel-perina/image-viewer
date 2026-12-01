// The command palette's list: what it reads from a menu bar, how it ranks what is typed, and
// what it runs. With Qt Quick Controls' own MenuBar, Menu and Action, as any program has them.

#include <gtest/gtest.h>

#include <QQmlComponent>
#include <QQmlEngine>

#include <memory>

#include "kit/search/command_list.h"

using iv::CommandList;

namespace {

// A window's menu bar, as plain QML, and the list over it.
struct MenuFixture {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    CommandList list;

    MenuFixture() {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                property int opened: 0
                property int rotated: 0
                property alias menus: bar
                menuBar: MenuBar {
                    id: bar
                    Menu {
                        title: "&File"
                        Action { text: "&Open..."; shortcut: "Ctrl+O"; onTriggered: opened++ }
                        MenuSeparator {}
                        Action { text: "Save"; enabled: false }
                    }
                    Menu {
                        title: "&Edit"
                        Action {
                            text: "&Straighten..."
                            property string keywords: "level horizon"
                        }
                        Menu {
                            title: "R&otate and Flip"
                            Action { text: "Rotate 90° &Clockwise"; onTriggered: rotated++ }
                        }
                        Menu {
                            title: "Lossless &JPEG"
                            enabled: false
                            Action { text: "Rotate 90° &Clockwise" }
                        }
                        Action { text: "Trim &Edges"; checkable: true; checked: true }
                    }
                }
            }
        )", QUrl());
        root.reset(component.create());
        if (root) {
            list.setMenuBar(root->property("menus").value<QObject*>());
        }
    }

    QString text(int row) const { return list.data(list.index(row), CommandList::TextRole).toString(); }
    QString path(int row) const { return list.data(list.index(row), CommandList::PathRole).toString(); }
    int rowOf(const QString& text, const QString& path) const {
        for (int row = 0; row < list.rowCount(); ++row) {
            if (this->text(row) == text && this->path(row) == path) {
                return row;
            }
        }
        return -1;
    }
};

}  // namespace

// Why: the palette lists the menu bar's commands, so that every one can be found by name and
// none is listed twice or left out. Input: menus with a submenu, a disabled submenu, a
// separator, a checkable action and the same name in two menus. Truth: one row per action, in
// the menus' order, named without mnemonics, with its menus as the path, its shortcut, and
// disabled when it or a menu around it is.
TEST(CommandList, ListsEveryCommandOfTheMenuBarWithItsPath) {
    MenuFixture f;
    ASSERT_NE(f.root, nullptr);
    ASSERT_EQ(f.list.rowCount(), 6);
    EXPECT_EQ(f.text(0), QStringLiteral("Open..."));
    EXPECT_EQ(f.path(0), QStringLiteral("File"));
    EXPECT_FALSE(f.list.data(f.list.index(0), CommandList::ShortcutRole).toString().isEmpty());
    EXPECT_TRUE(f.list.data(f.list.index(0), CommandList::EnabledRole).toBool());
    EXPECT_FALSE(f.list.data(f.list.index(1), CommandList::EnabledRole).toBool()) << "Save is disabled";

    const int image = f.rowOf(QStringLiteral("Rotate 90° Clockwise"), QStringLiteral("Edit › Rotate and Flip"));
    const int lossless = f.rowOf(QStringLiteral("Rotate 90° Clockwise"), QStringLiteral("Edit › Lossless JPEG"));
    ASSERT_GE(image, 0);
    ASSERT_GE(lossless, 0);
    EXPECT_TRUE(f.list.data(f.list.index(image), CommandList::EnabledRole).toBool());
    EXPECT_FALSE(f.list.data(f.list.index(lossless), CommandList::EnabledRole).toBool()) << "its menu is disabled";

    const int trim = f.rowOf(QStringLiteral("Trim Edges"), QStringLiteral("Edit"));
    ASSERT_GE(trim, 0);
    EXPECT_TRUE(f.list.data(f.list.index(trim), CommandList::CheckableRole).toBool());
    EXPECT_TRUE(f.list.data(f.list.index(trim), CommandList::CheckedRole).toBool());
}

// Why: what is typed is matched against the names and the keywords typed as such first, so that
// a command named so comes before one found only by letters of its menus. Input: "rot", "level"
// (a keyword of Straighten), "jpeg rot" (a menu's word and a name's), "exit" (a keyword, and
// letters of another name) and a query that fits nothing. Truth: the rows and their order.
TEST(CommandList, MatchesNamesAndKeywordsBeforePaths) {
    MenuFixture f;
    ASSERT_NE(f.root, nullptr);

    f.list.setFilter(QStringLiteral("rot"));
    ASSERT_EQ(f.list.rowCount(), 2);
    EXPECT_EQ(f.text(0), QStringLiteral("Rotate 90° Clockwise"));
    EXPECT_TRUE(f.list.data(f.list.index(0), CommandList::MarkedRole).toString().contains(QStringLiteral("<")))
        << "the letters matched are marked";

    f.list.setFilter(QStringLiteral("level"));
    ASSERT_EQ(f.list.rowCount(), 1);
    EXPECT_EQ(f.text(0), QStringLiteral("Straighten..."));

    f.list.setFilter(QStringLiteral("jpeg rot"));
    ASSERT_EQ(f.list.rowCount(), 1);
    EXPECT_EQ(f.path(0), QStringLiteral("Edit › Lossless JPEG"));

    // Named so beats found by a menu: "edit" is Undo's menu and Edit Path's name.
    CommandList list;
    CommandList::Command undo;
    undo.text = QStringLiteral("Undo");
    undo.path = QStringLiteral("Edit");
    CommandList::Command editPath;
    editPath.text = QStringLiteral("Edit Path");
    editPath.path = QStringLiteral("Go");
    list.setCommands({undo, editPath});
    list.setFilter(QStringLiteral("edit"));
    ASSERT_EQ(list.rowCount(), 2);
    EXPECT_EQ(list.data(list.index(0), CommandList::TextRole).toString(), QStringLiteral("Edit Path"));

    // A keyword typed as such beats a name whose letters it scatters over: "exit" in "Apply
    // EXIF Orientation". An equal fit of a name still comes first.
    CommandList::Command orientation;
    orientation.text = QStringLiteral("Apply EXIF Orientation");
    CommandList::Command quit;
    quit.text = QStringLiteral("Quit");
    quit.keywords = QStringLiteral("exit close");
    list.setCommands({orientation, quit});
    list.setFilter(QStringLiteral("exit"));
    ASSERT_EQ(list.rowCount(), 2);
    EXPECT_EQ(list.data(list.index(0), CommandList::TextRole).toString(), QStringLiteral("Quit"));
    list.setFilter(QStringLiteral("exif"));
    ASSERT_EQ(list.rowCount(), 1);

    f.list.setFilter(QStringLiteral("zzz"));
    EXPECT_EQ(f.list.rowCount(), 0);
    f.list.setFilter({});
    EXPECT_EQ(f.list.rowCount(), 6) << "an empty query lists everything again";
}

// Why: choosing a row runs its action once, and a disabled command does nothing, as in the menus.
// Input: triggering Open, the image Rotate, the disabled Save and the Rotate in a disabled menu.
// Truth: the window's counters and what trigger() says.
TEST(CommandList, RunsOnlyWhatIsEnabled) {
    MenuFixture f;
    ASSERT_NE(f.root, nullptr);
    EXPECT_TRUE(f.list.trigger(f.rowOf(QStringLiteral("Open..."), QStringLiteral("File"))));
    EXPECT_EQ(f.root->property("opened").toInt(), 1);
    EXPECT_TRUE(f.list.trigger(f.rowOf(QStringLiteral("Rotate 90° Clockwise"), QStringLiteral("Edit › Rotate and Flip"))));
    EXPECT_EQ(f.root->property("rotated").toInt(), 1);
    EXPECT_FALSE(f.list.trigger(f.rowOf(QStringLiteral("Save"), QStringLiteral("File"))));
    EXPECT_FALSE(f.list.trigger(f.rowOf(QStringLiteral("Rotate 90° Clockwise"), QStringLiteral("Edit › Lossless JPEG"))));
    EXPECT_EQ(f.root->property("rotated").toInt(), 1);
    EXPECT_FALSE(f.list.trigger(-1));
    EXPECT_FALSE(f.list.trigger(100));
}
