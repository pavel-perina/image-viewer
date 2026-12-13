#include "ui_test_support.h"
#include "url_catcher.h"
#include "ui/files/file_clipboard.h"
#include "ui/files/open_with.h"
#include "ui/settings/preferences.h"

namespace {

// A file chooser in a window of its own, with a folder holding a.jpg, b.png and a subfolder.
struct ChooserFixture {
    QTemporaryDir dir;
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    // The window the chooser belongs to, and the chooser's own window, where clicks, keys and
    // pictures go.
    QQuickWindow* owner = nullptr;
    QQuickWindow* window = nullptr;
    QObject* chooser = nullptr;
    std::unique_ptr<QSignalSpy> chosen;
    std::unique_ptr<QSignalSpy> cancelled;

    explicit ChooserFixture(const QString& mode) {
        touchFile(dir.filePath(QStringLiteral("a.jpg")));
        touchFile(dir.filePath(QStringLiteral("b.png")));
        EXPECT_TRUE(QDir(dir.path()).mkpath(QStringLiteral("sub")));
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
                width: 1000; height: 700; visible: true
                property alias chooser: chooser
                FileChooser { id: chooser; showHidden: false }
            }
        )", QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        root.reset(component.create());
        owner = qobject_cast<QQuickWindow*>(root.get());
        chooser = root->property("chooser").value<QObject*>();
        window = qobject_cast<QQuickWindow*>(chooser);
        chooser->setProperty("mode", mode);
        chooser->setProperty("types", QVariantList{
            QVariantMap{{"label", "JPEG"}, {"extensions", QStringList{"jpg", "jpeg"}}},
            QVariantMap{{"label", "PNG"}, {"extensions", QStringList{"png"}}},
        });
        chosen = std::make_unique<QSignalSpy>(chooser, SIGNAL(chosen(QString)));
        cancelled = std::make_unique<QSignalSpy>(chooser, SIGNAL(cancelled()));
        EXPECT_TRUE(waitUntil([&] { return owner->isExposed(); }));
    }

    QObject* part(const char* name) const { return chooser->property(name).value<QObject*>(); }
    QQuickItem* item(const char* name) const { return qobject_cast<QQuickItem*>(part(name)); }
    QObject* listing() const { return chooser->findChild<iv::FolderListing*>(); }
    QString name() const { return item("nameField")->property("text").toString(); }
    QString directory() const { return chooser->property("directory").toString(); }

    void start(const QString& name) {
        QMetaObject::invokeMethod(chooser, "start", Q_ARG(QVariant, dir.path()), Q_ARG(QVariant, name));
        ASSERT_TRUE(waitUntil([&] { return chooser->property("opened").toBool() && window->isExposed(); }));
        ASSERT_TRUE(waitUntil([&] { return !listing()->property("loading").toBool() && directory() == dir.path(); }));
    }

    void click(QQuickItem* target) {
        ASSERT_NE(target, nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint());
    }

    // Makes an entry current as a click would.
    void pick(const QString& entry) {
        int row = -1;
        QMetaObject::invokeMethod(listing(), "indexOf", Q_RETURN_ARG(int, row), Q_ARG(QString, entry));
        ASSERT_GE(row, 0) << entry.toStdString();
        QQuickItem* list = item("fileList");
        list->setProperty("currentIndex", row);
        QMetaObject::invokeMethod(list, "clicked", Q_ARG(int, row));
    }
};

TEST(FileChooser, ChoosingAnotherTypeChangesTheExtension) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    EXPECT_EQ(f.chooser->property("typeIndex").toInt(), 0);
    QMetaObject::invokeMethod(f.part("typeBox"), "activated", Q_ARG(int, 1));
    EXPECT_EQ(f.name(), QStringLiteral("a.png"));
    EXPECT_EQ(f.part("typeBox")->property("currentIndex").toInt(), 1);
    // Only files of the type are listed.
    EXPECT_TRUE(waitUntil([&] { return f.listing()->property("count").toInt() == 2; }));  // sub and b.png

    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("a.png")));
    EXPECT_EQ(f.cancelled->size(), 0);
}

TEST(FileChooser, TypingAKnownExtensionChoosesItsTypeAndANameWithoutOneGetsTheType) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    QQuickItem* field = f.item("nameField");
    ASSERT_TRUE(waitUntil([&] { return field->hasActiveFocus(); }));
    QTest::keyClick(f.window, Qt::Key_A, Qt::ControlModifier);
    typeText(f.window, QStringLiteral("new.png"));
    EXPECT_EQ(f.name(), QStringLiteral("new.png"));
    EXPECT_EQ(f.chooser->property("typeIndex").toInt(), 1);

    QTest::keyClick(f.window, Qt::Key_A, Qt::ControlModifier);
    typeText(f.window, QStringLiteral("plain"));
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("plain.png")));
}

TEST(FileChooser, SaveSavesTheTypedNameEvenWithAFolderSelected) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("new.jpg"));
    f.pick(QStringLiteral("sub"));
    EXPECT_EQ(f.name(), QStringLiteral("new.jpg")) << "a folder does not take the place of the name";
    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("new.jpg")));
}

TEST(FileChooser, ANameOfAFolderOpensItAndKeepsTheFileName) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("new.jpg"));
    f.item("nameField")->setProperty("text", QStringLiteral("sub"));
    f.click(f.item("acceptButton"));
    EXPECT_EQ(f.chosen->size(), 0);
    EXPECT_TRUE(waitUntil([&] { return f.directory() == f.dir.filePath(QStringLiteral("sub")); }));
    EXPECT_EQ(f.name(), QStringLiteral("new.jpg"));
    EXPECT_TRUE(f.chooser->property("opened").toBool());
}

TEST(FileChooser, ReplacingAFileAsksAndCancelKeepsTheChooser) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("x.jpg"));
    f.pick(QStringLiteral("a.jpg"));
    EXPECT_EQ(f.name(), QStringLiteral("a.jpg"));
    f.click(f.item("acceptButton"));
    QObject* replace = f.part("replaceBox");
    ASSERT_TRUE(waitUntil([&] { return replace->property("opened").toBool(); }));
    EXPECT_EQ(f.chosen->size(), 0);

    QMetaObject::invokeMethod(replace, "reject");
    ASSERT_TRUE(waitUntil([&] { return !replace->property("visible").toBool(); }));
    EXPECT_TRUE(f.chooser->property("opened").toBool());
    EXPECT_EQ(f.chosen->size(), 0);
    EXPECT_EQ(f.cancelled->size(), 0);

    f.click(f.item("acceptButton"));
    ASSERT_TRUE(waitUntil([&] { return replace->property("opened").toBool(); }));
    QMetaObject::invokeMethod(replace, "accept");
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("a.jpg")));
}

TEST(FileChooser, EscapeCancels) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return f.cancelled->size() == 1; }));
    EXPECT_EQ(f.chosen->size(), 0);
}

// The folder menu, name dialog and buttons of a chooser, which has its own of each.
QQuickItem* chooserItem(const ChooserFixture& f, const char* name) {
    return f.chooser->findChild<QQuickItem*>(QString::fromLatin1(name));
}

QObject* chooserObject(const ChooserFixture& f, const char* name) {
    return f.chooser->findChild<QObject*>(QString::fromLatin1(name));
}

// Answers the chooser's name dialog with a name, as typing it and pressing OK would.
void nameInChooser(const ChooserFixture& f, const QString& name) {
    QObject* dialog = chooserObject(f, "chooserNameDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    dialog->findChild<QObject*>(QStringLiteral("nameField"))->setProperty("text", name);
    QMetaObject::invokeMethod(dialog, "submit");
}

// Why: saving into a folder that does not exist yet needed a trip to the file manager. The
// chooser makes one where it is, as other systems' save dialogs do, and goes into it.
// Input: the save chooser in a folder, New Folder named "made", then Save with the name typed
// before. The truth: the folder exists, the chooser shows it, and the name kept goes there.
TEST(FileChooser, NewFolderMakesTheFolderOpensItAndSavesThere) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("new.jpg"));
    f.click(chooserItem(f, "newFolderButton"));
    nameInChooser(f, QStringLiteral("made"));
    const QString made = f.dir.filePath(QStringLiteral("made"));
    EXPECT_TRUE(waitUntil([&] { return f.directory() == made; })) << "in " << f.directory().toStdString();
    EXPECT_TRUE(QFileInfo(made).isDir());
    EXPECT_EQ(f.name(), QStringLiteral("new.jpg")) << "the name typed is kept";
    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), made + QStringLiteral("/new.jpg"));
}

// Why: a name in use must not be taken over, nor the chooser moved anywhere.
// Input: New Folder named "sub", which exists. The truth: the dialog stays open and says why,
// and the chooser is still in the folder it was.
TEST(FileChooser, NewFolderTurnsDownANameInUse) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("new.jpg"));
    QMetaObject::invokeMethod(chooserObject(f, "chooserFolderMenu"), "createIn", Q_ARG(QVariant, f.dir.path()));
    nameInChooser(f, QStringLiteral("sub"));
    QObject* dialog = chooserObject(f, "chooserNameDialog");
    EXPECT_TRUE(dialog->property("opened").toBool());
    EXPECT_FALSE(dialog->findChild<QObject*>(QStringLiteral("nameProblem"))->property("text").toString().isEmpty());
    EXPECT_EQ(f.directory(), f.dir.path());
}

// Why: the chooser's folder tree offers what the browser's does, from the same code, so the
// two cannot drift apart. Input: the menu for "sub", then each action of it. The truth: the
// same four items; Open in File Manager hands over that folder; renaming the folder shown
// keeps the chooser in it under its new name; Move to Trash asks, and No keeps the folder.
TEST(FileChooser, FolderMenuHasTheBrowsersActions) {
    ChooserFixture f(QStringLiteral("save"));
    UrlCatcher catcher(QStringLiteral("file"));
    f.start(QStringLiteral("new.jpg"));
    QObject* folders = chooserObject(f, "chooserFolderMenu");
    ASSERT_NE(folders, nullptr);
    const QString sub = f.dir.filePath(QStringLiteral("sub"));

    QMetaObject::invokeMethod(folders, "popup", Q_ARG(QVariant, sub));
    QObject* menu = folders->findChild<QObject*>(QStringLiteral("folderMenu"));
    ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
    QStringList texts;
    for (int i = 0; i < menu->property("count").toInt(); ++i) {
        QQuickItem* entry = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
        const QString text = entry ? entry->property("text").toString() : QString();
        if (!text.isEmpty())
            texts << text;
    }
    EXPECT_EQ(texts, (QStringList{"&New Folder...", "&Rename...", "Move to &Trash...", "&Open in File Manager"}));
    QMetaObject::invokeMethod(folders->findChild<QObject*>(QStringLiteral("openFolderInFileManagerItem")), "click");
    ASSERT_EQ(catcher.opened.size(), 1);
    EXPECT_EQ(catcher.opened.first(), QUrl::fromLocalFile(sub));

    QMetaObject::invokeMethod(f.chooser, "openFolder", Q_ARG(QVariant, sub));
    ASSERT_TRUE(waitUntil([&] { return f.directory() == sub; }));
    QMetaObject::invokeMethod(folders, "rename", Q_ARG(QVariant, sub));
    nameInChooser(f, QStringLiteral("renamed"));
    const QString renamed = f.dir.filePath(QStringLiteral("renamed"));
    EXPECT_TRUE(waitUntil([&] { return f.directory() == renamed; })) << "in " << f.directory().toStdString();

    QMetaObject::invokeMethod(folders, "trash", Q_ARG(QVariant, renamed));
    QObject* question = folders->findChild<QObject*>(QStringLiteral("trashFolderDialog"));
    ASSERT_TRUE(waitUntil([&] { return question->property("opened").toBool(); }));
    QMetaObject::invokeMethod(question, "reject");
    ASSERT_TRUE(waitUntil([&] { return !question->property("visible").toBool(); }));
    EXPECT_TRUE(QFileInfo(renamed).isDir()) << "No keeps the folder";
}

// The texts of a menu's items that are shown, in order.
QStringList shownItems(QObject* menu) {
    QStringList texts;
    for (int i = 0; i < menu->property("count").toInt(); ++i) {
        QQuickItem* entry = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
        if (entry && entry->isVisible() && !entry->property("text").toString().isEmpty())
            texts << entry->property("text").toString();
    }
    return texts;
}

// Where an entry of the chooser's brief list is, in its window.
QPoint chooserEntryAt(ChooserFixture& f, const QString& name) {
    int row = -1;
    QMetaObject::invokeMethod(f.listing(), "indexOf", Q_RETURN_ARG(int, row), Q_ARG(QString, name));
    QQuickItem* list = f.item("fileList");
    const double rowHeight = list->property("rowHeight").toDouble();
    return list->mapToScene(QPointF(40, 8 + rowHeight * (row + 0.5))).toPoint();
}

// Why: a file chooser is where a file is often found to be misnamed or unwanted, and a folder
// to be missing, so its list offers what the browser does for them; what does not fit where
// the menu is opened is not shown. Input: a right click on a file, on a folder and between the
// entries. The truth: the items shown, Open With among them only where the system has it; a
// right click on an entry also makes it current.
TEST(FileChooser, TheListsMenuSuitsWhatItIsOpenedOn) {
    ChooserFixture f(QStringLiteral("open"));
    f.start(QString());
    QObject* menu = chooserObject(f, "chooserEntryMenu");
    ASSERT_NE(menu, nullptr);
    auto* openWith = f.chooser->findChild<iv::OpenWith*>();
    ASSERT_NE(openWith, nullptr);
    const auto openOn = [&](QPoint at) {
        QTest::mouseClick(f.window, Qt::RightButton, Qt::NoModifier, at);
        EXPECT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
        const QStringList texts = shownItems(menu);
        QMetaObject::invokeMethod(menu, "close");
        EXPECT_TRUE(waitUntil([&] { return !menu->property("visible").toBool(); }));
        return texts;
    };
    const QStringList folder{"&Paste", "&New Folder...", "&Open in File Manager", "Show &Hidden Folders"};
    QStringList onFile = QStringList{"&Copy", "Cu&t", "&Paste", "&Rename...", "Move to &Trash", "&New Folder...",
                                     "&Open in File Manager", "Show &Hidden Folders"};
    if (openWith->available())
        onFile.prepend(QStringLiteral("Open &With..."));
    EXPECT_EQ(openOn(chooserEntryAt(f, QStringLiteral("a.jpg"))).join('|'), onFile.join('|'));
    EXPECT_EQ(f.item("fileList")->property("currentName").toString(), QStringLiteral("a.jpg"));
    EXPECT_EQ(openOn(chooserEntryAt(f, QStringLiteral("sub"))).join('|'),
              QStringList({"&Paste", "&Rename...", "Move to &Trash...", "&New Folder...", "&Open in File Manager",
                           "Show &Hidden Folders"}).join('|'));
    QQuickItem* list = f.item("fileList");
    EXPECT_EQ(openOn(list->mapToScene(QPointF(list->width() - 30, list->height() - 30)).toPoint()).join('|'), folder.join('|'));
}

// Why: F2 and Del act on the list's current entry as in the browser, and only while the list
// has the keys: typed in the name or the filter, they edit the text. Input: a.jpg renamed with
// F2, then trashed with Del; Del on the folder; then Del and F2 in the name field and in the
// filter, over d.jpg. The truth: the files on disk, the renamed file kept current, the folder asked about
// and kept, and no dialog from the fields.
TEST(FileChooser, F2AndDelRenameAndTrashOnlyFromTheList) {
    ChooserFixture f(QStringLiteral("save"));
    touchFile(f.dir.filePath(QStringLiteral("d.jpg")));
    f.start(QStringLiteral("new.jpg"));
    QQuickItem* list = f.item("fileList");
    QObject* names = chooserObject(f, "chooserNameDialog");
    f.pick(QStringLiteral("a.jpg"));
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_F2);
    nameInChooser(f, QStringLiteral("c.jpg"));
    EXPECT_TRUE(waitUntil([&] { return QFileInfo::exists(f.dir.filePath(QStringLiteral("c.jpg"))); }));
    EXPECT_FALSE(QFileInfo::exists(f.dir.filePath(QStringLiteral("a.jpg"))));
    EXPECT_TRUE(waitUntil([&] {
        int row = -1;
        QMetaObject::invokeMethod(f.listing(), "indexOf", Q_RETURN_ARG(int, row), Q_ARG(QString, QStringLiteral("c.jpg")));
        return row >= 0 && list->property("currentIndex").toInt() == row;
    })) << "the renamed file stays current";

    ASSERT_TRUE(waitUntil([&] { return !names->property("visible").toBool(); }));
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_Delete);
    EXPECT_TRUE(waitUntil([&] { return !QFileInfo::exists(f.dir.filePath(QStringLiteral("c.jpg"))); })) << "to the trash, unasked";
    // The file is gone a moment before its job is done, and until then the chooser changes nothing.
    auto* context = f.chooser->findChild<iv::BrowseContext*>();
    ASSERT_TRUE(waitUntil([&] { return !context->property("busy").toBool(); }));

    f.pick(QStringLiteral("sub"));
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_Delete);
    QObject* question = chooserObject(f, "trashFolderDialog");
    ASSERT_TRUE(waitUntil([&] { return question->property("opened").toBool(); }));
    QMetaObject::invokeMethod(question, "reject");
    ASSERT_TRUE(waitUntil([&] { return !question->property("visible").toBool(); }));
    EXPECT_TRUE(QFileInfo(f.dir.filePath(QStringLiteral("sub"))).isDir());

    f.pick(QStringLiteral("d.jpg"));
    f.item("nameField")->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_F2);
    QTest::keyClick(f.window, Qt::Key_Delete);
    QMetaObject::invokeMethod(list->property("filter").value<QObject*>(), "start", Q_ARG(QVariant, QString()));
    ASSERT_TRUE(waitUntil([&] { return list->property("filter").value<QObject*>()->property("open").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_F2);
    QTest::keyClick(f.window, Qt::Key_Delete);
    waitUntil([] { return false; }, 100);
    EXPECT_FALSE(names->property("visible").toBool());
    EXPECT_TRUE(QFileInfo::exists(f.dir.filePath(QStringLiteral("d.jpg"))));
}

// Why: a file is often found in the wrong folder while choosing, so the list copies, cuts and
// pastes files as the browser does, and the keys stay the name field's while it is typed in.
// Input: Ctrl+C on a.jpg and Ctrl+V in sub; Ctrl+X on c.jpg and Ctrl+V in sub; a.jpg pasted
// again into sub, where it now is; Ctrl+C in the name field. The truth: the files on disk, the
// question about the file already there, skipped, and the clipboard left alone by the field.
TEST(FileChooser, CtrlCXAndVCopyAndMoveFilesFromTheList) {
    ChooserFixture f(QStringLiteral("open"));
    touchFile(f.dir.filePath(QStringLiteral("c.jpg")));
    f.start(QString());
    iv::FileClipboard clipboard;
    clipboard.clear();
    QQuickItem* list = f.item("fileList");
    auto* context = f.chooser->findChild<iv::BrowseContext*>();
    const QString sub = f.dir.filePath(QStringLiteral("sub"));
    const auto goTo = [&](const QString& folder) {
        QMetaObject::invokeMethod(f.chooser, "openFolder", Q_ARG(QVariant, folder));
        ASSERT_TRUE(waitUntil([&] { return f.directory() == folder && !f.listing()->property("loading").toBool(); }));
        list->forceActiveFocus();
    };
    const auto pasteIn = [&](const QString& folder) {
        goTo(folder);
        QTest::keyClick(f.window, Qt::Key_V, Qt::ControlModifier);
    };

    f.pick(QStringLiteral("a.jpg"));
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(clipboard.files(), QStringList{f.dir.filePath(QStringLiteral("a.jpg"))});
    EXPECT_FALSE(clipboard.isCut());
    pasteIn(sub);
    EXPECT_TRUE(waitUntil([&] { return QFileInfo::exists(sub + QStringLiteral("/a.jpg")); }));
    ASSERT_TRUE(waitUntil([&] { return !context->busy(); }));
    EXPECT_TRUE(QFileInfo::exists(f.dir.filePath(QStringLiteral("a.jpg")))) << "copied";

    goTo(f.dir.path());
    f.pick(QStringLiteral("c.jpg"));
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_X, Qt::ControlModifier);
    EXPECT_TRUE(clipboard.isCut());
    pasteIn(sub);
    EXPECT_TRUE(waitUntil([&] {
        return QFileInfo::exists(sub + QStringLiteral("/c.jpg")) && !QFileInfo::exists(f.dir.filePath(QStringLiteral("c.jpg")));
    })) << "moved";
    ASSERT_TRUE(waitUntil([&] { return !context->busy(); }));
    EXPECT_TRUE(clipboard.files().isEmpty()) << "what was cut is no longer there";

    clipboard.copyFiles({f.dir.filePath(QStringLiteral("a.jpg"))});
    list->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_V, Qt::ControlModifier);
    QObject* question = chooserObject(f, "chooserConflictDialog");
    ASSERT_NE(question, nullptr);
    ASSERT_TRUE(waitUntil([&] { return question->property("opened").toBool(); }));
    QMetaObject::invokeMethod(question, "choose", Q_ARG(QVariant, int(iv::BrowseContext::SkipExisting)));
    ASSERT_TRUE(waitUntil([&] { return !question->property("visible").toBool() && !context->busy(); }));
    EXPECT_EQ(QDir(sub).entryList(QDir::Files), (QStringList{"a.jpg", "c.jpg"}));

    clipboard.clear();
    f.item("nameField")->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_C, Qt::ControlModifier);
    EXPECT_TRUE(clipboard.files().isEmpty()) << "Ctrl+C in the field copies its text";
}

// Why: the chooser reads no preference, so Ctrl+H and the menu ask its user to turn the switch,
// and the menu shows the switch as given; not from a field, where Ctrl+H is typing. Input:
// Ctrl+H in the list and in the name field, the menu's item with the switch off and on. The
// truth: showHiddenRequested, and the item's check mark.
TEST(FileChooser, CtrlHAndTheMenuAskToShowHiddenFolders) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("new.jpg"));
    QSignalSpy asked(f.chooser, SIGNAL(showHiddenRequested(bool)));
    f.item("fileList")->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_H, Qt::ControlModifier);
    ASSERT_EQ(asked.size(), 1);
    EXPECT_TRUE(asked.at(0).at(0).toBool());
    f.item("nameField")->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_H, Qt::ControlModifier);
    EXPECT_EQ(asked.size(), 1) << "not while typing a name";

    QObject* entries = chooserObject(f, "chooserEntries");
    auto* item = qobject_cast<QQuickItem*>(chooserObject(f, "chooserHiddenItem"));
    ASSERT_TRUE(entries && item);
    EXPECT_FALSE(item->property("checked").toBool());
    QMetaObject::invokeMethod(entries, "popup", Q_ARG(QVariant, QVariant()));
    QMetaObject::invokeMethod(item, "click");
    ASSERT_EQ(asked.size(), 2);
    EXPECT_TRUE(asked.at(1).at(0).toBool());
    EXPECT_FALSE(item->property("checked").toBool()) << "as given, until the user turns it";
    f.chooser->setProperty("showHidden", true);
    EXPECT_TRUE(item->property("checked").toBool());
}

// Why: the program has one switch for hidden folders; the chooser as the program uses it turns
// that switch. Input: an AppFileChooser asked to show them. The truth: the preference.
TEST(FileChooser, TheProgramsChooserTurnsThePreference) {
    auto* preferences = iv::Preferences::instance();
    ASSERT_FALSE(preferences->showHiddenFolders());
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport ImageViewer\nItem { AppFileChooser { objectName: \"chooser\" } }", QUrl());
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr) << component.errorString().toStdString();
    QObject* chooser = root->findChild<QObject*>(QStringLiteral("chooser"));
    ASSERT_NE(chooser, nullptr);
    QMetaObject::invokeMethod(chooser, "showHiddenRequested", Q_ARG(bool, true));
    EXPECT_TRUE(preferences->showHiddenFolders());
    EXPECT_TRUE(chooser->property("showHidden").toBool());
    preferences->setShowHiddenFolders(false);
}

// Why: the chooser is large and worth resizing, so it is a window of its own that the system
// decorates, moves and resizes, rather than a sheet drawn inside the main window, which could
// do none of it. Input: the chooser opened over its window. The truth is the windows: two of
// them, the chooser marked a dialog, modal, and belonging to the window it was declared in.
// Why: Escape closes the chooser, but while the path is being edited it only ends that, as
// it does in the browser; the chooser's own Escape waits for what has the keys to pass it on.
// Input: the path bar of the chooser put in editing, then Escape twice. The truth is the
// chooser open after the first, with the editing ended, and cancelled after the second.
TEST(FileChooser, EscapeWhileEditingThePathOnlyEndsTheEditing) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    auto* bar = f.chooser->findChild<QQuickItem*>(QStringLiteral("chooserPathBar"));
    ASSERT_NE(bar, nullptr);
    QMetaObject::invokeMethod(bar, "edit");
    ASSERT_TRUE(waitUntil([&] { return bar->property("editing").toBool(); }));
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return !bar->property("editing").toBool(); }));
    EXPECT_TRUE(f.chooser->property("opened").toBool());
    EXPECT_EQ(f.cancelled->size(), 0);

    f.item("fileList")->forceActiveFocus();
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_TRUE(waitUntil([&] { return f.cancelled->size() == 1; }));
}

TEST(FileChooser, IsADialogWindowOfItsOwnOverItsWindow) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    ASSERT_NE(f.window, nullptr);
    EXPECT_NE(f.window, f.owner);
    EXPECT_EQ(f.window->transientParent(), f.owner);
    EXPECT_EQ(f.window->flags() & Qt::WindowType_Mask, Qt::Dialog);
    EXPECT_NE(f.window->modality(), Qt::NonModal);
    EXPECT_TRUE(f.window->isVisible());
}

// Why: a chooser made larger stays so; opening it at its first size each time would undo it.
// Input: the chooser opened, resized, closed and opened again. The truth is its size then,
// which is kept in the settings (of the test's own home).
// Why: Brief and Details are icons, so their names are in the tips, and an icon missing from
// the resources would leave them blank. Input: the chooser; the truth is the buttons' names.
TEST(FileChooser, TheViewButtonsShowIconsAndNameThemselves) {
    ChooserFixture f(QStringLiteral("open"));
    f.start(QString());
    for (const auto& [name, tip] : {std::pair{"briefButton", "Brief"}, std::pair{"detailsButton", "Details"}}) {
        auto* button = f.chooser->findChild<QQuickItem*>(QString::fromLatin1(name));
        ASSERT_NE(button, nullptr) << name;
        EXPECT_EQ(button->property("tip").toString(), QString::fromLatin1(tip));
        auto* icon = button->property("contentItem").value<QQuickItem*>();
        ASSERT_NE(icon, nullptr) << name;
        EXPECT_TRUE(icon->property("valid").toBool()) << name;
    }
}

TEST(FileChooser, KeepsTheSizeItWasGiven) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    f.window->resize(760, 520);
    ASSERT_TRUE(waitUntil([&] { return f.window->width() == 760 && f.window->height() == 520; }));
    QMetaObject::invokeMethod(f.chooser, "close");
    ASSERT_TRUE(waitUntil([&] { return !f.window->isVisible(); }));
    f.window->resize(400, 300);  // as if the window had been made anew at another size

    f.start(QStringLiteral("a.jpg"));
    EXPECT_EQ(f.window->width(), 760);
    EXPECT_EQ(f.window->height(), 520);
}

TEST(FileChooser, OpenEntersFoldersAndOpensFiles) {
    ChooserFixture f(QStringLiteral("open"));
    f.chooser->setProperty("types", QVariantList{QVariantMap{{"label", "All files"}, {"extensions", QStringList{}}}});
    f.start(QString());
    QQuickItem* list = f.item("fileList");
    ASSERT_TRUE(waitUntil([&] { return list->hasActiveFocus(); }));
    QTest::keyClick(f.window, Qt::Key_Down);  // the first entry, the folder
    EXPECT_EQ(list->property("currentIndex").toInt(), 0);
    QTest::keyClick(f.window, Qt::Key_Return);
    EXPECT_TRUE(waitUntil([&] { return f.directory() == f.dir.filePath(QStringLiteral("sub")); }));
    EXPECT_EQ(f.chosen->size(), 0);
    QTest::keyClick(f.window, Qt::Key_Backspace);
    EXPECT_TRUE(waitUntil([&] { return f.directory() == f.dir.path(); }));

    ASSERT_TRUE(waitUntil([&] { return f.listing()->property("count").toInt() == 3; }));
    f.pick(QStringLiteral("b.png"));
    EXPECT_EQ(f.name(), QStringLiteral("b.png"));
    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("b.png")));
}

// Why: in the chooser, typing in the list filters it at once, without a field taking room
// until then; the best fit becomes current so that Enter opens it, and Esc gives the whole list
// and the keys back. Input: a.jpg, b.png and sub; "b" typed, Enter; then "/" and Esc. The truth
// is the filter's field and text, the rows, and the file chosen.
TEST(FileChooser, TypingInTheListFiltersItAndEnterOpensTheBestFit) {
    ChooserFixture f(QStringLiteral("open"));
    f.chooser->setProperty("types", QVariantList{QVariantMap{{"label", "All files"}, {"extensions", QStringList{}}}});
    f.start(QString());
    QQuickItem* list = f.item("fileList");
    ASSERT_TRUE(waitUntil([&] { return list->hasActiveFocus(); }));
    auto* field = f.chooser->findChild<QQuickItem*>(QStringLiteral("filterField"));
    ASSERT_NE(field, nullptr);
    EXPECT_FALSE(field->isVisible());

    QTest::keyClick(f.window, Qt::Key_B);
    EXPECT_TRUE(field->isVisible());
    EXPECT_TRUE(field->hasActiveFocus());
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("b"));
    EXPECT_EQ(f.listing()->property("count").toInt(), 2) << "sub holds no b";
    QTest::keyClick(f.window, Qt::Key_P);
    EXPECT_EQ(f.listing()->property("count").toInt(), 1);
    EXPECT_EQ(list->property("currentIndex").toInt(), 0);
    QTest::keyClick(f.window, Qt::Key_Return);
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.filePath(QStringLiteral("b.png")));
}

// Why: Esc leaves the filter: the whole list comes back and the keys return to it, so that the
// arrows move in it again. Input: "/" in the list, then "a" and Esc. The truth is the field,
// the rows and where the keys are.
TEST(FileChooser, EscapeInTheFilterGivesTheWholeListBack) {
    ChooserFixture f(QStringLiteral("open"));
    f.chooser->setProperty("types", QVariantList{QVariantMap{{"label", "All files"}, {"extensions", QStringList{}}}});
    f.start(QString());
    QQuickItem* list = f.item("fileList");
    ASSERT_TRUE(waitUntil([&] { return list->hasActiveFocus(); }));
    auto* field = f.chooser->findChild<QQuickItem*>(QStringLiteral("filterField"));
    QTest::keyClick(f.window, Qt::Key_Slash);
    EXPECT_TRUE(field->hasActiveFocus());
    EXPECT_EQ(field->property("text").toString(), QString()) << "/ only opens it";
    QTest::keyClick(f.window, Qt::Key_A);
    EXPECT_EQ(f.listing()->property("count").toInt(), 1);
    QTest::keyClick(f.window, Qt::Key_Escape);
    EXPECT_FALSE(field->isVisible());
    EXPECT_TRUE(list->hasActiveFocus());
    EXPECT_EQ(f.listing()->property("count").toInt(), 3);
    EXPECT_EQ(f.chosen->size(), 0);
    EXPECT_EQ(f.cancelled->size(), 0) << "Esc in the filter does not leave the chooser";
}

TEST(FileChooser, FolderModeChoosesTheSelectedFolderOrElseTheOneShown) {
    ChooserFixture f(QStringLiteral("folder"));
    f.start(QString());
    EXPECT_EQ(f.listing()->property("count").toInt(), 1) << "folders only";
    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 1);
    EXPECT_EQ(f.chosen->at(0).at(0).toString(), f.dir.path());

    f.start(QString());
    f.pick(QStringLiteral("sub"));
    EXPECT_EQ(f.item("acceptButton")->property("text").toString(), QStringLiteral("Choose “sub”"));
    f.click(f.item("acceptButton"));
    ASSERT_EQ(f.chosen->size(), 2);
    EXPECT_EQ(f.chosen->at(1).at(0).toString(), f.dir.filePath(QStringLiteral("sub")));
}

// Why: the name, the type and the two buttons beside them are read as two rows; a field
// taller than the list below it, or a button off its field's line, looks careless. Input: the
// chooser saving. The truth is the items' places and sizes in the window: each row's field
// and button are as high as each other and start at the same height.
TEST(FileChooser, EachFieldIsAsHighAsItsButtonAndOnItsLine) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    QQuickItem* name = f.item("nameField");
    QQuickItem* type = f.item("typeBox");
    QQuickItem* save = f.item("acceptButton");
    auto* cancel = f.chooser->findChild<QQuickItem*>(QStringLiteral("cancelButton"));
    ASSERT_NE(cancel, nullptr);
    const auto top = [](QQuickItem* item) { return item->mapToScene(QPointF()).y(); };
    EXPECT_EQ(name->height(), type->height());
    EXPECT_EQ(name->height(), save->height());
    EXPECT_EQ(type->height(), cancel->height());
    EXPECT_EQ(top(name), top(save));
    EXPECT_EQ(top(type), top(cancel));
    EXPECT_EQ(save->width(), cancel->width());
}

// Why: the places, the folders and the files are three lists side by side and are to read as
// such: on the same colour, each framed, and with the same gap between them across as down.
// Input: the chooser saving, in the window's palette from Theme. The truth is the frames'
// places, and the colour of an empty spot of each list against Theme.base.
TEST(FileChooser, ThePlacesTheFoldersAndTheFilesAreListsAlike) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    auto* places = f.chooser->findChild<QQuickItem*>(QStringLiteral("placesView"));
    QQuickItem* files = f.item("fileList");
    ASSERT_NE(places, nullptr);
    QQuickItem* placesFrame = places->parentItem();
    QQuickItem* tree = f.chooser->findChild<QQuickItem*>(QStringLiteral("chooserTree"));
    ASSERT_NE(tree, nullptr);
    QQuickItem* treeFrame = tree->parentItem()->parentItem();  // the tree, its loader, the frame
    const QRectF placesBox = placesFrame->mapRectToScene(placesFrame->boundingRect());
    const QRectF treeBox = treeFrame->mapRectToScene(treeFrame->boundingRect());
    const QRectF filesBox = files->mapRectToScene(files->boundingRect());
    const double down = treeBox.top() - placesBox.bottom();
    const double across = filesBox.left() - placesBox.right();
    EXPECT_GT(down, 0);
    EXPECT_EQ(down, across);

    QObject* theme = f.engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    const QColor base = theme->property("base").value<QColor>();
    const QImage shot = f.window->grabWindow();
    const auto near = [&](QPointF at) {
        const QColor c = shot.pixelColor(at.toPoint());
        return std::abs(c.red() - base.red()) + std::abs(c.green() - base.green()) + std::abs(c.blue() - base.blue()) <= 6;
    };
    EXPECT_TRUE(near(placesBox.bottomLeft() + QPointF(placesBox.width() / 2, -6))) << "below the last place";
    EXPECT_TRUE(near(treeBox.bottomLeft() + QPointF(treeBox.width() - 30, -3))) << "the tree, near its foot";
    EXPECT_TRUE(near(filesBox.bottomLeft() + QPointF(filesBox.width() / 2, -10))) << "below the files";
}

// Why: Places, Directories and both file-list modes share one focus indicator. Moving
// the keys must light exactly that frame, keep other selections inactive, and leave
// geometry unchanged. Places is navigation-only; Delete must not remove a file, and in the
// tree it asks about the folder, as in the browser.
TEST(FileChooser, PaneFramesFollowKeyboardFocusInPlacesTreeBriefAndDetails) {
    ChooserFixture f(QStringLiteral("save"));
    f.start(QStringLiteral("a.jpg"));
    auto* places = f.chooser->findChild<QQuickItem*>("placesView");
    auto* tree = f.chooser->findChild<QQuickItem*>("chooserTree");
    auto* files = f.item("fileList");
    auto* placesFrame = f.chooser->findChild<QQuickItem*>("placesFrame");
    auto* treeFrame = f.chooser->findChild<QQuickItem*>("chooserTreeFrame");
    auto* fileFrame = files ? files->findChild<QQuickItem*>("fileListFrame") : nullptr;
    ASSERT_NE(places, nullptr);
    ASSERT_NE(tree, nullptr);
    ASSERT_NE(files, nullptr);
    ASSERT_NE(placesFrame, nullptr);
    ASSERT_NE(treeFrame, nullptr);
    ASSERT_NE(fileFrame, nullptr);
    QObject* theme = f.engine.singletonInstance<QObject*>("ImageViewer", "Theme");
    const QColor accent = theme->property("paneFocusFrame").value<QColor>();
    const QColor quiet = theme->property("paneFrame").value<QColor>();
    const QList<QQuickItem*> frames{placesFrame, treeFrame, fileFrame};
    const QList<QQuickItem*> contents{places, tree, files};
    for (int index = 0; index < contents.size(); ++index) {
        SCOPED_TRACE(index);
        contents[index]->forceActiveFocus();
        QCoreApplication::processEvents();
        const QImage picture = grabIfShown(*f.window);
        ASSERT_FALSE(picture.isNull());
        for (int other = 0; other < frames.size(); ++other) {
            EXPECT_EQ(frames[other]->property("focused").toBool(), index == other);
            const auto* border = frames[other]->property("border").value<QObject*>();
            ASSERT_NE(border, nullptr);
            EXPECT_EQ(border->property("color").value<QColor>(), index == other ? accent : quiet);
            EXPECT_GT(frames[other]->property("radius").toDouble(), 0);
            if (index == other) {
                const QPoint edge = frames[other]->mapToScene(QPointF(0, frames[other]->height() / 2)).toPoint();
                const QColor painted = picture.pixelColor(edge);
                EXPECT_GT(painted.green(), painted.red()) << "the frame is visibly accented";
                EXPECT_LT(painted.green(), theme->property("accent").value<QColor>().green() - 30)
                    << "a large frame must be quieter than the full accent";
            }
        }
        QTest::keyClick(f.window, Qt::Key_Delete);
        EXPECT_TRUE(QFile::exists(f.dir.filePath(QStringLiteral("a.jpg"))));
        if (contents[index] == tree) {
            // In the tree it is for the folder, as in the browser: asked first, and No keeps it.
            QObject* question = f.chooser->findChild<QObject*>(QStringLiteral("trashFolderDialog"));
            ASSERT_TRUE(waitUntil([&] { return question->property("opened").toBool(); }));
            QMetaObject::invokeMethod(question, "reject");
            ASSERT_TRUE(waitUntil([&] { return !question->property("visible").toBool(); }));
            EXPECT_TRUE(QDir(f.dir.path()).exists());
        }
    }
    const QSizeF before = fileFrame->size();
    files->setProperty("details", true);
    EXPECT_TRUE(fileFrame->property("focused").toBool());
    EXPECT_EQ(fileFrame->size(), before);
    f.item("nameField")->forceActiveFocus();
    EXPECT_FALSE(fileFrame->property("focused").toBool());
}

}  // namespace
