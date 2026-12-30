#include "ui_test_support.h"

#include "core/color/haze.h"
#include "core/color/oklab.h"
#include "core/edit/image_ops.h"
#include "core/color/white_balance.h"
#include "ui/viewer/picture_edge.h"
#include "ui/tools/adjust/color_table_list.h"
#include "ui/tools/adjust/tone_graph_view.h"
#include "ui/tools/adjust/white_balance_ramps.h"
#include "ui/settings/preferences.h"
#include "kit/controls/slider_scale.h"

#include <QMatrix4x4>
#include <QVector3D>
#include <numeric>

TEST(LosslessJpeg, IsOfferedOnlyWhenEveryFileIsAJpeg) {
    BrowseContext context;
    EXPECT_TRUE(context.allJpeg({QStringLiteral("/a/b.jpg"), QStringLiteral("/a/C.JPEG")}));
    EXPECT_FALSE(context.allJpeg({QStringLiteral("/a/b.jpg"), QStringLiteral("/a/c.png")}));
    EXPECT_FALSE(context.allJpeg({}));
}

TEST(LosslessJpeg, ChangesFilesInPlaceAndTellsWhatShowsThem) {
    FileOpsFixture f(2);
    writeWideJpeg(f.path(QStringLiteral("a.jpg")));
    writeWideJpeg(f.path(QStringLiteral("b.jpg")));
    QSignalSpy edited(&f.context, &BrowseContext::filesEdited);

    f.context.editJpegs({f.path(QStringLiteral("a.jpg")), f.path(QStringLiteral("b.jpg"))}, BrowseContext::RotateClockwise, false);
    f.settle([&] { return edited.count() == 1; });
    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    EXPECT_EQ(edited.front().front().toStringList(), (QStringList{f.path(QStringLiteral("a.jpg")), f.path(QStringLiteral("b.jpg"))}));
    EXPECT_EQ(jpegSize(f.path(QStringLiteral("a.jpg"))), QSize(32, 64));
    EXPECT_EQ(jpegSize(f.path(QStringLiteral("b.jpg"))), QSize(32, 64));

    // An upright file has no orientation to apply, so nothing changes and nothing is reported.
    f.context.editJpegs({f.path(QStringLiteral("a.jpg"))}, BrowseContext::ApplyOrientation, false);
    f.settle([&] { return true; });
    EXPECT_TRUE(f.problems.isEmpty());
    EXPECT_EQ(edited.count(), 1);
}

TEST(LosslessJpeg, ReportsAnEdgeThatNeedsTrimmingAndTrimsWhenAllowed) {
    FileOpsFixture f(1);
    writeWideJpeg(f.path(QStringLiteral("a.jpg")), 40);
    f.context.editJpegs({f.path(QStringLiteral("a.jpg"))}, BrowseContext::FlipVertical, false);
    f.settle([&] { return !f.problems.isEmpty(); });
    ASSERT_EQ(f.problems.size(), 1);
    EXPECT_TRUE(f.problems.front().startsWith(QStringLiteral("a.jpg: "))) << f.problems.front().toStdString();
    EXPECT_TRUE(f.problems.front().contains(QStringLiteral("trimmed"))) << f.problems.front().toStdString();
    EXPECT_EQ(jpegSize(f.path(QStringLiteral("a.jpg"))), QSize(64, 40));

    f.problems.clear();
    f.context.editJpegs({f.path(QStringLiteral("a.jpg"))}, BrowseContext::FlipVertical, true);
    f.settle([&] { return jpegSize(f.path(QStringLiteral("a.jpg"))) == QSize(64, 32); });
    EXPECT_TRUE(f.problems.isEmpty());
}

TEST(LosslessJpeg, ConvertsToJxlAndSelectsTheResult) {
    BrowseContext probe;
    if (!probe.canConvertToJxl()) {
        GTEST_SKIP() << "built without JPEG XL";
    }
    FileOpsFixture f(2);
    f.context.convertToJxl({f.path(QStringLiteral("a.jpg"))}, false);
    f.settle([&] { return f.context.fileCount() == 3; });
    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    EXPECT_TRUE(QFileInfo::exists(f.path(QStringLiteral("a.jxl"))));
    EXPECT_TRUE(QFileInfo::exists(f.path(QStringLiteral("a.jpg"))));
    EXPECT_EQ(f.context.selectedPaths(), QStringList{f.path(QStringLiteral("a.jxl"))});

    // Once more, the existing file is reported and left as it is.
    f.context.convertToJxl({f.path(QStringLiteral("a.jpg"))}, false);
    f.settle([&] { return !f.problems.isEmpty(); });
    EXPECT_TRUE(f.problems.front().contains(QStringLiteral("a.jxl already exists"))) << f.problems.front().toStdString();

    // The original goes to the trash only when asked, and only after its conversion.
    const QString unique = QStringLiteral("jxl-%1.jpg").arg(QCoreApplication::applicationPid());
    ASSERT_TRUE(QFile::rename(f.path(QStringLiteral("b.jpg")), f.path(unique)));
    f.problems.clear();
    f.context.convertToJxl({f.path(unique)}, true);
    f.settle([&] { return QFileInfo::exists(f.path(QFileInfo(unique).baseName() + QStringLiteral(".jxl"))) && !QFileInfo::exists(f.path(unique)); });
    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    EXPECT_TRUE(isInTrash(unique));
}

TEST(LosslessJpeg, AnImageOnScreenLoadsAgainAfterAnEdit) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.jpg"));
    writeWideJpeg(path);
    ViewFixture f;
    f.view->setSource(path);
    ASSERT_TRUE(waitUntil([&] { return f.view->status() == ImageView::Status::Ready; }));
    ASSERT_EQ(f.view->imageWidth(), 64);

    ASSERT_TRUE(iv::transformJpegFile(QFileInfo(path).filesystemFilePath(), iv::JpegEdit::RotateClockwise));
    f.view->reload();
    EXPECT_TRUE(waitUntil([&] { return f.view->status() == ImageView::Status::Ready && f.view->imageWidth() == 32; }));
    EXPECT_EQ(f.view->imageHeight(), 64);
}

TEST(LosslessJpeg, AsksFirstUnlessToldNotTo) {
    QTemporaryDir dir;
    writeWideJpeg(dir.filePath(QStringLiteral("a.jpg")));
    writeJpeg(dir.filePath(QStringLiteral("b.jpg")));
    QImage(8, 8, QImage::Format_RGB32).save(dir.filePath(QStringLiteral("c.png")));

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
            width: 800; height: 600; visible: true
            property alias context: context
            property alias actions: actions
            BrowseContext { id: context }
            FileActions { id: actions; context: context; viewing: false }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    context->openPath(dir.filePath(QStringLiteral("a.jpg")));
    ASSERT_TRUE(waitUntil([&] { return context->fileCount() == 3 && context->selectedCount() == 1; }));

    auto* rotate = actions->property("rotateClockwiseAction").value<QObject*>();
    EXPECT_TRUE(actions->property("jpegTargets").toBool());
    EXPECT_TRUE(rotate->property("enabled").toBool());
    context->selectAll();
    EXPECT_FALSE(actions->property("jpegTargets").toBool()) << "c.png is not a JPEG";
    EXPECT_FALSE(rotate->property("enabled").toBool());
    context->clickFile(0);
    EXPECT_TRUE(rotate->property("enabled").toBool());

    auto* dialog = actions->findChild<QObject*>(QStringLiteral("jpegEditDialog"));
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(rotate, "trigger");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(dialog->property("title").toString(), QStringLiteral("Rotate 90° Clockwise"));
    EXPECT_TRUE(dialog->property("text").toString().startsWith(QStringLiteral("a.jpg will change in place")));
    EXPECT_EQ(jpegSize(dir.filePath(QStringLiteral("a.jpg"))), QSize(64, 32)) << "nothing happens before the answer";

    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* dontAsk = findNamed(content, QStringLiteral("dontAskCheck"));
    ASSERT_NE(dontAsk, nullptr);
    dontAsk->setProperty("checked", true);
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && jpegSize(dir.filePath(QStringLiteral("a.jpg"))) == QSize(32, 64); }));

    // From now on it goes straight ahead, until the menu turns asking back on.
    auto* ask = actions->property("askBeforeEditingAction").value<QObject*>();
    EXPECT_FALSE(ask->property("checked").toBool());
    QMetaObject::invokeMethod(rotate, "trigger");
    EXPECT_FALSE(dialog->property("visible").toBool());
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && jpegSize(dir.filePath(QStringLiteral("a.jpg"))) == QSize(64, 32); }));
    QMetaObject::invokeMethod(ask, "toggle");
    EXPECT_TRUE(ask->property("checked").toBool());
    QMetaObject::invokeMethod(rotate, "trigger");
    EXPECT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    QMetaObject::invokeMethod(dialog, "reject");
}

TEST(LosslessJpeg, WarnsWhenTheOriginalsGoToTheTrash) {
    BrowseContext probe;
    if (!probe.canConvertToJxl()) {
        GTEST_SKIP() << "built without JPEG XL";
    }
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 800; height: 600; visible: true
            property alias context: context
            property alias actions: actions
            BrowseContext { id: context }
            FileActions { id: actions; context: context; viewing: false }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    context->openPath(dir.filePath(QStringLiteral("a.jpg")));
    ASSERT_TRUE(waitUntil([&] { return context->selectedCount() == 1; }));

    auto* dialog = actions->findChild<QObject*>(QStringLiteral("jxlDialog"));
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(actions->property("convertToJxlAction").value<QObject*>(), "trigger");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(dialog->property("kind").toString(), QStringLiteral("question"));
    EXPECT_TRUE(dialog->property("text").toString().contains(QStringLiteral("is kept")));

    QQuickItem* trash = findNamed(dialog->property("contentItem").value<QQuickItem*>(), QStringLiteral("trashOriginalsCheck"));
    ASSERT_NE(trash, nullptr);
    QMetaObject::invokeMethod(trash, "toggle");
    QMetaObject::invokeMethod(trash, "toggled");
    EXPECT_EQ(dialog->property("kind").toString(), QStringLiteral("warning"));
    EXPECT_TRUE(dialog->property("text").toString().contains(QStringLiteral("then goes to the trash")));
    // Left as it was found, as the choice is remembered.
    QMetaObject::invokeMethod(trash, "toggle");
    QMetaObject::invokeMethod(trash, "toggled");
    QMetaObject::invokeMethod(dialog, "reject");
}

TEST(SaveAs, OffersOnlyWhatCanBeWritten) {
    BrowseContext context;
    const QVariantList types = context.saveTypes();
    EXPECT_TRUE(std::ranges::any_of(types, [](const QVariant& type) {
        return type.toMap().value(QStringLiteral("extensions")).toStringList() == QStringList{QStringLiteral("png")};
    }));
    EXPECT_EQ(context.saveFormat(QStringLiteral("/a/b.JPG")), QStringLiteral("jpeg"));
    EXPECT_EQ(context.saveFormat(QStringLiteral("/a/b.tiff")), QStringLiteral("tiff"));
    EXPECT_EQ(context.saveFormat(QStringLiteral("/a/b.bmp")), QString());
    EXPECT_EQ(context.saveFormat(QStringLiteral("/a/b")), QString());
}

TEST(SaveAs, WritesTheFormatAndMakesTheResultCurrent) {
    FileOpsFixture f(1);
    QSignalSpy edited(&f.context, &BrowseContext::filesEdited);
    f.context.saveAs(f.path(QStringLiteral("a.jpg")), 0, f.path(QStringLiteral("a.png")), {});
    f.settle([&] { return f.context.fileCount() == 2; });
    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    EXPECT_EQ(f.context.selectedPaths(), QStringList{f.path(QStringLiteral("a.png"))});
    EXPECT_EQ(f.context.currentName(), QStringLiteral("a.png"));
    ASSERT_EQ(edited.count(), 1);
    const auto opened = iv::openImageSource(QFileInfo(f.path(QStringLiteral("a.png"))).filesystemFilePath());
    ASSERT_TRUE(opened);
    EXPECT_EQ((*opened)->subimages().front().stored.container, "PNG");

    f.context.saveAs(f.path(QStringLiteral("a.jpg")), 0, f.path(QStringLiteral("a.bmp")), {});
    f.settle([&] { return !f.problems.isEmpty(); });
    ASSERT_EQ(f.problems.size(), 1);
    EXPECT_TRUE(f.problems.front().startsWith(QStringLiteral("a.bmp: "))) << f.problems.front().toStdString();
}

TEST(SaveAs, TheOptionsReachTheWriter) {
    FileOpsFixture f(1);
    writeJpeg(f.path(QStringLiteral("a.jpg")), {.width = 64, .height = 64, .pixel = [](int x, int y) {
                  return iv::test::Rgb{static_cast<std::uint8_t>(x * 4), static_cast<std::uint8_t>((x ^ y) * 4), static_cast<std::uint8_t>(y * 4)};
              }});
    const auto save = [&](const QString& name, const QVariantMap& options) {
        f.context.saveAs(f.path(QStringLiteral("a.jpg")), 0, f.path(name), options);
        f.settle([&] { return QFileInfo::exists(f.path(name)); });
        EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    };
    save(QStringLiteral("low.jpg"), {{QStringLiteral("quality"), 20}, {QStringLiteral("progressive"), false}});
    save(QStringLiteral("high.jpg"), {{QStringLiteral("quality"), 98}, {QStringLiteral("chroma"), QStringLiteral("4:4:4")}});
    EXPECT_LT(FileOpsFixture::size(f.path(QStringLiteral("low.jpg"))), FileOpsFixture::size(f.path(QStringLiteral("high.jpg"))));
    const auto read = [&](const QString& name) {
        QFile file(f.path(name));
        EXPECT_TRUE(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        return iv::test::decodeJpeg({bytes.begin(), bytes.end()});
    };
    EXPECT_FALSE(read(QStringLiteral("low.jpg")).progressive);
    EXPECT_TRUE(read(QStringLiteral("high.jpg")).progressive);
}

TEST(SaveAs, TheOptionsDialogStartsTheSave) {
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 800; height: 600; visible: true
            property alias context: context
            property alias actions: actions
            BrowseContext { id: context }
            FileActions { id: actions; context: context; viewing: false }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    context->openPath(dir.filePath(QStringLiteral("a.jpg")));
    ASSERT_TRUE(waitUntil([&] { return context->selectedCount() == 1; }));
    EXPECT_TRUE(actions->property("saveAsAction").value<QObject*>()->property("enabled").toBool());

    auto* dialog = actions->findChild<QObject*>(QStringLiteral("saveOptionsDialog"));
    ASSERT_NE(dialog, nullptr);
    const QString target = dir.filePath(QStringLiteral("b.jpg"));
    QMetaObject::invokeMethod(actions, "chooseSaveOptions", Q_ARG(QVariant, dir.filePath(QStringLiteral("a.jpg"))),
                              Q_ARG(QVariant, 0), Q_ARG(QVariant, target), Q_ARG(QVariant, QVariant()));
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(dialog->property("title").toString(), QStringLiteral("Save As JPEG"));
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* note = findNamed(content, QStringLiteral("recompressNote"));
    ASSERT_NE(note, nullptr);
    EXPECT_TRUE(note->isVisible()) << "a JPEG saved as JPEG loses quality";
    QQuickItem* quality = findNamed(content, QStringLiteral("qualitySlider"));
    ASSERT_NE(quality, nullptr);
    EXPECT_EQ(quality->property("value").toInt(), 90);
    EXPECT_TRUE(findNamed(content, QStringLiteral("keepMetadataCheck"))->property("checked").toBool());

    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && context->currentName() == QStringLiteral("b.jpg"); }));
    EXPECT_TRUE(QFileInfo::exists(target));
}

// Why: converting to sRGB or to 8 bits takes from the picture what cannot be brought back, so it is
// offered but off, only where it means something, and never done by a save that does not ask. Input:
// the dialog for several formats, both boxes ticked and accepted. The truth: which boxes show, the
// options given for the save, and those kept for saving without asking.
TEST(SaveAs, ConversionsAreOfferedButNeverMadeUnasked) {
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 800; height: 600; visible: true
            property alias context: context
            property alias dialog: dialog
            BrowseContext { id: context }
            SaveOptionsDialog { id: dialog; context: context }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* dialog = root->property("dialog").value<QObject*>();
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* srgb = findNamed(content, QStringLiteral("srgbCheck"));
    QQuickItem* eightBits = findNamed(content, QStringLiteral("eightBitsCheck"));
    ASSERT_TRUE(srgb && eightBits);
    const auto open = [&](const QString& format, const QString& name) {
        dialog->setProperty("format", format);
        dialog->setProperty("source", dir.filePath(QStringLiteral("a.jpg")));
        dialog->setProperty("target", dir.filePath(name));
        QMetaObject::invokeMethod(dialog, "open");
        return waitUntil([&] { return dialog->property("opened").toBool(); });
    };
    const auto call = [&](const char* function, const QVariant& argument = {}) {
        QVariant result;
        if (argument.isValid()) {
            QMetaObject::invokeMethod(dialog, function, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, argument));
        } else {
            QMetaObject::invokeMethod(dialog, function, Q_RETURN_ARG(QVariant, result));
        }
        return result.value<QJSValue>().toVariant().toMap();
    };

    ASSERT_TRUE(open(QStringLiteral("jpeg"), QStringLiteral("b.jpg")));
    EXPECT_TRUE(srgb->isVisible());
    EXPECT_FALSE(srgb->property("checked").toBool());
    EXPECT_FALSE(eightBits->isVisible()) << "JPEG has eight anyway";
    QMetaObject::invokeMethod(dialog, "reject");
    ASSERT_TRUE(waitUntil([&] { return !dialog->property("visible").toBool(); }));

    ASSERT_TRUE(open(QStringLiteral("png"), QStringLiteral("b.png")));
    EXPECT_TRUE(eightBits->isVisible());
    EXPECT_FALSE(eightBits->property("checked").toBool());
    srgb->setProperty("checked", true);
    eightBits->setProperty("checked", true);
    const QVariantMap chosen = call("options");
    EXPECT_TRUE(chosen.value(QStringLiteral("toSrgb")).toBool());
    EXPECT_TRUE(chosen.value(QStringLiteral("eightBits")).toBool());
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && QFileInfo::exists(dir.filePath(QStringLiteral("b.png"))); }));

    const QVariantMap unasked = call("storedOptions", QStringLiteral("png"));
    EXPECT_TRUE(unasked.contains(QStringLiteral("compressionLevel")));
    EXPECT_FALSE(unasked.value(QStringLiteral("toSrgb")).toBool());
    EXPECT_FALSE(unasked.value(QStringLiteral("eightBits")).toBool());
}

// Why: Save As ends with the format's options, usually right as they were left, so Enter has to
// save rather than do nothing. But with the list of chromas unfolded Enter chooses from it, and on
// Cancel it cancels. Input: Save As JPEG, with Enter pressed in each of the three states. Truth:
// whether the dialog is still open, and the file on the disk.
TEST(SaveAs, EnterSavesUnlessAListIsOpenOrCancelHasTheFocus) {
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 800; height: 600; visible: true
            property alias context: context
            property alias actions: actions
            BrowseContext { id: context }
            FileActions { id: actions; context: context; viewing: false }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    context->openPath(dir.filePath(QStringLiteral("a.jpg")));
    ASSERT_TRUE(waitUntil([&] { return context->selectedCount() == 1; }));
    auto* dialog = actions->findChild<QObject*>(QStringLiteral("saveOptionsDialog"));
    ASSERT_NE(dialog, nullptr);
    const QString target = dir.filePath(QStringLiteral("b.jpg"));
    const auto open = [&] {
        QMetaObject::invokeMethod(actions, "chooseSaveOptions", Q_ARG(QVariant, dir.filePath(QStringLiteral("a.jpg"))),
                                  Q_ARG(QVariant, 0), Q_ARG(QVariant, target), Q_ARG(QVariant, QVariant()));
        return waitUntil([&] { return dialog->property("opened").toBool(); });
    };
    const auto closed = [&] { return waitUntil([&] { return !dialog->property("visible").toBool(); }); };

    // In the unfolded list, Enter takes the entry the arrow moved to.
    ASSERT_TRUE(open());
    QQuickItem* chroma = findNamed(dialog->property("contentItem").value<QQuickItem*>(), QStringLiteral("chromaCombo"));
    ASSERT_NE(chroma, nullptr);
    const int before = chroma->property("currentIndex").toInt();
    auto* list = chroma->property("popup").value<QObject*>();
    ASSERT_NE(list, nullptr);
    chroma->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    ASSERT_TRUE(waitUntil([&] { return list->property("opened").toBool(); }));
    QTest::keyClick(window, before == 0 ? Qt::Key_Down : Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(waitUntil([&] { return !list->property("visible").toBool(); }));
    EXPECT_NE(chroma->property("currentIndex").toInt(), before);
    EXPECT_TRUE(dialog->property("opened").toBool());

    QQuickItem* cancel = nullptr;
    for (auto* button : dialog->property("footer").value<QObject*>()->findChildren<QQuickItem*>()) {
        if (button->inherits("QQuickAbstractButton") && button->property("text").toString() == QStringLiteral("Cancel")) {
            cancel = button;
        }
    }
    ASSERT_NE(cancel, nullptr);
    cancel->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(closed());
    EXPECT_FALSE(context->busy());
    EXPECT_FALSE(QFileInfo::exists(target));

    ASSERT_TRUE(open());
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(closed());
    EXPECT_TRUE(waitUntil([&] { return !context->busy() && QFileInfo::exists(target); }));
}

#ifdef IV_HAVE_WEBP
// Why: Quality means nothing for a lossless save, but hiding it moved the rows below it when
// Lossless was ticked, and left no hint that quality comes back with lossy. Input: Save As WebP,
// Lossless ticked and then unticked. Truth: the slider stays shown, and is enabled only for lossy.
TEST(SaveAs, QualityIsGreyedOutNotHiddenForLossless) {
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 800; height: 600; visible: true
            property alias context: context
            property alias actions: actions
            BrowseContext { id: context }
            FileActions { id: actions; context: context; viewing: false }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    context->openPath(dir.filePath(QStringLiteral("a.jpg")));
    ASSERT_TRUE(waitUntil([&] { return context->selectedCount() == 1; }));
    auto* dialog = actions->findChild<QObject*>(QStringLiteral("saveOptionsDialog"));
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(actions, "chooseSaveOptions", Q_ARG(QVariant, dir.filePath(QStringLiteral("a.jpg"))),
                              Q_ARG(QVariant, 0), Q_ARG(QVariant, dir.filePath(QStringLiteral("b.webp"))),
                              Q_ARG(QVariant, QVariant()));
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* lossless = findNamed(content, QStringLiteral("losslessCheck"));
    QQuickItem* quality = findNamed(content, QStringLiteral("qualitySlider"));
    ASSERT_NE(lossless, nullptr);
    ASSERT_NE(quality, nullptr);

    lossless->setProperty("checked", true);
    EXPECT_TRUE(quality->isVisible());
    EXPECT_FALSE(quality->isEnabled());
    lossless->setProperty("checked", false);
    EXPECT_TRUE(quality->isVisible());
    EXPECT_TRUE(quality->isEnabled());
    QMetaObject::invokeMethod(dialog, "reject");
}
#endif

TEST(Editing, AGrayJpegIsShownAndEditedInOneChannel) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.jpg"));
    const iv::ImageBuffer gray = iv::ImageBuffer::create({120, 80}, iv::PixelFormat::Gray8);
    for (int y = 0; y < 80; ++y) {
        std::memset(gray.row(y), y < 40 ? 60 : 200, 120);
    }
    ASSERT_TRUE(iv::writeImage(QFileInfo(path).filesystemFilePath(), gray, {}, iv::JpegWriteOptions{}, true));

    ViewFixture f;
    ASSERT_TRUE(f.load(path));
    ASSERT_EQ(f.view->status(), ImageView::Status::Ready);
    EXPECT_TRUE(f.view->contrastAdjustable());
    const QImage shot = f.grab();
    const QColor top = shot.pixelColor(200, 200 - 20);  // shown at 1:1 in the middle
    const QColor bottom = shot.pixelColor(200, 200 + 20);
    EXPECT_NEAR(top.red(), 60, 4);
    EXPECT_EQ(top.red(), top.blue());
    EXPECT_NEAR(bottom.green(), 200, 4);

    f.view->crop(QRect(10, 10, 100, 60));
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), 100);
    f.view->resizeImage(50, 30, false);
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), 50);
    f.view->grayscale(1);
    ASSERT_TRUE(settled(f.view));
    f.view->straighten(3, 0, 0, 0, true);
    ASSERT_TRUE(settled(f.view));
    EXPECT_LT(f.view->imageWidth(), 50);
    EXPECT_TRUE(f.view->modified());
}

TEST(Editing, CropUndoRedoAndDiscardChangeWhatIsShown) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedJpeg(dir)));
    EXPECT_TRUE(f.view->editable());
    EXPECT_FALSE(f.view->modified());
    EXPECT_EQ(f.view->imageWidth(), 32);
    EXPECT_EQ(f.view->imageHeight(), 64);

    // Upright pixels, as shown.
    f.view->crop(QRect(0, 8, 32, 40));
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), 32);
    EXPECT_EQ(f.view->imageHeight(), 40);
    EXPECT_TRUE(f.view->modified());
    EXPECT_TRUE(f.view->canUndo());
    EXPECT_FALSE(f.view->editedImage().isNull());

    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageHeight(), 64);
    EXPECT_FALSE(f.view->modified());
    EXPECT_TRUE(f.view->canRedo());
    EXPECT_TRUE(f.view->editedImage().isNull());

    f.view->redo();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageHeight(), 40);

    f.view->discardEdits();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageHeight(), 64);
    EXPECT_FALSE(f.view->modified());
    EXPECT_FALSE(f.view->canUndo());
}

TEST(Editing, CropsOutsideTheImageOrOfAllOfItAreIgnored) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedJpeg(dir)));
    f.view->crop(QRect(0, 0, 32, 64));
    f.view->crop(QRect(10, 10, 30, 10));
    QCoreApplication::processEvents();
    EXPECT_FALSE(f.view->modified());
    EXPECT_EQ(f.view->status(), ImageView::Status::Ready);
}

// Why: Save As in the viewer must keep the transparency of a picture, edited or not, and what
// the view hands over differs between the two. Input: a made-up PNG, half transparent red,
// saved as lossless WebP the way the Save As dialog does it: untouched, cropped and undone,
// and cropped. The truth is the WebP read back: the same colour and alpha as the PNG.
TEST(SaveAs, ATransparentPictureKeepsItsTransparencyEditedOrNot) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("clear.png"));
    QImage image(32, 24, QImage::Format_ARGB32);
    image.fill(qRgba(200, 40, 20, 128));
    ASSERT_TRUE(image.save(path));
    ViewFixture f;
    ASSERT_TRUE(f.load(path));
    BrowseContext context;
    if (context.saveFormat(QStringLiteral("a.webp")).isEmpty()) {
        GTEST_SKIP() << "this build writes no WebP";
    }
    const auto saveAndRead = [&](const QString& name) {
        QSignalSpy edited(&context, &BrowseContext::filesEdited);
        const QString target = dir.filePath(name);
        context.saveAs(path, 0, target, {{QStringLiteral("lossless"), true}}, f.view->editedImage());
        EXPECT_TRUE(waitUntil([&] { return edited.count() == 1; }));
        // Read with the program's reader, as Qt may have none for WebP: blue, green, red, alpha.
        const auto opened = iv::openImageSource(QFileInfo(target).filesystemFilePath());
        const auto tile = opened ? (*opened)->readTile({0, 0, 0, 0}, {}) : std::unexpected(opened.error());
        if (!tile || !tile->hasAlpha()) {
            ADD_FAILURE() << (tile ? "the saved picture has no alpha" : tile.error());
            return QRgb(0);
        }
        const auto* p = reinterpret_cast<const std::uint8_t*>(tile->row(5)) + 5 * 4;
        return qRgba(p[2], p[1], p[0], p[3]);
    };
    EXPECT_FALSE(f.view->editedImage().isValid());
    EXPECT_EQ(saveAndRead(QStringLiteral("untouched.webp")), qRgba(200, 40, 20, 128));

    f.view->crop(QRect(4, 4, 20, 10));
    ASSERT_TRUE(settled(f.view));
    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(saveAndRead(QStringLiteral("undone.webp")), qRgba(200, 40, 20, 128));

    f.view->crop(QRect(4, 4, 20, 10));
    ASSERT_TRUE(settled(f.view));
    ASSERT_TRUE(f.view->editedImage().isValid());
    EXPECT_EQ(saveAndRead(QStringLiteral("cropped.webp")), qRgba(200, 40, 20, 128));
}

TEST(Editing, SaveAsWritesTheEditedImageAndMarksItSaved) {
    QTemporaryDir dir;
    const QString path = writeTurnedJpeg(dir);
    ViewFixture f;
    ASSERT_TRUE(f.load(path));
    f.view->crop(QRect(4, 4, 20, 30));
    ASSERT_TRUE(settled(f.view));
    const QVariant edited = f.view->editedImage();
    ASSERT_TRUE(edited.isValid());

    BrowseContext context;
    QSignalSpy saved(&context, &BrowseContext::editedImageSaved);
    const QString target = dir.filePath(QStringLiteral("cropped.jpg"));
    context.saveAs(path, 0, target, {}, edited);
    ASSERT_TRUE(waitUntil([&] { return saved.count() == 1; }));
    // Upright, so the 20 x 30 rectangle is stored as it is shown.
    EXPECT_EQ(jpegSize(target), QSize(20, 30));

    // Edited further meanwhile, it stays unsaved.
    f.view->crop(QRect(0, 0, 10, 10));
    ASSERT_TRUE(settled(f.view));
    f.view->markSaved(saved.front().front());
    EXPECT_TRUE(f.view->modified());
    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    f.view->markSaved(saved.front().front());
    EXPECT_TRUE(f.view->modified()) << "a handle from before is not the image now";
    f.view->markSaved(f.view->editedImage());
    EXPECT_FALSE(f.view->modified());
}

TEST(Editing, TheCropOverlayDragsToWholePixelsAndCropApplies) {
    QTemporaryDir dir;
    writeTurnedJpeg(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(700, 500);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 64; }));

    QMetaObject::invokeMethod(page, "startCrop");
    EXPECT_TRUE(page->property("cropping").toBool());
    auto* overlay = page->findChild<QQuickItem*>(QStringLiteral("cropOverlay"));
    ASSERT_NE(overlay, nullptr);
    EXPECT_EQ(overlay->property("cropRect").toRect(), QRect(0, 0, 32, 64));
    // The panel slides in and the image refits to the room left.
    ASSERT_TRUE(waitUntil([&] {
        const QPointF corner = image->imageToItem(QPointF(32, 64));
        return image->width() < 500 && corner.x() < image->width();
    }));
    waitUntil([] { return false; }, 300);

    // Drags the bottom right corner to the image position (20.6, 30.4); the edges go to the
    // nearest pixel boundaries.
    const QPointF from = overlay->mapToScene(image->imageToItem(QPointF(32, 64)));
    const QPointF to = overlay->mapToScene(image->imageToItem(QPointF(20.6, 30.4)));
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from.toPoint());
    QTest::mouseMove(&view, ((from + to) / 2).toPoint());
    QTest::mouseMove(&view, to.toPoint());
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, to.toPoint());
    EXPECT_EQ(overlay->property("cropRect").toRect(), QRect(0, 0, 21, 30));

    QMetaObject::invokeMethod(page, "applyCrop");
    EXPECT_FALSE(page->property("cropping").toBool());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 30; }));
    EXPECT_EQ(image->imageWidth(), 21);
    EXPECT_TRUE(image->modified());
}

TEST(Editing, APressOutsideTheImageTakesAnEdgeAndAClickDrawsNothing) {
    QTemporaryDir dir;
    writeTurnedJpeg(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(700, 500);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 64; }));
    QMetaObject::invokeMethod(page, "startCrop");
    auto* overlay = page->findChild<QQuickItem*>(QStringLiteral("cropOverlay"));
    ASSERT_TRUE(waitUntil([&] { return image->width() < 500; }));
    waitUntil([] { return false; }, 300);
    overlay->setProperty("cropRect", QRect(8, 16, 16, 32));
    const auto at = [&](double x, double y) { return overlay->mapToScene(image->imageToItem(QPointF(x, y))).toPoint(); };

    // A click on the image beside the rectangle leaves it alone.
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(2, 4));
    EXPECT_EQ(overlay->property("cropRect").toRect(), QRect(8, 16, 16, 32));

    // Well left of the image and above it: the top left corner, wherever it was grabbed.
    const QPoint outside = at(0, 0) - QPoint(20, 20);
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, outside);
    QTest::mouseMove(&view, outside + (at(4, 8) - at(8, 16)) / 2);
    QTest::mouseMove(&view, outside + (at(4, 8) - at(8, 16)));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, outside + (at(4, 8) - at(8, 16)));
    EXPECT_EQ(overlay->property("cropRect").toRect(), QRect(4, 8, 20, 40));
}

// Every tool on the image leaves moving the picture alone: the right and middle buttons pan,
// and so does the left one while Space is held, without changing what the tool has. Compared
// with where the picture was, as ImageView reports it.
TEST(Editing, ThePictureCanBeMovedWhileCropping) {
    ToolPage f("startCrop");
    auto* overlay = f.page->findChild<QQuickItem*>(QStringLiteral("cropOverlay"));
    ASSERT_NE(overlay, nullptr);
    // In a corner, so that the drags from the middle start outside it.
    overlay->setProperty("cropRect", QRect(0, 0, 20, 20));
    const QRect rect = overlay->property("cropRect").toRect();

    EXPECT_EQ(f.drag(Qt::RightButton, QPoint(-40, -20)), QPointF(-40, -20));
    EXPECT_EQ(f.drag(Qt::MiddleButton, QPoint(30, 10)), QPointF(30, 10));
    QTest::keyPress(&f.view, Qt::Key_Space);
    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(-30, -20));
    QTest::keyRelease(&f.view, Qt::Key_Space);
    EXPECT_EQ(overlay->property("cropRect").toRect(), rect);

    // Without Space the left button is the tool's again.
    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(0, 0));
    EXPECT_NE(overlay->property("cropRect").toRect(), rect);
}

TEST(Straighten, ThePictureCanBeMovedWhileDrawingLines) {
    ToolPage f("startStraighten");
    auto* overlay = f.page->findChild<QQuickItem*>(QStringLiteral("straightenOverlay"));
    ASSERT_NE(overlay, nullptr);

    EXPECT_EQ(f.drag(Qt::RightButton, QPoint(-40, -20)), QPointF(-40, -20));
    EXPECT_EQ(f.drag(Qt::MiddleButton, QPoint(30, 10)), QPointF(30, 10));
    QTest::keyPress(&f.view, Qt::Key_Space);
    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(-30, -20));
    QTest::keyRelease(&f.view, Qt::Key_Space);
    EXPECT_TRUE(overlay->property("lines").toList().isEmpty());

    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(0, 0));
    EXPECT_EQ(overlay->property("lines").toList().size(), 1);
}

// The tools take their colours from outside, which in the program is Theme: a line drawn across
// the middle shows in the colour given for horizontal lines, read back from the window.
TEST(Straighten, LinesAreDrawnInTheColoursGiven) {
    ToolPage f("startStraighten");
    auto* overlay = f.page->findChild<QQuickItem*>(QStringLiteral("straightenOverlay"));
    ASSERT_NE(overlay, nullptr);
    EXPECT_EQ(overlay->property("horizontalColor").value<QColor>(), QColor(0xff, 0xb7, 0x4d)) << "Theme.guideHorizontal";
    overlay->setProperty("horizontalColor", QColor(Qt::magenta));

    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(120, 0)), QPointF(0, 0));
    ASSERT_EQ(overlay->property("lines").toList().size(), 1);
    const QImage shown = grabIfShown(f.view);
    if (shown.isNull()) {
        GTEST_SKIP() << "nothing to grab on this platform";
    }
    const QPointF middle = f.image->mapToScene(QPointF(f.image->width() / 2 + 60, f.image->height() / 2));
    const QColor at = shown.pixelColor((middle * shown.devicePixelRatio()).toPoint());
    EXPECT_GT(at.red(), 200);
    EXPECT_LT(at.green(), 80);
    EXPECT_GT(at.blue(), 200);
}

// Why: what straighten paints around its result and the grid over it are colours of Theme,
// given through the style like the lines, not written into the overlay.
// Input: the Straighten tool as the page sets it up. The truth is the style the overlay was
// given, against Theme's values, and the corner of the result when it can be grabbed.
TEST(Straighten, TheResultIsShownOnTheSurroundOfTheStyle) {
    ToolPage f("startStraighten");
    auto* overlay = f.page->findChild<QQuickItem*>(QStringLiteral("straightenOverlay"));
    ASSERT_NE(overlay, nullptr);
    auto* style = overlay->property("style").value<QObject*>();
    ASSERT_NE(style, nullptr);
    EXPECT_EQ(style->property("surround").value<QColor>(), QColor(0x20, 0x20, 0x20)) << "Theme.imageBackground";
    EXPECT_EQ(style->property("faint").value<QColor>(), QColor(255, 255, 255, 0x46)) << "Theme.toolFaint";

    style->setProperty("surround", QColor(Qt::magenta));
    overlay->setProperty("showResult", true);
    const QImage shown = grabIfShown(f.view);
    if (shown.isNull()) {
        GTEST_SKIP() << "nothing to grab on this platform";
    }
    // The result is fitted into 96% of the room, so the corner is surround.
    const QPointF corner = overlay->mapToScene(QPointF(2, 2));
    const QColor at = shown.pixelColor((corner * shown.devicePixelRatio()).toPoint());
    EXPECT_GT(at.red(), 200);
    EXPECT_LT(at.green(), 80);
    EXPECT_GT(at.blue(), 200);
}

TEST(Probe, ThePictureCanBeMovedWhileProbing) {
    ToolPage f("startProbe");
    auto* panel = f.page->findChild<QObject*>(QStringLiteral("probePanel"));
    ASSERT_NE(panel, nullptr);
    QMetaObject::invokeMethod(panel, "clearHistory");

    EXPECT_EQ(f.drag(Qt::RightButton, QPoint(-40, -20)), QPointF(-40, -20));
    EXPECT_EQ(f.drag(Qt::MiddleButton, QPoint(30, 10)), QPointF(30, 10));
    QTest::keyPress(&f.view, Qt::Key_Space);
    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(-30, -20));
    QTest::keyRelease(&f.view, Qt::Key_Space);
    waitUntil([] { return false; }, 200);
    EXPECT_FALSE(panel->property("probed").isValid() && !panel->property("probed").isNull()) << "panning reads nothing";

    // The left button reads, and moves nothing.
    EXPECT_EQ(f.drag(Qt::LeftButton, QPoint(-30, -20)), QPointF(0, 0));
    EXPECT_TRUE(waitUntil([&] { return panel->property("entries").toList().size() == 1; }));
}

TEST(Probe, ReadsThePixelShownAsTheFileStoresIt) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedTiff(dir)));
    ASSERT_EQ(f.view->imageWidth(), 4);
    QSignalSpy probed(f.view, &ImageView::probed);

    // Shown at 1, 5, which turned back is the stored pixel 5, 2.
    f.view->probe(QPointF(1.7, 5.2));
    ASSERT_TRUE(waitUntil([&] { return probed.count() == 1; }));
    const QVariantMap pixel = probed.front().front().toMap();
    EXPECT_EQ(pixel.value(QStringLiteral("x")).toInt(), 1);
    EXPECT_EQ(pixel.value(QStringLiteral("y")).toInt(), 5);
    EXPECT_EQ(pixel.value(QStringLiteral("depth")).toString(), QStringLiteral("16-bit"));
    EXPECT_EQ(pixel.value(QStringLiteral("values")).toString(), QStringLiteral("25700, 10280, 25700"));
    EXPECT_EQ(pixel.value(QStringLiteral("fractions")).toString(), QStringLiteral("0.39216, 0.15686, 0.39216"));
    EXPECT_EQ(pixel.value(QStringLiteral("hex")).toString(), QStringLiteral("#642864"));
    EXPECT_TRUE(pixel.value(QStringLiteral("srgbHex")).toString().isEmpty()) << "no profile, nothing to convert";
    EXPECT_TRUE(pixel.value(QStringLiteral("oklch")).toString().startsWith(QStringLiteral("oklch(")));

    // Outside what is shown, nothing is read.
    f.view->probe(QPointF(4.5, 1));
    f.view->probe(QPointF(-0.5, 1));
    waitUntil([] { return false; }, 200);
    EXPECT_EQ(probed.count(), 1);
}

TEST(Probe, AClickReadsAndRemembersAndArrowsMoveByAPixel) {
    QTemporaryDir dir;
    writeTurnedTiff(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(700, 500);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 8; }));

    QMetaObject::invokeMethod(page, "startProbe");
    EXPECT_TRUE(page->property("probing").toBool());
    auto* panel = page->findChild<QObject*>(QStringLiteral("probePanel"));
    ASSERT_NE(panel, nullptr);
    QMetaObject::invokeMethod(panel, "clearHistory");
    auto* area = page->findChild<QQuickItem*>(QStringLiteral("probeArea"));
    ASSERT_NE(area, nullptr);
    // The panel slides in and the image refits to the room left.
    ASSERT_TRUE(waitUntil([&] { return image->width() < 500; }));
    waitUntil([] { return false; }, 300);

    // Small images are not enlarged to fit; at 100% a click would land on pixel edges.
    for (int i = 0; i < 12; ++i) {
        image->zoomIn();
    }
    ASSERT_GT(image->imageToItem(QPointF(1, 0)).x() - image->imageToItem(QPointF(0, 0)).x(), 8);
    const QPoint at = image->mapToScene(image->imageToItem(QPointF(2.5, 3.5))).toPoint();
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at);
    ASSERT_TRUE(waitUntil([&] { return panel->property("entries").toList().size() == 1; }));
    const QVariantMap read = panel->property("probed").toMap();
    EXPECT_EQ(read.value(QStringLiteral("x")).toInt(), 2);
    EXPECT_EQ(read.value(QStringLiteral("y")).toInt(), 3);
    EXPECT_EQ(read.value(QStringLiteral("values")).toString(), QStringLiteral("15420, 5140, 25700"));

    // A pixel to the right reads the next one without remembering it; Enter remembers it.
    QTest::keyClick(&view, Qt::Key_Right);
    ASSERT_TRUE(waitUntil([&] { return panel->property("probed").toMap().value(QStringLiteral("x")).toInt() == 3; }));
    EXPECT_EQ(panel->property("entries").toList().size(), 1);
    QTest::keyClick(&view, Qt::Key_Return);
    ASSERT_EQ(panel->property("entries").toList().size(), 2);
    EXPECT_EQ(panel->property("entries").toList().front().toMap().value(QStringLiteral("x")).toInt(), 3);

    QMetaObject::invokeMethod(page, "stopProbe");
    EXPECT_FALSE(page->property("probing").toBool());
}

TEST(Editing, ResizeScalesToTheSizeAndRefusesOnesTooLarge) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedJpeg(dir)));
    EXPECT_TRUE(f.view->resizeProblem(16, 32).isEmpty());
    EXPECT_FALSE(f.view->resizeProblem(0, 32).isEmpty());
    EXPECT_FALSE(f.view->resizeProblem(65535, 65535).isEmpty());

    f.view->resizeImage(16, 32, false);
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), 16);
    EXPECT_EQ(f.view->imageHeight(), 32);
    EXPECT_TRUE(f.view->modified());
    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageHeight(), 64);
}

TEST(Editing, GrayscaleKeepsTheSizeAndUndoes) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedJpeg(dir)));
    for (const int method : {0, 1}) {
        f.view->grayscale(method);
        ASSERT_TRUE(settled(f.view));
        EXPECT_TRUE(f.view->modified());
        EXPECT_EQ(f.view->imageHeight(), 64);
        f.view->undo();
        ASSERT_TRUE(settled(f.view));
        EXPECT_FALSE(f.view->modified());
    }
}

// Why: perceptual gray reads colours by the picture's own primaries, so a picture in Adobe RGB
// is not taken for sRGB. Input: a flat green JPEG with an Adobe RGB profile. Truth: the core
// conversion of the colour as stored, given Adobe RGB's matrix; it differs from reading the
// colour as sRGB.
TEST(Editing, PerceptualGrayReadsThePicturesProfile) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeAdobeJpeg(dir, QStringLiteral("a.jpg"))));
    const auto stored = [&] {
        QSignalSpy probed(f.view, &ImageView::probed);
        f.view->probe(QPointF(4.5, 4.5));
        EXPECT_TRUE(waitUntil([&] { return probed.count() == 1; }));
        return probed.isEmpty() ? QColor() : QColor::fromString(probed.front().front().toMap().value(QStringLiteral("hex")).toString());
    };
    const QColor colour = stored();
    ASSERT_TRUE(colour.isValid());
    const iv::ImageBuffer pixel = iv::ImageBuffer::create({1, 1}, iv::PixelFormat::Bgrx8);
    auto* p = reinterpret_cast<std::uint8_t*>(pixel.row(0));
    p[0] = static_cast<std::uint8_t>(colour.blue());
    p[1] = static_cast<std::uint8_t>(colour.green());
    p[2] = static_cast<std::uint8_t>(colour.red());
    const auto grayOf = [&](const iv::Matrix3& space) {
        return reinterpret_cast<const std::uint8_t*>(iv::toGray(pixel, iv::GrayMethod::Lightness, space).row(0))[0];
    };
    const int expected = grayOf(iv::rgbToXyz(iv::kAdobeRgbPrimaries));
    ASSERT_GT(std::abs(expected - grayOf(iv::rgbToXyz(iv::kSrgbPrimaries))), 3) << "the profile matters for this colour";

    f.view->grayscale(1);
    ASSERT_TRUE(settled(f.view));
    const QColor gray = stored();
    EXPECT_NEAR(gray.red(), expected, 1);
    EXPECT_EQ(gray.red(), gray.green());
    EXPECT_EQ(gray.green(), gray.blue());
}

// Why: rotating and flipping are edits like the others: the view shows the result at once,
// marks it modified and undoes it. Input: a JPEG shown 32 x 64 (stored 64 x 32, turned by EXIF),
// turned each way, by half a turn, by a whole one, and flipped both ways. The truth: quarter
// turns swap the size, the rest keep it, every one but the whole turn marks the image modified,
// and undo brings back the size and the unmodified state.
TEST(Editing, RotatingAndFlippingTurnTheImageAndUndo) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTurnedJpeg(dir)));
    ASSERT_EQ(f.view->imageWidth(), 32);
    ASSERT_EQ(f.view->imageHeight(), 64);
    const std::vector<std::pair<std::function<void()>, QSize>> cases{
        {[&] { f.view->rotate(1); }, QSize(64, 32)},
        {[&] { f.view->rotate(-1); }, QSize(64, 32)},
        {[&] { f.view->rotate(2); }, QSize(32, 64)},
        {[&] { f.view->flip(true); }, QSize(32, 64)},
        {[&] { f.view->flip(false); }, QSize(32, 64)},
    };
    for (const auto& [apply, size] : cases) {
        apply();
        ASSERT_TRUE(settled(f.view));
        EXPECT_TRUE(f.view->modified());
        EXPECT_EQ(QSize(f.view->imageWidth(), f.view->imageHeight()), size);
        f.view->undo();
        ASSERT_TRUE(settled(f.view));
        EXPECT_FALSE(f.view->modified());
        EXPECT_EQ(f.view->imageHeight(), 64);
    }
    f.view->rotate(4);
    ASSERT_TRUE(settled(f.view));
    EXPECT_FALSE(f.view->modified()) << "a whole turn is no edit";
}

TEST(Editing, TheResizeDialogKeepsTheRatioOrFillsAnother) {
    QTemporaryDir dir;
    const QString path = writeTurnedJpeg(dir);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import ImageViewer
        Window {
            width: 600; height: 500; visible: true
            property alias view: image
            property alias dialog: dialog
            ImageView { id: image; anchors.fill: parent }
            ResizeDialog { id: dialog; view: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* image = root->property("view").value<ImageView*>();
    auto* dialog = root->property("dialog").value<QObject*>();
    image->setSource(path);
    ASSERT_TRUE(settled(image));
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* width = findNamed(content, QStringLiteral("resizeWidth"));
    QQuickItem* height = findNamed(content, QStringLiteral("resizeHeight"));
    ASSERT_NE(width, nullptr);

    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(width->property("value").toInt(), 32);
    EXPECT_EQ(height->property("value").toInt(), 64);
    // Typing a width sets the height for the ratio.
    width->setProperty("value", 16);
    EXPECT_EQ(height->property("value").toInt(), 32);
    EXPECT_FALSE(dialog->property("otherRatio").toBool());
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 16; }));
    EXPECT_EQ(image->imageHeight(), 32);

    // A screen of another ratio, filled by cropping the middle.
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(width->property("value").toInt(), 16) << "starts from the size the image has now";
    const QVariantMap screen{{QStringLiteral("width"), 40}, {QStringLiteral("height"), 30}};
    QMetaObject::invokeMethod(dialog, "applyPreset", Q_ARG(QVariant, screen));
    EXPECT_TRUE(dialog->property("otherRatio").toBool());
    EXPECT_EQ(dialog->property("target").toSizeF(), QSizeF(40, 30));
    QQuickItem* fill = findNamed(content, QStringLiteral("resizeFill"));
    ASSERT_NE(fill, nullptr);
    fill->setProperty("checked", true);
    QMetaObject::invokeMethod(fill, "toggled");
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 40; }));
    EXPECT_EQ(image->imageHeight(), 30);
}

// Why: the keys start in the width, so Enter there has to take the number typed and resize at once,
// yet press Cancel when that has the keys. Input: keys sent to the window, for an image of 32 x 64.
// Truth: the size of the image shown afterwards; at its own size it is not even modified.
TEST(Editing, EnterInTheResizeDialogTakesTheNumberTypedAndPressesOk) {
    QTemporaryDir dir;
    const QString path = writeTurnedJpeg(dir);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        Window {
            width: 600; height: 500; visible: true
            property alias view: image
            property alias dialog: dialog
            property Item ok: dialog.standardButton(Dialog.Ok)
            property Item cancel: dialog.standardButton(Dialog.Cancel)
            ImageView { id: image; anchors.fill: parent }
            ResizeDialog { id: dialog; view: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isExposed(); }));
    auto* image = root->property("view").value<ImageView*>();
    auto* dialog = root->property("dialog").value<QObject*>();
    image->setSource(path);
    ASSERT_TRUE(settled(image));
    QQuickItem* width = findNamed(dialog->property("contentItem").value<QQuickItem*>(), QStringLiteral("resizeWidth"));
    ASSERT_NE(width, nullptr);
    const auto open = [&] {
        QMetaObject::invokeMethod(dialog, "open");
        return waitUntil([&] { return dialog->property("opened").toBool(); });
    };
    const auto closed = [&] { return waitUntil([&] { return !dialog->property("visible").toBool(); }); };
    const auto type = [&](const char* digits) {
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const char* c = digits; *c != 0; ++c) {
            QTest::keyClick(window, *c);
        }
    };

    ASSERT_TRUE(open());
    EXPECT_TRUE(root->property("ok").value<QQuickItem*>()->property("highlighted").toBool());
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(closed());
    EXPECT_FALSE(image->modified()) << "its own size is no edit";

    ASSERT_TRUE(open());
    type("20");
    root->property("cancel").value<QQuickItem*>()->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(closed());
    EXPECT_FALSE(image->modified()) << "Cancel had the keys";

    ASSERT_TRUE(open());
    type("16");
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_TRUE(closed());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 16; }));
    EXPECT_EQ(image->imageHeight(), 32);
}

// Why: the sharpening chosen in the dialog has to reach the pixels, and only matters where pixels
// are lost. Input: a hard black and white pattern halved from the dialog with None and with High.
// Truth: the range of the shown picture, which sharpening widens; and the choice is unavailable at
// the picture's own size, enlarged, and where a crop to fill leaves only enlarging.
TEST(Editing, TheResizeDialogSharpensAsChosen) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 120;
    image.height = 120;
    image.pixel = [](int x, int y) { return (x / 5 + y / 5) % 2 != 0 ? Rgb{170, 170, 170} : Rgb{90, 90, 90}; };
    const QString path = dir.filePath(QStringLiteral("a.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import ImageViewer
        Window {
            width: 600; height: 500; visible: true
            property alias view: image
            property alias dialog: dialog
            ImageView { id: image; anchors.fill: parent }
            ResizeDialog { id: dialog; view: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* view = root->property("view").value<ImageView*>();
    auto* dialog = root->property("dialog").value<QObject*>();
    view->setSource(path);
    ASSERT_TRUE(settled(view));
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* width = findNamed(content, QStringLiteral("resizeWidth"));
    QQuickItem* sharpening = findNamed(content, QStringLiteral("resizeSharpening"));
    ASSERT_NE(width, nullptr);
    ASSERT_NE(sharpening, nullptr);
    EXPECT_EQ(sharpening->property("currentIndex").toInt(), 1) << "Standard unless chosen otherwise";

    std::array<int, 3> range{};
    for (const int choice : {0, 2}) {
        QMetaObject::invokeMethod(dialog, "open");
        ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        EXPECT_FALSE(sharpening->isEnabled()) << "nothing is lost at the picture's own size";
        width->setProperty("value", 240);
        EXPECT_FALSE(sharpening->isEnabled());
        width->setProperty("value", 60);
        EXPECT_TRUE(sharpening->isEnabled());
        sharpening->setProperty("currentIndex", choice);
        QMetaObject::invokeMethod(sharpening, "activated", Q_ARG(int, choice));
        QMetaObject::invokeMethod(dialog, "accept");
        ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready && view->imageWidth() == 60; }));
        ASSERT_TRUE(waitUntil([&] { return !dialog->property("visible").toBool(); }));
        QTest::qWait(100);
        const QImage shot = qobject_cast<QQuickWindow*>(root.get())->grabWindow();
        int low = 255;
        int high = 0;
        const QPoint middle(shot.width() / 2, shot.height() / 2);
        for (int y = -20; y < 20; ++y) {
            for (int x = -20; x < 20; ++x) {
                const int value = shot.pixelColor(middle + QPoint(x, y)).red();
                low = std::min(low, value);
                high = std::max(high, value);
            }
        }
        range[static_cast<std::size_t>(choice)] = high - low;
        view->undo();
        ASSERT_TRUE(settled(view));
    }
    EXPECT_LE(range[0], 82) << "never past the picture's own tones";
    EXPECT_GT(range[2], range[0] + 10);

    // Filling a wide shape from a square keeps its whole width, which is then enlarged.
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    const QVariantMap screen{{QStringLiteral("width"), 200}, {QStringLiteral("height"), 100}};
    QMetaObject::invokeMethod(dialog, "applyPreset", Q_ARG(QVariant, screen));
    EXPECT_FALSE(sharpening->isEnabled());
}

TEST(Editing, LosslessJpegToolsWaitUntilTheEditsAreGone) {
    QTemporaryDir dir;
    const QString path = writeTurnedJpeg(dir);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 500; visible: true
            property alias context: context
            property alias actions: actions
            property alias view: image
            BrowseContext { id: context }
            ImageView { id: image; anchors.fill: parent; source: context.currentPath }
            FileActions { id: actions; context: context; viewing: true; editView: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    auto* image = root->property("view").value<ImageView*>();
    context->openPath(path);
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 64; }));
    auto* rotate = actions->property("rotateClockwiseAction").value<QObject*>();
    EXPECT_TRUE(rotate->property("enabled").toBool());

    image->crop(QRect(0, 0, 16, 16));
    ASSERT_TRUE(settled(image));
    EXPECT_FALSE(rotate->property("enabled").toBool()) << "it would turn the file, not the crop shown";
    // Saved, the crop is still what is shown.
    image->markSaved(image->editedImage());
    EXPECT_FALSE(rotate->property("enabled").toBool());
    image->undo();
    ASSERT_TRUE(settled(image));
    EXPECT_TRUE(rotate->property("enabled").toBool());
}

// Why: BMP, GIF, TGA and Netpbm are read but not written, so Save cannot put an edit back over
// such a file; it must go to Save As, with a name in a format that can be written, rather than
// warn of replacing a file it would then fail to write. Input: a BMP, cropped, then Save. The
// truth: no warning of replacing it, and the chooser open with the name ending in .png.
TEST(Editing, SavingAnEditedFileOfAReadOnlyFormatGoesToSaveAs) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.bmp"));
    QImage picture(64, 48, QImage::Format_RGB32);
    picture.fill(QColor(200, 40, 20));
    ASSERT_TRUE(picture.save(path, "BMP"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 500; visible: true
            property alias context: context
            property alias actions: actions
            property alias view: image
            BrowseContext { id: context }
            ImageView { id: image; anchors.fill: parent; source: context.currentPath }
            FileActions { id: actions; context: context; viewing: true; editView: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    auto* image = root->property("view").value<ImageView*>();
    context->openPath(path);
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 48; }));
    image->crop(QRect(0, 0, 16, 24));
    ASSERT_TRUE(settled(image));
    auto* save = actions->property("saveAction").value<QObject*>();
    ASSERT_TRUE(save->property("enabled").toBool());
    auto* overwrite = actions->findChild<QObject*>(QStringLiteral("overwriteDialog"));
    auto* chooser = actions->findChild<QObject*>(QStringLiteral("saveDialog"));
    ASSERT_NE(overwrite, nullptr);
    ASSERT_NE(chooser, nullptr);
    QMetaObject::invokeMethod(save, "trigger");
    ASSERT_TRUE(waitUntil([&] { return chooser->property("visible").toBool(); }));
    EXPECT_FALSE(overwrite->property("opened").toBool());
    EXPECT_EQ(chooser->property("lastFileName").toString(), QStringLiteral("old.png"));
    QMetaObject::invokeMethod(chooser, "close");
}

TEST(Editing, SaveOverwritesTheFileAfterAWarning) {
    QTemporaryDir dir;
    const QString path = writeTurnedJpeg(dir);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls
        import ImageViewer
        ApplicationWindow {
            width: 600; height: 500; visible: true
            property alias context: context
            property alias actions: actions
            property alias view: image
            BrowseContext { id: context; onEditedImageSaved: (image) => view.markSaved(image) }
            ImageView { id: image; anchors.fill: parent; source: context.currentPath }
            FileActions { id: actions; context: context; viewing: true; editView: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* context = root->property("context").value<BrowseContext*>();
    auto* actions = root->property("actions").value<QObject*>();
    auto* image = root->property("view").value<ImageView*>();
    context->openPath(path);
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageHeight() == 64; }));
    auto* save = actions->property("saveAction").value<QObject*>();
    EXPECT_FALSE(save->property("enabled").toBool()) << "nothing to save";

    image->crop(QRect(0, 0, 16, 24));
    ASSERT_TRUE(settled(image));
    ASSERT_TRUE(save->property("enabled").toBool());
    auto* dialog = actions->findChild<QObject*>(QStringLiteral("overwriteDialog"));
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(save, "trigger");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_TRUE(dialog->property("text").toString().startsWith(QStringLiteral("turned.jpg will be replaced")));
    EXPECT_EQ(jpegSize(path), QSize(64, 32)) << "nothing happens before the answer";

    QMetaObject::invokeMethod(dialog, "accept");
    // Stored upright now, as it was shown.
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && jpegSize(path) == QSize(16, 24); }));
    ASSERT_TRUE(waitUntil([&] { return !image->modified() && image->status() == ImageView::Status::Ready; }));
    EXPECT_EQ(image->imageHeight(), 24);

    // Rename keeps the file and saves beside it, under a name not taken.
    image->crop(QRect(0, 0, 8, 8));
    ASSERT_TRUE(settled(image));
    QMetaObject::invokeMethod(save, "trigger");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    QMetaObject::invokeMethod(dialog, "applied");
    auto* names = actions->findChild<QObject*>(QStringLiteral("nameDialog"));
    ASSERT_TRUE(waitUntil([&] { return names->property("opened").toBool(); }));
    auto* content = names->property("contentItem").value<QQuickItem*>();
    QQuickItem* field = findNamed(content, QStringLiteral("nameField"));
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("turned-edited.jpg"));
    field->setProperty("text", QStringLiteral("turned.jpg"));
    QMetaObject::invokeMethod(names, "submit");
    EXPECT_TRUE(names->property("visible").toBool()) << "that name is taken";
    EXPECT_FALSE(findNamed(content, QStringLiteral("nameProblem"))->property("text").toString().isEmpty());
    field->setProperty("text", QStringLiteral("small.png"));
    QMetaObject::invokeMethod(names, "submit");
    const QString copy = dir.filePath(QStringLiteral("small.png"));
    ASSERT_TRUE(waitUntil([&] { return !context->busy() && QImage(copy).size() == QSize(8, 8); }));
    EXPECT_EQ(jpegSize(path), QSize(16, 24)) << "the file stays as it was";
}

TEST(Straighten, FindsTheEdgesFitsTheAnglesAndApplies) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTiltedJpeg(dir)));
    QSignalSpy ready(f.view, &ImageView::straightenReady);
    EXPECT_TRUE(f.view->detectStraightLines().isEmpty()) << "nothing before it is prepared";
    f.view->prepareStraighten();
    ASSERT_TRUE(waitUntil([&] { return ready.count() == 1; }));

    const QVariantList lines = f.view->detectStraightLines();
    ASSERT_GE(lines.size(), 4);
    const QVariantMap fit = f.view->fitStraightLines(lines, 0, 0, true);
    EXPECT_NEAR(fit.value(QStringLiteral("roll")).toDouble(), -4, 0.3);
    EXPECT_EQ(fit.value(QStringLiteral("pitch")).toDouble(), 0) << "rotation only";

    const double roll = fit.value(QStringLiteral("roll")).toDouble();
    const QSize size = f.view->straightenedSize(roll, 0, 0, 0, true);
    EXPECT_LT(size.width(), 400);
    EXPECT_NEAR(static_cast<double>(size.width()) / size.height(), 4.0 / 3, 0.02);
    EXPECT_FALSE(f.view->straightenPreview({roll, 0, 0}, 0).isNull());

    f.view->straighten(roll, 0, 0, 0, true);
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), size.width());
    EXPECT_EQ(f.view->imageHeight(), size.height());
    EXPECT_TRUE(f.view->modified());
    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), 400);
}

// Why: with cropping off, straightening keeps the whole turned picture, and the view must say
// the larger size, preview it, apply it with transparent corners and refuse a result too large
// to be saved. Input: a 400 x 300 JPEG turned 10 degrees with cropping off, then a perspective
// that puts part of it beyond the horizon. The truth: the size is that of the turned picture's
// bounding box (larger than 400 x 300), the applied picture has it, the edited image has alpha,
// and the perspective has no size and changes nothing. A finite result too large to be saved
// is refused by the same check of the size.
TEST(Straighten, WithoutCroppingKeepsTheWholePictureWithClearCorners) {
    QTemporaryDir dir;
    ViewFixture f;
    ASSERT_TRUE(f.load(writeTiltedJpeg(dir)));
    QSignalSpy ready(f.view, &ImageView::straightenReady);
    f.view->prepareStraighten();
    ASSERT_TRUE(waitUntil([&] { return ready.count() == 1; }));

    const QSize size = f.view->straightenedSize(10, 0, 0, 0, true, false);
    EXPECT_GT(size.width(), 400);
    EXPECT_GT(size.height(), 300);
    EXPECT_FALSE(f.view->straightenPreview({10, 0, 0}, 0, {.crop = false}).isNull());

    f.view->straighten(10, 0, 0, 0, true, false);
    ASSERT_TRUE(settled(f.view));
    EXPECT_EQ(f.view->imageWidth(), size.width());
    EXPECT_EQ(f.view->imageHeight(), size.height());
    const auto edited = f.view->editedImage().value<std::shared_ptr<iv::ImageSource>>();
    ASSERT_TRUE(edited);
    EXPECT_TRUE(edited->subimages()[0].alpha);
    const auto tile = edited->readTile({0, 0, 0, 0}, {});
    ASSERT_TRUE(tile.has_value());
    EXPECT_TRUE(tile->hasAlpha());
    EXPECT_EQ(reinterpret_cast<const std::uint8_t*>(tile->row(0))[3], 0) << "the top left corner is empty";

    f.view->undo();
    ASSERT_TRUE(settled(f.view));
    // So strong a perspective puts part of the picture beyond the horizon: no whole picture.
    EXPECT_EQ(f.view->straightenedSize(0, 80, 0, 10, true, false), QSize(0, 0));
    f.view->straighten(0, 80, 0, 10, true, false);
    QCoreApplication::processEvents();
    EXPECT_FALSE(f.view->modified()) << "it is refused";

}

// Why: a picture is judged against a surround of a known gray with a margin around it where its
// look is judged, in Adjust; the tools of shape need the room and judge no colour, and viewing
// keeps the whole room for icons and screenshots unless asked. Input: Adjust and Crop on a picture
// smaller than the window, the surround chosen, then viewing with and without Also While Viewing.
// Truth: the view's margin, the surround drawn and the picture's place inside the margin.
TEST(Stage, ASurroundWithAMarginIsWhereTheLookIsJudged) {
    ToolPage f("startAdjust", false);
    auto* comparison = f.page->findChild<QQuickItem*>(QStringLiteral("comparisonView"));
    ASSERT_NE(comparison, nullptr);
    EXPECT_EQ(f.image->fitMargin(), 0) << "the whole room at first";
    EXPECT_FALSE(comparison->property("staged").toBool());

    f.page->setProperty("surround", QStringLiteral("gray"));
    EXPECT_TRUE(comparison->property("staged").toBool());
    EXPECT_GE(f.image->fitMargin(), 16);
    EXPECT_EQ(comparison->property("surroundColor").value<QColor>(), QColor(0x77, 0x77, 0x77));
    const QRectF picture = f.image->imageRect();
    EXPECT_GE(picture.left(), f.image->fitMargin() - 0.5);
    EXPECT_GE(picture.top(), f.image->fitMargin() - 0.5);

    QMetaObject::invokeMethod(f.page, "cancelAdjust");
    EXPECT_EQ(f.image->fitMargin(), 0) << "viewing keeps the whole room";
    QMetaObject::invokeMethod(f.page, "startCrop");
    EXPECT_EQ(f.image->fitMargin(), 0) << "cropping too";
    QMetaObject::invokeMethod(f.page, "cancelCrop");

    f.page->setProperty("surroundWhileViewing", true);
    EXPECT_GE(f.image->fitMargin(), 16) << "viewing, when asked";
    QMetaObject::invokeMethod(f.page, "startCrop");
    EXPECT_EQ(f.image->fitMargin(), 0) << "yet never cropping";
    QMetaObject::invokeMethod(f.page, "cancelCrop");
    f.page->setProperty("surroundWhileViewing", false);
    EXPECT_FALSE(comparison->property("staged").toBool());
    f.page->setProperty("surround", QStringLiteral("room"));
}

// Why: the shadow around a picture on a surround lifts it from the surround; a heavy one drew a
// dark band around it, wider than the picture's edge needs. Input: Adjust on a gray surround with
// the shadow, without and with a line. Truth: Theme's profile of darkness, a quarter just outside
// the picture and the surround's own gray 8 pixels out, on each side alike; with a line, from its
// outer edge.
TEST(Stage, TheShadowIsLightAndShort) {
    ToolPage f("startAdjust", false);
    f.page->setProperty("surround", QStringLiteral("gray"));
    const int widthBefore = f.page->property("frameWidth").toInt();
    const bool shadowBefore = f.page->property("frameShadow").toBool();
    f.page->setProperty("frameWidth", 0);
    f.page->setProperty("frameShadow", true);
    waitUntil([] { return false; }, 300);
    const QImage window = f.view.grabWindow();
    const QRect picture = f.image->mapRectToScene(f.image->imageRect()).toRect();
    const int gray = 0x77;
    const auto at = [&](int x, int y) { return qGreen(window.pixel(x, y)); };
    const int middle = picture.center().y();
    EXPECT_NEAR(at(picture.left() - 1, middle), gray * (1 - 0.244), 4) << "left, just outside";
    EXPECT_NEAR(at(picture.right() + 1, middle), gray * (1 - 0.244), 4) << "right";
    EXPECT_NEAR(at(picture.center().x(), picture.bottom() + 1), gray * (1 - 0.244), 4) << "below";
    EXPECT_NEAR(at(picture.center().x(), picture.top() - 1), gray * (1 - 0.244), 4) << "above";
    EXPECT_NEAR(at(picture.left() - 4, middle), gray * (1 - 0.087), 4);
    EXPECT_EQ(at(picture.left() - 8, middle), gray) << "gone";

    // With a line, the shadow starts outside it, which would hide its darkest pixels.
    f.page->setProperty("frameWidth", 2);
    waitUntil([] { return false; }, 300);
    const QImage lined = f.view.grabWindow();
    EXPECT_EQ(qGreen(lined.pixel(picture.left() - 2, middle)), 255) << "the line";
    EXPECT_NEAR(qGreen(lined.pixel(picture.left() - 3, middle)), gray * (1 - 0.244), 4) << "then the shadow";

    f.page->setProperty("frameWidth", widthBefore);
    f.page->setProperty("frameShadow", shadowBefore);
    f.page->setProperty("surround", QStringLiteral("room"));
}

// Why: the line and shadow are drawn from one small texture, its corners as they are and its sides stretched
// from the middle texel, so the texture must hold the profile at each pixel's middle, be lighter at
// the corners as a blurred rectangle is, and stay as fine on a screen of double scale. Input: a
// profile of two pixels, at scale 1 and 2. Truth: the profile at the sides, and at a corner the
// product of both sides' over the darkness under the rectangle, twice the edge's.
TEST(Stage, TheShadowsTextureHoldsItsProfile) {
    const iv::EdgeLook look{.darkness = {0.5, 0.25}};
    const QImage one = iv::pictureEdgeAtlas(look, 1.0);
    ASSERT_EQ(one.size(), QSize(5, 5)) << "two texels each side of the edge's";
    EXPECT_EQ(qAlpha(one.pixel(1, 2)), 128) << "the first pixel out";
    EXPECT_EQ(qAlpha(one.pixel(0, 2)), 64) << "the second";
    EXPECT_EQ(qAlpha(one.pixel(3, 2)), 128) << "the same on the right";
    EXPECT_EQ(qAlpha(one.pixel(2, 0)), 64) << "and above";
    EXPECT_EQ(qAlpha(one.pixel(2, 2)), 0) << "nothing inside";
    EXPECT_EQ(qAlpha(one.pixel(1, 1)), 64) << "0.5 times 0.5 over 1: half the sides beside it";
    EXPECT_EQ(qAlpha(one.pixel(0, 1)), 32) << "0.25 times 0.5";
    EXPECT_EQ(qAlpha(one.pixel(0, 0)), 16) << "0.25 times 0.25";

    const QImage two = iv::pictureEdgeAtlas(look, 2.0);
    ASSERT_EQ(two.size(), QSize(9, 9)) << "twice as many texels";
    EXPECT_EQ(qAlpha(two.pixel(3, 4)), 128) << "a quarter of a pixel out";
    // 1.25 pixels out: three quarters of the way from the first pixel's middle to the second's.
    EXPECT_EQ(qAlpha(two.pixel(1, 4)), 80);

    // A line of one pixel first, opaque and square at its corners, then the shadow from it.
    const QImage lined = iv::pictureEdgeAtlas({.lineWidth = 1, .lineColor = Qt::white, .darkness = {0.5, 0.25}}, 1.0);
    ASSERT_EQ(lined.size(), QSize(7, 7));
    EXPECT_EQ(lined.pixel(2, 3), qRgba(255, 255, 255, 255)) << "the line";
    EXPECT_EQ(lined.pixel(2, 2), qRgba(255, 255, 255, 255)) << "its corner";
    EXPECT_EQ(qAlpha(lined.pixel(1, 3)), 128) << "the shadow's first pixel, out from the line";
    EXPECT_EQ(qAlpha(lined.pixel(1, 2)), 128) << "beside the line's corner, as at a side";
    EXPECT_EQ(qAlpha(lined.pixel(1, 1)), 64) << "its own corner";
}

// Why: changing the surround makes the edge's texture again, and the eight parts took the new one
// one by one while the old was already gone: the GPU renderer, comparing each part's material with
// its neighbours', read the freed texture and the program fell. The software renderer compares
// nothing, so this needs a GPU. Input: a picture viewed on a surround, each surround, the line and
// the shadow changed in turn, a frame drawn after each. Truth: it goes on, and the line is the
// surround's.
TEST(Stage, ChangingTheSurroundRedrawsTheEdge) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 200, 150, false);
    GpuViewerPage page;
    ASSERT_TRUE(page.window.isExposed());
    if (!page.gpu()) {
        GTEST_SKIP() << "needs a GPU";
    }
    QObject* root = page.window.rootObject();
    root->setProperty("surroundWhileViewing", true);
    root->setProperty("frameWidth", 1);
    root->setProperty("frameShadow", true);
    page.context.openPath(a);
    ASSERT_TRUE(waitUntil([&] { return page.view->status() == ImageView::Status::Ready; }));
    for (const char* surround : {"white", "gray", "black", "white", "room", "gray"}) {
        root->setProperty("surround", QString::fromLatin1(surround));
        page.window.grabWindow();
        root->setProperty("frameShadow", !root->property("frameShadow").toBool());
        page.window.grabWindow();
    }
    root->setProperty("frameShadow", false);
    const QImage shown = page.window.grabWindow();
    const QRect picture = page.view->mapRectToScene(page.view->imageRect()).toRect();
    EXPECT_EQ(qGreen(shown.pixel(picture.left() - 1, picture.center().y())), 255) << "the white line on gray";
    root->setProperty("surround", QStringLiteral("white"));
    EXPECT_EQ(qGreen(page.window.grabWindow().pixel(picture.left() - 1, picture.center().y())), 0) << "black on white";
    root->setProperty("surround", QStringLiteral("room"));
    root->setProperty("surroundWhileViewing", false);
}

// Why: stepping to the next picture keeps the last one shown until the next is decoded, and the
// frame and shadow, which went with the view's status, blinked meanwhile. Input: a picture viewed
// on a surround, the next one opened. Truth: the frame still shown while the next loads.
TEST(Stage, TheFrameStaysWhileTheNextPictureLoads) {
    QTemporaryDir dir;
    const QString a = writeGradient(dir, QStringLiteral("a.jpg"), 400, 300, false);
    const QString b = writeGradient(dir, QStringLiteral("b.jpg"), 400, 300, true);
    ComparePage f(a);
    ASSERT_TRUE(settled(f.image));
    f.page->setProperty("surround", QStringLiteral("gray"));
    f.page->setProperty("surroundWhileViewing", true);
    // The main surface's: the compared one has its own, hidden while not comparing.
    auto* frame = f.page->property("surface").value<QQuickItem*>()->findChild<QQuickItem*>(QStringLiteral("pictureFrame"));
    ASSERT_NE(frame, nullptr);
    EXPECT_TRUE(frame->isVisible());
    f.context.openPath(b);
    EXPECT_EQ(f.image->status(), iv::ImageView::Status::Loading);
    EXPECT_TRUE(frame->isVisible()) << "around the last picture, still shown";
    ASSERT_TRUE(settled(f.image));
    EXPECT_TRUE(frame->isVisible());
    f.page->setProperty("surroundWhileViewing", false);
    f.page->setProperty("surround", QStringLiteral("room"));
}

TEST(Straighten, ALineDrawnOnTheImageSetsTheRotation) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 400; }));

    QMetaObject::invokeMethod(page, "startStraighten");
    EXPECT_TRUE(page->property("straightening").toBool());
    auto* panel = page->findChild<QObject*>(QStringLiteral("straightenPanel"));
    auto* overlay = page->findChild<QQuickItem*>(QStringLiteral("straightenOverlay"));
    ASSERT_NE(panel, nullptr);
    ASSERT_NE(overlay, nullptr);
    ASSERT_TRUE(waitUntil([&] { return panel->property("ready").toBool() && image->width() < 700; }));
    waitUntil([] { return false; }, 300);

    // Along a line that falls 21 pixels over 300: levelled by turning 4 degrees anticlockwise.
    const auto at = [&](double x, double y) { return image->mapToScene(image->imageToItem(QPointF(x, y))).toPoint(); };
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, at(50, 100));
    QTest::mouseMove(&view, at(200, 110));
    QTest::mouseMove(&view, at(350, 121));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, at(350, 121));
    ASSERT_EQ(overlay->property("lines").toList().size(), 1);
    EXPECT_NEAR(panel->property("roll").toDouble(), -4, 0.3);
    EXPECT_EQ(panel->property("pitch").toDouble(), 0);

    // A click draws nothing.
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at(200, 250));
    EXPECT_EQ(overlay->property("lines").toList().size(), 1);

    QMetaObject::invokeMethod(page, "applyStraighten");
    EXPECT_FALSE(page->property("straightening").toBool());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() < 400; }));
    EXPECT_TRUE(image->modified());
}

TEST(Straighten, TheFocalLengthComesFromTheCameraData) {
    QTemporaryDir dir;
    iv::test::JpegOptions options;
    options.exif = iv::test::exampleExifBlock(true);  // 50 mm, 75 mm in 35mm
    const QString path = dir.filePath(QStringLiteral("camera.jpg"));
    iv::test::writeFile(QFileInfo(path).filesystemFilePath(), encodeJpeg(options));
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready; }));
    ASSERT_EQ(image->focalLength35mm(), 75);

    QMetaObject::invokeMethod(page, "startStraighten");
    auto* panel = page->findChild<QObject*>(QStringLiteral("straightenPanel"));
    auto* field = page->findChild<QObject*>(QStringLiteral("straightenFocal"));
    ASSERT_NE(panel, nullptr);
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(panel->property("focal").toDouble(), 75);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("75"));
}

TEST(Adjust, ThePanelPreviewsCancelsAndApplies) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(dir.path());
    ASSERT_TRUE(settled(image));
    EXPECT_FALSE(image->grayImage()) << "gray pixels in a colour JPEG are still colour";
    auto* panel = page->findChild<QObject*>(QStringLiteral("adjustPanel"));
    ASSERT_NE(panel, nullptr);

    QMetaObject::invokeMethod(page, "startAdjust");
    ASSERT_TRUE(page->property("adjusting").toBool());
    EXPECT_TRUE(page->property("toolActive").toBool());
    EXPECT_TRUE(image->colorPreviewActive());
    EXPECT_FALSE(panel->property("changes").toBool());
    panel->setProperty("saturation", 50);
    EXPECT_DOUBLE_EQ(image->colorPreviewChroma(), 0.5);
    EXPECT_TRUE(panel->property("changes").toBool());
    // Without shaders there is no preview, but the picture stays.
    waitUntil([] { return false; }, 300);
    const QPoint corner = image->mapToScene(image->imageToItem(QPointF(10, 10))).toPoint() * view.devicePixelRatio();
    EXPECT_GT(view.grabWindow().pixelColor(corner).red(), 180);

    QMetaObject::invokeMethod(page, "cancelAdjust");
    EXPECT_FALSE(image->colorPreviewActive());
    EXPECT_FALSE(image->modified());

    // Opening it again starts afresh.
    QMetaObject::invokeMethod(page, "startAdjust");
    EXPECT_DOUBLE_EQ(panel->property("saturation").toDouble(), 100);
    panel->setProperty("midtones", 1);
    EXPECT_TRUE(image->colorPreviewZones());
    QMetaObject::invokeMethod(page, "applyAdjust");
    EXPECT_FALSE(page->property("adjusting").toBool());
    // The preview stays up while the edited picture is made, so the change does not flash.
    EXPECT_NE(image->status(), ImageView::Status::Ready);
    EXPECT_TRUE(image->colorPreviewActive());
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->modified(); }));
    EXPECT_FALSE(image->colorPreviewActive());
    image->undo();
    ASSERT_TRUE(settled(image));
    EXPECT_FALSE(image->modified());

    // Another image ends the tool.
    QMetaObject::invokeMethod(page, "startAdjust");
    image->setSource({});
    EXPECT_FALSE(page->property("adjusting").toBool());
    EXPECT_FALSE(image->colorPreviewActive());
}

// Why: the tracks of Temperature and Tint show which way each place turns the picture. Input:
// the stops the sliders are given. Truth: a light gray through the white balance at the ends:
// bluer at 2000 K and warmer at 15000 K; greener at tint -100 and more magenta at +100; the
// stop at 6500 K, which the mired scale puts at a place of its own, gray; and the panel's rows
// draw them in place of the ordinary track.
TEST(Adjust, TemperatureAndTintTracksShowTheirColours) {
    iv::WhiteBalanceRamps ramps;
    const auto colours = [](const QVariantList& stops) {
        std::vector<QColor> list;
        for (const QVariant& stop : stops) {
            list.push_back(stop.toMap().value(QStringLiteral("colour")).value<QColor>());
        }
        return list;
    };
    const auto temperature = colours(ramps.temperature());
    ASSERT_EQ(temperature.size(), static_cast<std::size_t>(iv::WhiteBalanceRamps::kStops));
    EXPECT_GT(temperature.front().blue() - temperature.front().red(), 40) << "cold";
    // The blue end should be as colourful as the default accent, with the
    // lightness of the original 2000 K sample. The warm end keeps its colour.
    const auto labOf = [](QColor c) {
        return iv::linearToOklab(iv::srgbDecode(c.redF()), iv::srgbDecode(c.greenF()), iv::srgbDecode(c.blueF()));
    };
    const auto cold = labOf(temperature.front());
    EXPECT_NEAR(cold.L, 0.713, 0.002);
    EXPECT_NEAR(std::hypot(cold.a, cold.b), 0.075, 0.002);
    const auto warm = labOf(temperature.back());
    EXPECT_NEAR(std::hypot(warm.a, warm.b), 0.052, 0.002);
    EXPECT_GT(temperature.back().red() - temperature.back().blue(), 10) << "warm";
    iv::SliderScale scale;
    scale.setKind(iv::SliderScale::Kind::Reciprocal);
    scale.setFrom(iv::kMinKelvin);
    scale.setTo(iv::kMaxKelvin);
    const auto neutral = static_cast<std::size_t>(std::lround(scale.positionOf(6500) * (iv::WhiteBalanceRamps::kStops - 1)));
    const QColor middle = temperature[neutral];
    EXPECT_LE(std::abs(middle.red() - middle.blue()), 6) << "near gray at " << scale.valueAt(double(neutral) / 32);

    const auto tint = colours(ramps.tint());
    EXPECT_GT(tint.front().green() - tint.front().red(), 10) << "green";
    EXPECT_GT(tint.back().red() - tint.back().green(), 10) << "magenta";
    EXPECT_EQ(tint[iv::WhiteBalanceRamps::kStops / 2].red(), tint[iv::WhiteBalanceRamps::kStops / 2].green()) << "gray at 0";

    ToolPage f("startAdjust", false);
    for (const char* name : {"adjustTemperature", "adjustTint"}) {
        SCOPED_TRACE(name);
        auto* slider = f.page->findChild<QQuickItem*>(QString::fromLatin1(name) + QStringLiteral("Slider"));
        ASSERT_NE(slider, nullptr);
        auto* track = slider->property("background").value<QQuickItem*>();
        ASSERT_NE(track, nullptr);
        EXPECT_EQ(track->objectName(), QString::fromLatin1(name) + QStringLiteral("Track")) << "in place of the ordinary track";
        EXPECT_TRUE(track->isVisible());
    }
}

// Why: the chooser of a colour table is made on first use, by the panel and not among its
// rows, and kept. Input: a colour JPEG in Adjust and two clicks on "Load .cube...". The truth
// is that one chooser exists afterwards, open, and none before the first click.
TEST(Adjust, LoadingAColourTableOpensOneChooser) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    ASSERT_NE(page, nullptr);
    context.openPath(dir.path());
    ASSERT_TRUE(settled(page->property("view").value<ImageView*>()));
    auto* panel = page->findChild<QObject*>(QStringLiteral("adjustPanel"));
    auto* load = page->findChild<QQuickItem*>(QStringLiteral("adjustLoadCube"));
    ASSERT_NE(panel, nullptr);
    ASSERT_NE(load, nullptr);
    QMetaObject::invokeMethod(page, "startAdjust");
    EXPECT_TRUE(panel->findChildren<QObject*>(QStringLiteral("fileChooser")).isEmpty());

    QMetaObject::invokeMethod(load, "clicked");
    const QList<QObject*> choosers = panel->findChildren<QObject*>(QStringLiteral("fileChooser"));
    ASSERT_EQ(choosers.size(), 1);
    ASSERT_TRUE(waitUntil([&] { return choosers.first()->property("opened").toBool(); }));
    QMetaObject::invokeMethod(choosers.first(), "close");
    ASSERT_TRUE(waitUntil([&] { return !choosers.first()->property("visible").toBool(); }));
    QMetaObject::invokeMethod(load, "clicked");
    EXPECT_EQ(panel->findChildren<QObject*>(QStringLiteral("fileChooser")).size(), 1);
    ASSERT_TRUE(waitUntil([&] { return choosers.first()->property("opened").toBool(); }));
}

TEST(Adjust, AGrayPictureTakesExposureAndToneOnly) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.png"));
    const iv::ImageBuffer gray = iv::ImageBuffer::create({60, 40}, iv::PixelFormat::Gray8);
    for (int y = 0; y < 40; ++y) {
        std::memset(gray.row(y), 30 + y * 4, 60);
    }
    ASSERT_TRUE(iv::writeImage(QFileInfo(path).filesystemFilePath(), gray, {}, iv::PngWriteOptions{}, true));
    BrowseContext context;
    QQuickView view;
    view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)}, {QStringLiteral("active"), true}, {QStringLiteral("fullScreen"), false}});
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(900, 600);
    view.loadFromModule("ImageViewer", "ViewerPage");
    view.show();
    QObject* page = view.rootObject();
    auto* image = page->property("view").value<ImageView*>();
    context.openPath(path);
    ASSERT_TRUE(settled(image));
    ASSERT_TRUE(image->grayImage());
    auto* panel = page->findChild<QObject*>(QStringLiteral("adjustPanel"));
    auto* saturation = page->findChild<QQuickItem*>(QStringLiteral("adjustSaturation"));
    auto* load = page->findChild<QQuickItem*>(QStringLiteral("adjustLoadCube"));
    ASSERT_NE(saturation, nullptr);
    ASSERT_NE(load, nullptr);

    QMetaObject::invokeMethod(page, "startAdjust");
    EXPECT_FALSE(saturation->isEnabled());
    EXPECT_FALSE(load->isEnabled());
    // White balance does not apply, its whole section is unavailable; exposure, in the section
    // of tone, does.
    QQuickItem* white = page->findChild<QQuickItem*>(QStringLiteral("adjustWhiteHeader"));
    QQuickItem* tone = page->findChild<QQuickItem*>(QStringLiteral("adjustToneHeader"));
    ASSERT_NE(white, nullptr);
    ASSERT_NE(tone, nullptr);
    EXPECT_FALSE(page->findChild<QQuickItem*>(QStringLiteral("adjustTemperature"))->isEnabled());
    EXPECT_FALSE(page->findChild<QQuickItem*>(QStringLiteral("adjustPickGray"))->isEnabled());
    EXPECT_TRUE(page->findChild<QQuickItem*>(QStringLiteral("adjustExposure"))->isEnabled());
    panel->setProperty("saturation", 0);
    panel->setProperty("temperature", 3000);
    EXPECT_DOUBLE_EQ(image->colorPreviewChroma(), 1) << "the preview leaves chroma alone";
    EXPECT_FALSE(image->colorPreviewWhite()) << "and white balance";
    EXPECT_FALSE(panel->property("changes").toBool());
    EXPECT_FALSE(findNamed(white, QStringLiteral("paneHeaderSwitch"))->isEnabled()) << "nothing to leave out";
    EXPECT_FALSE(findNamed(tone, QStringLiteral("paneHeaderSwitch"))->isEnabled());
    panel->setProperty("exposure", 1);
    EXPECT_TRUE(panel->property("changes").toBool());
    EXPECT_FALSE(findNamed(white, QStringLiteral("paneHeaderSwitch"))->isEnabled()) << "still nothing";
    EXPECT_TRUE(findNamed(tone, QStringLiteral("paneHeaderSwitch"))->isEnabled());
    ASSERT_TRUE(image->colorPreviewWhite());
    EXPECT_FLOAT_EQ(image->colorPreviewWhiteMatrix()(0, 0), 2) << "a stop, and no white balance";
    EXPECT_NEAR(image->colorPreviewWhiteMatrix()(0, 1), 0, 1e-6);

    panel->setProperty("midtones", 1.5);
    EXPECT_TRUE(image->colorPreviewZones());
    QMetaObject::invokeMethod(page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->modified(); }));
    EXPECT_TRUE(image->grayImage()) << "still one channel";
}

namespace {

// A window with one `ToolPanel` of the given properties, holding one row. Any warning of the
// QML engine fails the test.
struct ToolPanelFixture {
    QQmlEngine engine;
    std::unique_ptr<QObject> window;
    QQuickItem* panel = nullptr;

    explicit ToolPanelFixture(const QString& properties) {
        QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
            for (const QQmlError& warning : warnings) {
                ADD_FAILURE() << warning.toString().toStdString();
            }
        });
        QQmlComponent component(&engine);
        component.setData(QStringLiteral(R"(
            import QtQuick
            import QtQuick.Controls
            import ImageViewer
            ApplicationWindow {
                width: 800; height: 600; visible: true
                ToolPanel {
                    objectName: "panel"
                    animated: false
                    %1
                    Label { objectName: "row"; text: "A row" }
                    Timer { }
                }
            }
        )").arg(properties).toUtf8(), QUrl());
        EXPECT_TRUE(component.isReady()) << component.errorString().toStdString();
        window.reset(component.create());
        panel = window ? window->findChild<QQuickItem*>(QStringLiteral("panel")) : nullptr;
    }

    // The button with this text, if the panel shows one.
    QQuickItem* button(const QString& text) const {
        for (QQuickItem* item : panel->findChildren<QQuickItem*>()) {
            if (item->inherits("QQuickButton") && item->property("text").toString() == text
                && item->isVisible()) {
                return item;
            }
        }
        return nullptr;
    }
};

} // namespace

// Why: every tool's panel is a `ToolPanel`, so what it promises holds for all of them. A tool
// names its apply button, may ask for one more on the left, and hears of each by a signal.
// Input: a revealed panel that asks for "Crop" and "Reset". The truth is which buttons show
// and which signal each click sends.
TEST(ToolPanel, EndsInTheButtonsItsToolAsksFor) {
    ToolPanelFixture f(QStringLiteral(
        R"(revealed: true; title: "A tool"; applyText: "Crop"; applyName: "theApply"; extraText: "Reset")"));
    ASSERT_NE(f.panel, nullptr);
    QSignalSpy applied(f.panel, SIGNAL(applyRequested()));
    QSignalSpy cancelled(f.panel, SIGNAL(cancelRequested()));
    QSignalSpy extra(f.panel, SIGNAL(extraRequested()));

    ASSERT_NE(f.button(QStringLiteral("Crop")), nullptr);
    EXPECT_EQ(f.button(QStringLiteral("Crop")), f.panel->findChild<QQuickItem*>(QStringLiteral("theApply")));
    EXPECT_EQ(f.button(QStringLiteral("Apply")), nullptr);
    for (const char* text : {"Crop", "Cancel", "Reset"}) {
        ASSERT_NE(f.button(QString::fromLatin1(text)), nullptr) << text;
        QMetaObject::invokeMethod(f.button(QString::fromLatin1(text)), "clicked");
    }
    EXPECT_EQ(applied.count(), 1);
    EXPECT_EQ(cancelled.count(), 1);
    EXPECT_EQ(extra.count(), 1);

    // The tool can refuse to apply, as when nothing has changed.
    f.panel->setProperty("applyEnabled", false);
    EXPECT_FALSE(f.button(QStringLiteral("Crop"))->isEnabled());
    // Without a text there is no extra button.
    f.panel->setProperty("extraText", QString());
    EXPECT_EQ(f.button(QStringLiteral("Reset")), nullptr);
    EXPECT_NE(f.button(QStringLiteral("Cancel")), nullptr);
}

// Why: a tool that changes nothing, as the probe, has nothing to apply or cancel.
// Input: a panel with `buttons` off. The truth is that no button shows, and its row still does.
TEST(ToolPanel, HasNoButtonsWhenItsToolChangesNothing) {
    ToolPanelFixture f(QStringLiteral("revealed: true; buttons: false; fills: true"));
    ASSERT_NE(f.panel, nullptr);
    EXPECT_EQ(f.button(QStringLiteral("Apply")), nullptr);
    EXPECT_EQ(f.button(QStringLiteral("Cancel")), nullptr);
    EXPECT_TRUE(f.panel->findChild<QQuickItem*>(QStringLiteral("row"))->isVisible());
}

// Why: the page only says whether a panel is in view; where it stands is the panel's.
// Input: a panel in an 800 px window, hidden and then revealed. The truth is its place: out
// of the window and not drawn, then against the right edge over the whole height, with its
// row inside it below the heading.
TEST(ToolPanel, StandsAtTheRightEdgeWhenRevealed) {
    ToolPanelFixture f(QStringLiteral(R"(title: "A tool")"));
    ASSERT_NE(f.panel, nullptr);
    EXPECT_FALSE(f.panel->isVisible());
    EXPECT_EQ(f.panel->x(), f.panel->parentItem()->width());

    f.panel->setProperty("revealed", true);
    ASSERT_TRUE(waitUntil([&] { return f.panel->isVisible(); }));
    EXPECT_EQ(f.panel->x() + f.panel->width(), f.panel->parentItem()->width());
    EXPECT_EQ(f.panel->height(), f.panel->parentItem()->height());
    QQuickItem* row = f.panel->findChild<QQuickItem*>(QStringLiteral("row"));
    ASSERT_TRUE(waitUntil([&] { return row->width() > 0; }));
    const QRectF place = row->mapRectToItem(f.panel, QRectF(0, 0, row->width(), row->height()));
    EXPECT_TRUE(QRectF(0, 0, f.panel->width(), f.panel->height()).contains(place));
    EXPECT_GT(place.top(), 20) << "the heading comes first";
    EXPECT_LT(place.bottom(), 100) << "rows keep to the top";
}

// Why: Edit > Frame puts frames around the image as an edit, with a colour typed in hex, says
// the size it gives, refuses a frame of nothing, and can be undone. Input: a 40 x 20 JPEG and
// the dialog at its first settings (frames of 1, 12 and 1), the outer colour typed as ff0000;
// then a look with no frames and no shadow. The truth: "framed 68 x 48"; after OK the image is
// 68 x 48, red at its edge and white 2 pixels in; a look of nothing gives a problem; undo
// brings back 40 x 20.
TEST(Editing, TheFrameDialogFramesTheImage) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("small.jpg"));
    JpegOptions options;
    options.width = 40;
    options.height = 20;
    writeJpeg(path, options);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import ImageViewer
        Window {
            width: 600; height: 500; visible: true
            property alias view: image
            property alias dialog: dialog
            ImageView { id: image; anchors.fill: parent }
            FrameDialog { id: dialog; view: image }
        }
    )", QUrl());
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> root(component.create());
    auto* image = root->property("view").value<ImageView*>();
    auto* dialog = root->property("dialog").value<QObject*>();
    image->setSource(path);
    ASSERT_TRUE(settled(image));

    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    QQuickItem* result = findNamed(content, QStringLiteral("frameResult"));
    QQuickItem* outerColour = findNamed(content, QStringLiteral("frameOuterColour"));
    ASSERT_NE(result, nullptr);
    ASSERT_NE(outerColour, nullptr);
    EXPECT_TRUE(result->property("text").toString().endsWith(QStringLiteral("framed 68 × 48 pixels")))
        << result->property("text").toString().toStdString();
    outerColour->setProperty("text", QStringLiteral("ff0000"));
    QMetaObject::invokeMethod(outerColour, "editingFinished");
    EXPECT_EQ(outerColour->property("colour").value<QColor>(), QColor(255, 0, 0));

    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 68; }));
    EXPECT_EQ(image->imageHeight(), 48);
    const auto edited = image->editedImage().value<std::shared_ptr<iv::ImageSource>>();
    ASSERT_TRUE(edited);
    const auto pixels = iv::readLevel(*edited, 0, 0, {});
    ASSERT_TRUE(pixels.has_value());
    const auto* edge = reinterpret_cast<const std::uint8_t*>(pixels->row(24));
    EXPECT_EQ(qRgb(edge[2], edge[1], edge[0]), qRgb(255, 0, 0));
    EXPECT_EQ(qRgb(edge[2 * 4 + 2], edge[2 * 4 + 1], edge[2 * 4]), qRgb(255, 255, 255));

    const QVariantMap nothing{{QStringLiteral("frames"), QVariantList{}}, {QStringLiteral("shadow"), 0}};
    EXPECT_FALSE(image->frameProblem(nothing).isEmpty());
    image->undo();
    ASSERT_TRUE(waitUntil([&] { return image->status() == ImageView::Status::Ready && image->imageWidth() == 40; }));
}

namespace {

// A viewer page in a window of its own, showing what is at path once it is ready.
struct AdjustFixture {
    BrowseContext context;
    QQuickView view;
    QObject* page = nullptr;
    ImageView* image = nullptr;
    QObject* panel = nullptr;

    // Each test starts with every section unfolded, whatever an earlier one left remembered.
    explicit AdjustFixture(const QString& path, bool keepRemembered = false) {
        if (!keepRemembered) {
            QSettings().remove(QStringLiteral("Adjust"));
        }
        view.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                   {QStringLiteral("active"), true},
                                   {QStringLiteral("fullScreen"), false}});
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(900, 1600);  // the whole panel in view, every section open
        view.loadFromModule("ImageViewer", "ViewerPage");
        view.show();
        page = view.rootObject();
        image = page->property("view").value<ImageView*>();
        panel = page->findChild<QObject*>(QStringLiteral("adjustPanel"));
        context.openPath(path);
    }

    QQuickItem* named(const char* name) const { return page->findChild<QQuickItem*>(QLatin1StringView(name)); }
    QQuickItem* in(const char* header, const char* part) const { return findNamed(named(header), QLatin1StringView(part)); }
    // After a frame, so that what has just been shown or hidden is laid out.
    void click(QQuickItem* item) const {
        waitUntil([] { return false; }, 50);
        QTest::mouseClick(const_cast<QQuickView*>(&view), Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }
};

// The colour a gray of 0.2 in linear light takes under light of that white balance, as 8 bits
// of an RGB with that matrix.
Rgb grayUnder(iv::WhiteBalance balance, const iv::Matrix3& space = iv::rgbToXyz(iv::kSrgbPrimaries)) {
    const auto rgb = iv::whiteBalanceMatrix(balance, space).inverse() * std::array<double, 3>{0.2, 0.2, 0.2};
    const auto eight = [](double c) { return static_cast<std::uint8_t>(std::lround(iv::srgbEncode(c) * 255)); };
    return Rgb{eight(rgb[0]), eight(rgb[1]), eight(rgb[2])};
}

}  // namespace

// Why: Adjust is in sections in the order its stages run, and each shows whether it is in use,
// resets alone, and can be switched off to see whether it helps, losing nothing. Which are
// folded is remembered. Input: the panel over a JPEG; saturation and midtones changed, the Oklab
// section folded, switched off and on, and reset; then a new page. The truth: the in-use mark
// following the values even when folded, the preview leaving a section out while its value
// stays, a reset of one section leaving the other, and the fold kept by the new page.
TEST(Adjust, SectionsShowWhatIsInUseResetAloneAndSwitchOff) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    {
        AdjustFixture f(dir.path());
        ASSERT_TRUE(settled(f.image));
        QMetaObject::invokeMethod(f.page, "startAdjust");
        waitUntil([] { return false; }, 300);  // the panel slides in
        // The caption's reset arrow is what shows a section in use, folded or not.
        QQuickItem* mark = f.in("adjustOklabHeader", "paneHeaderReset");
        QQuickItem* toneMark = f.in("adjustToneHeader", "paneHeaderReset");
        ASSERT_NE(mark, nullptr);
        EXPECT_FALSE(mark->isEnabled());

        f.panel->setProperty("saturation", 50);
        f.panel->setProperty("midtones", 0.5);
        EXPECT_TRUE(mark->isEnabled());
        EXPECT_TRUE(toneMark->isEnabled());
        EXPECT_DOUBLE_EQ(f.image->colorPreviewChroma(), 0.5);

        f.click(f.in("adjustOklabHeader", "paneHeaderText"));
        EXPECT_FALSE(f.named("adjustSaturation")->isVisible()) << "folded";
        EXPECT_TRUE(mark->isVisible() && mark->isEnabled()) << "in use shows when folded too";

        f.click(f.in("adjustOklabHeader", "paneHeaderSwitch"));
        EXPECT_FALSE(f.panel->property("oklabOn").toBool());
        EXPECT_DOUBLE_EQ(f.image->colorPreviewChroma(), 1) << "left out of the preview";
        EXPECT_DOUBLE_EQ(f.panel->property("saturation").toDouble(), 50) << "but kept";
        EXPECT_TRUE(f.named("adjustOklabHeader")->property("collapsed").toBool()) << "the box does not fold it";
        f.click(f.in("adjustOklabHeader", "paneHeaderSwitch"));
        EXPECT_DOUBLE_EQ(f.image->colorPreviewChroma(), 0.5);

        f.click(f.in("adjustOklabHeader", "paneHeaderReset"));
        EXPECT_DOUBLE_EQ(f.panel->property("saturation").toDouble(), 100);
        EXPECT_FALSE(mark->isEnabled());
        EXPECT_DOUBLE_EQ(f.panel->property("midtones").toDouble(), 0.5) << "tone is another section";
        QMetaObject::invokeMethod(f.page, "cancelAdjust");
    }
    AdjustFixture again(dir.path(), true);
    EXPECT_TRUE(again.named("adjustOklabHeader")->property("collapsed").toBool());
    EXPECT_FALSE(again.named("adjustToneHeader")->property("collapsed").toBool());
}

// Why: the column of section boxes shows at a glance which sections change the picture, also
// folded: ticked while one does, empty and greyed at its defaults, empty but enabled while left
// out with its values kept. Input: the Oklab section at its defaults; saturation changed; the
// box clicked off; the section reset while off; saturation changed again. The truth: greyed
// and empty, then ticked, then empty and enabled with the value kept and left out of the
// preview, then greyed and on again after the reset, so the next change is ticked and shows.
TEST(Adjust, ASectionsBoxShowsWhetherItChangesThePicture) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);  // the panel slides in
    QQuickItem* box = f.in("adjustOklabHeader", "paneHeaderSwitch");
    ASSERT_NE(box, nullptr);
    const auto ticked = [&] { return box->property("checked").toBool(); };
    EXPECT_FALSE(ticked());
    EXPECT_FALSE(box->isEnabled()) << "at its defaults";

    f.panel->setProperty("saturation", 50);
    EXPECT_TRUE(ticked());
    EXPECT_TRUE(box->isEnabled());

    f.click(box);
    EXPECT_FALSE(ticked());
    EXPECT_TRUE(box->isEnabled()) << "left out, not at its defaults";
    EXPECT_FALSE(f.panel->property("oklabOn").toBool());
    EXPECT_DOUBLE_EQ(f.image->colorPreviewChroma(), 1);
    EXPECT_DOUBLE_EQ(f.panel->property("saturation").toDouble(), 50);

    f.click(f.in("adjustOklabHeader", "paneHeaderReset"));
    EXPECT_FALSE(ticked());
    EXPECT_FALSE(box->isEnabled());
    EXPECT_TRUE(f.panel->property("oklabOn").toBool()) << "on again, for the next change";
    EXPECT_TRUE(f.named("adjustSaturation")->isEnabled());

    f.panel->setProperty("saturation", 150);
    EXPECT_TRUE(ticked());
    EXPECT_DOUBLE_EQ(f.image->colorPreviewChroma(), 1.5);

    f.click(box);
    f.click(box);
    EXPECT_TRUE(ticked()) << "the box follows the section after clicks too";
}

// Why: the graph must draw the curve where the edit takes each tone, on axes in stops, and end
// it at white, as the picture is clipped there. Input: the graph of +1 EV on tones of middle
// gray, drawn 240 by 138. The truth: the curve bright at -4 EV in, -3 out, and nothing bright
// where the unchanged tone would be; flat along white at +0.5 EV in, which +1 EV takes past it;
// the tones before drawn at the bottom near middle gray.
TEST(ToneGraphView, DrawsTheCurveWhereTheEditTakesEachTone) {
    iv::StopsHistogram tones;
    tones.counts[static_cast<std::size_t>((std::log2(0.18) - iv::StopsHistogram::kLowStops) /
                                          (iv::StopsHistogram::kHighStops - iv::StopsHistogram::kLowStops) * iv::StopsHistogram::kBins)] = 500;
    iv::ColorEdit edit;
    edit.exposure = 1;
    const auto graph = std::make_shared<const iv::ToneGraph>(iv::toneGraph(tones, edit));
    QQuickWindow window;
    window.resize(240, 138);
    auto* view = new iv::ToneGraphView(window.contentItem());
    view->setSize(QSizeF(240, 138));
    view->setGraph(QVariant::fromValue(graph));
    window.show();
    waitUntil([] { return false; }, 150);
    const QImage image = window.grabWindow();
    ASSERT_FALSE(image.isNull());
    const auto brightest = [&](double x, double y) {
        int most = 0;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                most = std::max(most, qGray(image.pixel(static_cast<int>(x) + dx, static_cast<int>(y) + dy)));
            }
        }
        return most;
    };
    EXPECT_GT(brightest(view->xOf(-4), view->yOf(-3)), 180);
    EXPECT_LT(brightest(view->xOf(-4), view->yOf(-4.5)), 120);
    EXPECT_GT(brightest(view->xOf(0.5), view->yOf(0) + 1), 180) << "flat along white";
    EXPECT_GT(qGray(image.pixel(static_cast<int>(view->xOf(std::log2(0.18))), static_cast<int>(view->fieldBottom()) - 2)), 40) << "the tones before";
}

// Why: the zone pointed at is drawn as how much of its slider acts on each tone. Input: an
// empty graph with the zone "shadows", drawn 240 by 138. The truth: lighter than the field
// low at -5 EV, its centre, and the field itself there at white, where Shadows does not
// act.
TEST(ToneGraphView, DrawsTheZonePointedAt) {
    const auto graph = std::make_shared<const iv::ToneGraph>(iv::toneGraph(iv::StopsHistogram{}, iv::ColorEdit{}));
    QQuickWindow window;
    window.resize(240, 138);
    auto* view = new iv::ToneGraphView(window.contentItem());
    view->setSize(QSizeF(240, 138));
    view->setGraph(QVariant::fromValue(graph));
    view->setZone(QStringLiteral("shadows"));
    window.show();
    waitUntil([] { return false; }, 150);
    const QImage image = window.grabWindow();
    ASSERT_FALSE(image.isNull());
    // Between two lines of the grid, and under the curve.
    const int y = static_cast<int>(view->yOf(-7));
    EXPECT_GT(qGray(image.pixel(static_cast<int>(view->xOf(-5)), y)), 35);
    EXPECT_LT(qGray(image.pixel(static_cast<int>(view->xOf(0)) + 3, y)), 25);
}

// Why: the graph is wider than its bins, and putting each bin in one column left every few
// columns empty, so even tones looked like a comb. Input: the same count in every bin, drawn 280
// wide. The truth: every column from -10 to +2 EV has its bar at the bottom.
TEST(ToneGraphView, EvenTonesLeaveNoEmptyColumns) {
    iv::StopsHistogram tones;
    std::fill(tones.counts.begin(), tones.counts.end(), 100);
    const auto graph = std::make_shared<const iv::ToneGraph>(iv::toneGraph(tones, iv::ColorEdit{}));
    QQuickWindow window;
    window.resize(280, 138);
    auto* view = new iv::ToneGraphView(window.contentItem());
    view->setSize(QSizeF(280, 138));
    view->setGraph(QVariant::fromValue(graph));
    window.show();
    waitUntil([] { return false; }, 150);
    const QImage image = window.grabWindow();
    ASSERT_FALSE(image.isNull());
    const int y = static_cast<int>(view->fieldBottom()) - 3;
    for (int x = 1; x < 279; ++x) {
        EXPECT_GT(qGray(image.pixel(x, y)), 40) << x;
    }
}

// Why: the strips under the graph are read as a table, the gray that goes in over the gray that
// comes out, so each column must hold the pair the edit makes. Input: the graph of no change and
// of +1 EV, drawn 240 by 138. The truth: unchanged, both strips are alike in every column; with
// +1 EV, the lower one at -3 EV is as the upper one at -2 EV; at -0.8 EV it is lighter than the
// upper one but not white, as the shoulder holds it back, and at +0.5 EV it is white.
TEST(ToneGraphView, TheStripsPairEachToneWithWhatItBecomes) {
    QQuickWindow window;
    window.resize(240, 138);
    auto* view = new iv::ToneGraphView(window.contentItem());
    view->setSize(QSizeF(240, 138));
    window.show();
    const auto draw = [&](double exposure) {
        iv::ColorEdit edit;
        edit.exposure = exposure;
        view->setGraph(QVariant::fromValue(std::make_shared<const iv::ToneGraph>(iv::toneGraph(iv::StopsHistogram{}, edit))));
        waitUntil([] { return false; }, 150);
        return window.grabWindow();
    };
    const int upper = static_cast<int>(view->fieldBottom()) + 3;
    const int lower = static_cast<int>(view->tableBottom()) - 3;
    const auto grayAt = [&](const QImage& image, double stops, int y) { return qGray(image.pixel(static_cast<int>(view->xOf(stops)), y)); };

    const QImage unchanged = draw(0);
    ASSERT_FALSE(unchanged.isNull());
    for (int x = 0; x < 240; ++x) {
        EXPECT_NEAR(qGray(unchanged.pixel(x, upper)), qGray(unchanged.pixel(x, lower)), 1) << x;
    }
    const QImage brighter = draw(1);
    EXPECT_NEAR(grayAt(brighter, -3, lower), grayAt(brighter, -2, upper), 4);
    EXPECT_GT(grayAt(brighter, -3, lower), grayAt(brighter, -3, upper) + 20);
    EXPECT_GT(grayAt(brighter, -0.8, lower), grayAt(brighter, -0.8, upper) + 20);
    EXPECT_LT(grayAt(brighter, -0.8, lower), 250);
    EXPECT_GE(grayAt(brighter, 0.5, lower), 253);
}

// Why: a slider should make about the same change for the same distance everywhere: the
// temperature evenly in mireds, so the warm end, where most corrections are, is not squeezed,
// and an exponent evenly either side of 1. Input: the scales' ends, middles and values beyond
// them. The truth: 2000 K and 15000 K at the ends, the middle at the mean of their mireds (3529
// K, to the step of 50 K: 3550), 6500 K about a fifth from the right; an exponent of 1 halfway
// from 1/4 to 4; values beyond the ends kept at them.
TEST(SliderScale, SpreadsValuesEvenlyAsItsKindSays) {
    iv::SliderScale temperature;
    temperature.setKind(iv::SliderScale::Kind::Reciprocal);
    temperature.setFrom(2000);
    temperature.setTo(15000);
    temperature.setStep(50);
    EXPECT_EQ(temperature.valueAt(0), 2000);
    EXPECT_EQ(temperature.valueAt(1), 15000);
    EXPECT_EQ(temperature.valueAt(0.5), 3550);
    EXPECT_NEAR(temperature.positionOf(6500), 0.8, 0.01);
    EXPECT_EQ(temperature.positionOf(1000), 0);
    EXPECT_EQ(temperature.valueAt(2), 15000);

    iv::SliderScale power;
    power.setKind(iv::SliderScale::Kind::Logarithmic);
    power.setFrom(0.25);
    power.setTo(4);
    power.setStep(0.01);
    EXPECT_DOUBLE_EQ(power.positionOf(1), 0.5);
    EXPECT_DOUBLE_EQ(power.valueAt(0.75), 2);

    iv::SliderScale even;
    even.setFrom(-50);
    even.setTo(50);
    even.setStep(1);
    EXPECT_DOUBLE_EQ(even.positionOf(0), 0.5);
    EXPECT_EQ(even.valueAt(0.123), -38);
}

// Why: white balance applied as previewed. Input: 3200 K applied to a mid gray. The truth:
// the gray made bluer, and the section marked in use.
TEST(Adjust, TemperatureMovesEvenlyInMiredsAndTungstenMakesItBluer) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {{.width = 40, .height = 30}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QQuickItem* slider = f.named("adjustTemperatureSlider");
    ASSERT_NE(slider, nullptr);
    EXPECT_NEAR(slider->property("value").toDouble(), 0.8, 0.01) << "6500 K a fifth from the right";

    QMetaObject::invokeMethod(f.page, "startAdjust");
    EXPECT_FALSE(f.image->colorPreviewWhite());
    f.panel->setProperty("temperature", 3200);
    EXPECT_TRUE(f.image->colorPreviewWhite());
    EXPECT_TRUE(f.named("adjustWhiteHeader")->property("inUse").toBool());
    QMetaObject::invokeMethod(f.page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
    QSignalSpy probed(f.image, &ImageView::probed);
    f.image->probe(QPointF(5, 5));
    ASSERT_TRUE(probed.wait());
    const QColor colour = probed.first().first().toMap().value(QStringLiteral("color")).value<QColor>();
    EXPECT_GT(colour.blue(), colour.red() + 10);
}

// Why: exposure is a gain in linear light, shown by the preview's matrix and applied as shown,
// set in the section of tone. Input: a gray TIFF at 60 of 255; +5 EV, past the range; +2 EV,
// then +1 applied. The truth: +5 held to 3 EV, a gain of 8, as the slider ends there; a gain of
// 4 in the preview's matrix, with the section of tone in use; +1 EV applied gives twice the light.
TEST(Adjust, ExposureIsAppliedAsPreviewed) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 40, .height = 30, .pixel = [](int, int) { return Rgb{60, 60, 60}; }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");

    const auto encoded = [](double gain) { return static_cast<int>(std::lround(iv::srgbEncode(iv::srgbDecode(60 / 255.0) * gain) * 255)); };
    f.panel->setProperty("exposure", 5);
    ASSERT_TRUE(f.image->colorPreviewWhite());
    EXPECT_NEAR(f.image->colorPreviewWhiteMatrix()(0, 0), 8, 1e-5) << "held to 3 EV";
    EXPECT_DOUBLE_EQ(f.named("adjustExposure")->property("to").toDouble(), 3);
    f.panel->setProperty("exposure", 2);
    ASSERT_TRUE(f.image->colorPreviewWhite());
    EXPECT_NEAR(f.image->colorPreviewWhiteMatrix()(0, 0), 4, 1e-5);
    EXPECT_TRUE(f.named("adjustToneHeader")->property("inUse").toBool()) << "exposure is set with tone";
    EXPECT_FALSE(f.named("adjustWhiteHeader")->property("inUse").toBool());

    f.panel->setProperty("exposure", 1);
    QMetaObject::invokeMethod(f.page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
    QSignalSpy probed(f.image, &ImageView::probed);
    f.image->probe(QPointF(5, 5));
    ASSERT_TRUE(probed.wait());
    const QColor colour = probed.first().first().toMap().value(QStringLiteral("color")).value<QColor>();
    EXPECT_NEAR(colour.green(), encoded(2), 1);
}

// Why: tone is applied as previewed, and switched off it is left out of the preview and the
// graph. Input: a TIFF of middle gray, 118 of 255 (18 % of the light), and +1 EV of Midtones;
// the section switched off and on; then applied. The truth: tone in the preview and the graph's
// tones after about a stop brighter; nothing of it while off; the applied gray brighter than 150
// (twice the light is 161).
TEST(Adjust, ToneIsPreviewedAndApplied) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 40, .height = 30, .pixel = [](int, int) { return Rgb{118, 118, 118}; }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    const auto graph = [&] { return f.image->toneGraph().value<std::shared_ptr<const iv::ToneGraph>>(); };
    const auto peak = [](const iv::StopsHistogram& tones) {
        const auto at = std::max_element(tones.counts.begin(), tones.counts.end()) - tones.counts.begin();
        return iv::StopsHistogram::stopsAt(static_cast<double>(at) + 0.5);
    };
    ASSERT_TRUE(waitUntil([&] { return bool(graph()); }));

    f.panel->setProperty("midtones", 1);
    EXPECT_TRUE(f.image->colorPreviewZones());
    EXPECT_TRUE(f.named("adjustToneHeader")->property("inUse").toBool());
    EXPECT_NEAR(peak(graph()->after), std::log2(0.18) + 1, 0.15) << "middle gray, about a stop brighter";

    f.click(f.in("adjustToneHeader", "paneHeaderSwitch"));
    EXPECT_FALSE(f.image->colorPreviewZones());
    EXPECT_EQ(graph()->after, graph()->before);
    f.click(f.in("adjustToneHeader", "paneHeaderSwitch"));
    EXPECT_TRUE(f.image->colorPreviewZones());

    QMetaObject::invokeMethod(f.page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
    QSignalSpy probed(f.image, &ImageView::probed);
    f.image->probe(QPointF(5, 5));
    ASSERT_TRUE(probed.wait());
    EXPECT_GT(probed.first().first().toMap().value(QStringLiteral("color")).value<QColor>().green(), 150);
}

// Why: the graph of tone must follow the sliders at once, as they are dragged, without reading
// the picture again, and the tones it starts from must be the picture's. Input: a TIFF of middle
// gray; Adjust opened; +1 EV of exposure; Adjust closed. The truth: the tones before at -2.47
// EV; after +1 EV, at once, the curve a stop up and the tones after a stop higher, the tones
// before the same measurement; no graph once Adjust is closed.
TEST(Adjust, TheToneGraphFollowsExposureAndToneAtOnce) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 40, .height = 30, .pixel = [](int, int) { return Rgb{118, 118, 118}; }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    const auto graphOf = [&] { return f.image->toneGraph().value<std::shared_ptr<const iv::ToneGraph>>(); };
    EXPECT_FALSE(graphOf()) << "only while adjusting";
    QMetaObject::invokeMethod(f.page, "startAdjust");
    ASSERT_TRUE(waitUntil([&] { return bool(graphOf()); }));
    const auto peak = [](const iv::StopsHistogram& tones) {
        const auto at = std::max_element(tones.counts.begin(), tones.counts.end()) - tones.counts.begin();
        return iv::StopsHistogram::stopsAt(static_cast<double>(at) + 0.5);
    };
    EXPECT_NEAR(peak(graphOf()->before), std::log2(0.18), 0.1);
    EXPECT_EQ(graphOf()->after, graphOf()->before);
    QQuickItem* view = f.named("toneGraph");
    ASSERT_NE(view, nullptr);
    EXPECT_EQ(view->property("graph").value<std::shared_ptr<const iv::ToneGraph>>(), graphOf());

    const iv::StopsHistogram before = graphOf()->before;
    f.panel->setProperty("exposure", 1);
    EXPECT_NEAR(peak(graphOf()->after), std::log2(0.18) + 1, 0.1) << "at once, not after a measurement";
    EXPECT_EQ(graphOf()->before, before);
    EXPECT_NEAR(graphOf()->curve.front(), iv::ToneGraph::kGraphLowStops + 1, 1e-6);

    QMetaObject::invokeMethod(f.page, "cancelAdjust");
    ASSERT_TRUE(waitUntil([&] { return !graphOf(); }));
}

// Why: which tones a zone's slider moves is not obvious from its name, so the graph shows it
// while the slider is pointed at. Input: Adjust open on a gray picture; the pointer over the
// Shadows row, then over Blacks, then over the graph itself. The truth: the graph's zone is
// "shadows", then "blacks", then none.
TEST(Adjust, PointingAtAZoneSliderShowsItsZoneOnTheGraph) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 40, .height = 30, .pixel = [](int, int) { return Rgb{118, 118, 118}; }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    QQuickItem* graph = f.named("toneGraph");
    ASSERT_NE(graph, nullptr);
    // The panel slides in; it is pointed at once it is all in the window.
    ASSERT_TRUE(waitUntil([&] {
        return graph->property("graph").isValid() && graph->isVisible() &&
               graph->mapToScene(QPointF(graph->width(), 0)).x() <= f.view.width();
    }));
    QTest::mouseMove(&f.view, QPoint(1, 1));
    const auto pointAt = [&](const char* name) {
        QQuickItem* item = f.named(name);
        QTest::mouseMove(&f.view, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    };
    pointAt("adjustShadows");
    EXPECT_TRUE(waitUntil([&] { return graph->property("zone").toString() == QStringLiteral("shadows"); }));
    pointAt("adjustBlacks");
    EXPECT_TRUE(waitUntil([&] { return graph->property("zone").toString() == QStringLiteral("blacks"); }));
    pointAt("toneGraph");
    EXPECT_TRUE(waitUntil([&] { return graph->property("zone").toString().isEmpty(); }));
}

// Why: Pick gray is how most people will set white balance: click something neutral, or drag
// over it, and it becomes neutral. It reads the picture as it enters Adjust, so picking again
// with white balance already set finds the same; and it refuses what says nothing about the
// light. Input: a picture of a gray under 4000 K light with a magenta tint of 20, beside black;
// a click with a 5-pixel patch, a second click after white balance, exposure and tone are set, a drag,
// and a click on the black. The truth: about 4000 K and tint 20 each time (8-bit samples allow
// a little either way), the patch outlined at the size chosen, and a refusal saying it is dark.
TEST(Adjust, PickGrayMakesWhatIsClickedOrDraggedNeutral) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("tinted.tif"));
    const Rgb gray = grayUnder({4000, 20});
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 60, .height = 40, .pixel = [gray](int x, int) { return x < 40 ? gray : Rgb{1, 1, 1}; }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    // The panel slides in and the view narrows; the clicks need it settled.
    ASSERT_TRUE(waitUntil([&] { return f.image->width() < 800; }));
    double width = 0;
    QElapsedTimer still;
    still.start();
    ASSERT_TRUE(waitUntil([&] {
        if (f.image->width() != width) {
            width = f.image->width();
            still.restart();
        }
        return still.elapsed() > 200;
    }));
    for (int i = 0; i < 4; ++i) {
        f.image->zoomIn();
    }
    const QPointF far = f.image->imageToItem(QPointF(60, 40));
    ASSERT_TRUE(f.image->contains(far - QPointF(1, 1))) << "the whole picture in view";
    // The sample size belongs in the same right-hand column as the tint value.
    auto* patch = f.named("adjustPatchSize");
    auto* tint = f.named("adjustTintBox");
    ASSERT_TRUE(patch && tint);
    EXPECT_EQ(patch->mapToScene({patch->width(), 0}).x(), tint->mapToScene({tint->width(), 0}).x());
    auto* overlay = f.named("grayPick");
    ASSERT_NE(overlay, nullptr);
    EXPECT_FALSE(overlay->isVisible());
    f.click(f.named("adjustPickGray"));
    ASSERT_TRUE(f.panel->property("picking").toBool());
    EXPECT_TRUE(overlay->isVisible());
    const auto at = [&](double x, double y) { return f.image->mapToScene(f.image->imageToItem(QPointF(x, y))).toPoint(); };
    const auto expectFound = [&](const char* how) {
        EXPECT_NEAR(f.panel->property("temperature").toDouble(), 4000, 80) << how;
        EXPECT_NEAR(f.panel->property("tint").toDouble(), 20, 4) << how;
    };
    QSignalSpy picked(f.image, &ImageView::grayPicked);
    // The result may come while the mouse events are still being handled, so it is counted
    // rather than waited for after them.
    qsizetype seen = 0;
    const auto onePicked = [&] {
        const bool came = waitUntil([&] { return picked.count() > seen; });
        seen = picked.count();
        return came;
    };

    QTest::mouseClick(&f.view, Qt::LeftButton, Qt::NoModifier, at(20.5, 20.5));
    ASSERT_TRUE(onePicked());
    expectFound("a click");
    EXPECT_EQ(overlay->property("patch").toRectF(), QRectF(18, 18, 5, 5));

    f.panel->setProperty("temperature", 9000);
    f.panel->setProperty("exposure", 1);
    f.panel->setProperty("midtones", 0.5);
    QTest::mouseClick(&f.view, Qt::LeftButton, Qt::NoModifier, at(10.5, 30.5));
    ASSERT_TRUE(onePicked());
    expectFound("again, with white balance, exposure and tone set");

    QTest::mousePress(&f.view, Qt::LeftButton, Qt::NoModifier, at(5.5, 5.5));
    QTest::mouseMove(&f.view, at(15.5, 15.5));
    QTest::mouseMove(&f.view, at(30.5, 25.5));
    QTest::mouseRelease(&f.view, Qt::LeftButton, Qt::NoModifier, at(30.5, 25.5));
    ASSERT_TRUE(onePicked());
    expectFound("a drag");
    EXPECT_EQ(overlay->property("patch").toRectF(), QRectF(5, 5, 26, 21));

    QTest::mouseClick(&f.view, Qt::LeftButton, Qt::NoModifier, at(50.5, 20.5));
    ASSERT_TRUE(onePicked());
    expectFound("unchanged by a refusal");
    EXPECT_NE(f.panel->property("pickMessage").toString().indexOf(QStringLiteral("dark")), -1);

    QMetaObject::invokeMethod(f.page, "cancelAdjust");
    EXPECT_FALSE(overlay->isVisible());
    EXPECT_TRUE(overlay->property("patch").toRectF().isEmpty());
}

// Why: Pick gray must make the patch neutral as seen, also in a picture whose RGB is not the
// screen's. The preview is given the picture converted for the screen, so it must take colours
// back to the picture's RGB for the correction, and to the screen's after; corrected in the
// screen's, the patch only came close to gray. Input: a Display P3 picture, as phones make them, of a gray under 3500 K light
// with a tint of -30, picked; then applied. The truth: the patch's colour in the screen's RGB
// made neutral by the preview's matrices in turn, and the applied picture's patch neutral on screen,
// within a level.
TEST(Adjust, PickGrayIsNeutralOnScreenInAWideGamutPicture) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p3.tif"));
    const iv::IccBytes p3Profile = iv::profileFromCicp(12, 13);
    const auto p3 = iv::profileRgbToXyz(p3Profile);
    ASSERT_TRUE(p3);
    const Rgb gray = grayUnder({3500, -30}, *p3);
    iv::test::TiffImage tiff{.width = 30, .height = 20};
    tiff.iccProfile = p3Profile;
    tiff.pixel = [gray](int, int) { return gray; };
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {tiff});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    f.panel->setProperty("picking", true);
    QSignalSpy picked(f.image, &ImageView::grayPicked);
    f.image->pickGray(QRectF(10, 5, 5, 5));
    ASSERT_TRUE(picked.count() > 0 || picked.wait());
    EXPECT_NEAR(f.panel->property("temperature").toDouble(), 3500, 60);
    EXPECT_NEAR(f.panel->property("tint").toDouble(), -30, 3);

    // The patch as the screen (sRGB here) gets it, through the preview's matrices.
    const auto linear = [](std::uint8_t v) { return iv::srgbDecode(v / 255.0); };
    const iv::Matrix3 srgb = iv::rgbToXyz(iv::kSrgbPrimaries);
    const auto onScreen = srgb.inverse() * *p3 * std::array<double, 3>{linear(gray.r), linear(gray.g), linear(gray.b)};
    EXPECT_TRUE(f.image->colorPreviewOwnColors());
    const QMatrix4x4 m = f.image->colorPreviewToScreen() * f.image->colorPreviewWhiteMatrix() * f.image->colorPreviewToPicture();
    const QVector3D shown = m.map(QVector3D(float(onScreen[0]), float(onScreen[1]), float(onScreen[2])));
    EXPECT_NEAR(shown.x(), shown.y(), 0.01 * shown.y());
    EXPECT_NEAR(shown.y(), shown.z(), 0.01 * shown.y());

    QMetaObject::invokeMethod(f.page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
    QSignalSpy probed(f.image, &ImageView::probed);
    f.image->probe(QPointF(12, 7));
    ASSERT_TRUE(probed.wait());
    const QColor colour = probed.first().first().toMap().value(QStringLiteral("color")).value<QColor>();
    EXPECT_NEAR(colour.red(), colour.green(), 1);
    EXPECT_NEAR(colour.green(), colour.blue(), 1);
}

// Why: every value of Adjust can be set from the keyboard: a slider takes the keys when clicked,
// steps by its value's step with the arrows, and Enter gives the keys back to the picture without
// applying, so that a second Enter applies; and a number can be typed in its box. Input: a
// click on the contrast slider, Right twice and Page Down, Enter, then 4200 typed for the
// temperature, Enter, and Enter again. The truth: contrast 102 then 92, the panel no longer
// holding the keys after each Enter, 4200 K, and the edit applied by the last Enter.
TEST(Adjust, EveryValueCanBeSetFromTheKeyboard) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);  // the panel slides in
    QQuickItem* slider = f.named("adjustContrastSlider");
    ASSERT_NE(slider, nullptr);
    f.click(slider);
    EXPECT_TRUE(slider->hasActiveFocus()) << "a click gives it the keys";
    const double clicked = f.panel->property("contrast").toDouble();
    QTest::keyClick(&f.view, Qt::Key_Right);
    QTest::keyClick(&f.view, Qt::Key_Right);
    EXPECT_DOUBLE_EQ(f.panel->property("contrast").toDouble(), clicked + 2);
    QTest::keyClick(&f.view, Qt::Key_PageDown);
    EXPECT_DOUBLE_EQ(f.panel->property("contrast").toDouble(), clicked - 8);
    QTest::keyClick(&f.view, Qt::Key_Return);
    EXPECT_FALSE(f.panel->property("editing").toBool()) << "the keys went back";
    EXPECT_TRUE(f.page->property("adjusting").toBool()) << "and nothing was applied";

    QQuickItem* box = f.named("adjustTemperatureBox");
    ASSERT_NE(box, nullptr);
    auto* field = box->property("contentItem").value<QQuickItem*>();
    field->forceActiveFocus();
    QTest::keyClick(&f.view, Qt::Key_A, Qt::ControlModifier);
    for (const char key : {'4', '2', '0', '0'}) {
        QTest::keyClick(&f.view, key);
    }
    QTest::keyClick(&f.view, Qt::Key_Return);
    EXPECT_DOUBLE_EQ(f.panel->property("temperature").toDouble(), 4200);
    EXPECT_FALSE(f.panel->property("editing").toBool());
    EXPECT_TRUE(f.page->property("enterApplies").toBool());
    QMetaObject::invokeMethod(f.page, "applyTool");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
}

// Why: a section switched off keeps its values on view, greyed, to compare with; each value has
// an arrow that puts it back; and section captions stand on a band, unlike the browser's.
// Input: saturation changed, the Oklab section switched off and on, then the saturation's arrow.
// The truth: the saturation row disabled but showing 50 while off, the arrow enabled only while
// the value differs, 100 after it, and the caption banded.
TEST(Adjust, ASectionOffGreysItsValuesAndEachValueResetsAlone) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);
    QQuickItem* row = f.named("adjustSaturation");
    QQuickItem* reset = f.named("adjustSaturationReset");
    ASSERT_NE(reset, nullptr);
    EXPECT_FALSE(reset->isEnabled());
    EXPECT_TRUE(f.named("adjustOklabHeader")->property("banded").toBool());
    f.panel->setProperty("saturation", 50);
    EXPECT_TRUE(reset->isEnabled());

    f.click(f.in("adjustOklabHeader", "paneHeaderSwitch"));
    EXPECT_FALSE(row->isEnabled());
    EXPECT_TRUE(row->isVisible());
    EXPECT_EQ(f.named("adjustSaturationBox")->property("displayText").toString(), QStringLiteral("50"));
    f.click(f.in("adjustOklabHeader", "paneHeaderSwitch"));
    EXPECT_TRUE(row->isEnabled());

    f.click(reset);
    EXPECT_DOUBLE_EQ(f.panel->property("saturation").toDouble(), 100);
    EXPECT_EQ(f.named("adjustSaturationBox")->property("displayText").toString(), QStringLiteral("100"))
        << "the box follows a value set elsewhere";
}

// Why: picking gray is a mode, and it must be as easy to leave as to enter, without losing the
// adjustment: by the button again, or by Esc, which stops picking before it would leave the tool.
// The button must also show the mode truly after a reset stops it. Input: the button clicked
// twice; clicked, then Reset; clicked, then Esc twice. The truth: picking on then off; off after
// Reset, the button no longer pressed, and the next click starting it again; Esc stopping
// picking with Adjust still open, and the second Esc leaving Adjust.
TEST(Adjust, PickingGrayStopsByTheButtonAgainOrByEscape) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);
    QQuickItem* button = f.named("adjustPickGray");
    ASSERT_NE(button, nullptr);
    f.click(button);
    EXPECT_TRUE(f.panel->property("picking").toBool());
    EXPECT_TRUE(button->property("checked").toBool());
    f.click(button);
    EXPECT_FALSE(f.panel->property("picking").toBool());
    EXPECT_FALSE(button->property("checked").toBool());

    f.click(button);
    QMetaObject::invokeMethod(f.panel, "reset");
    EXPECT_FALSE(button->property("checked").toBool()) << "shows that the reset stopped it";
    f.click(button);
    EXPECT_TRUE(f.panel->property("picking").toBool()) << "one click starts it again";

    // Main's Esc calls stepBack, which a QML function answers as a QVariant.
    QVariant stepped;
    QMetaObject::invokeMethod(f.page, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    EXPECT_TRUE(stepped.toBool());
    EXPECT_FALSE(f.panel->property("picking").toBool());
    EXPECT_TRUE(f.page->property("adjusting").toBool()) << "Esc stopped picking, not Adjust";
    QMetaObject::invokeMethod(f.page, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    EXPECT_FALSE(f.page->property("adjusting").toBool());
}

// Why: a look is toned down by its strength, which waits for a table to be loaded, reaches the
// preview, and goes back to full with the section's reset, as a new look starts at full. Input:
// a made-up 2-point cube that swaps red and blue, strengths 40 and 0, then the caption's reset.
// The truth: the row disabled until a table is loaded; 0.4 in the preview; at 0 the table left
// out of the preview and the section no longer in use; after reset 100 and no table.
namespace {

// A colour table that swaps nothing: two samples a side, each colour itself.
void writeCube(const QString& path) {
    QDir().mkpath(QFileInfo(path).path());
    QFile cube(path);
    ASSERT_TRUE(cube.open(QIODevice::WriteOnly));
    cube.write("LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n");
}

// The folder of colour tables, set for one test and cleared after it, as the preferences are
// the application's own.
struct TablesFolder {
    explicit TablesFolder(const QString& folder) { iv::Preferences::instance()->setColorTablesFolder(folder); }
    ~TablesFolder() { iv::Preferences::instance()->setColorTablesFolder(QString()); }
};

}  // namespace

// Why: Adjust offers the tables of a folder by name, packs being folders of their own. Input: a
// folder with tables beside it and in a subfolder, one numbered past 9, a text file and a hidden
// folder. Truth: the names, below the folder and without the extension, in natural order; their
// files; and the wheel's steps, from no table to the last and no further.
TEST(ColorTableList, ListsTheTablesOfAFolderAndItsSubfoldersByName) {
    QTemporaryDir dir;
    writeCube(dir.filePath(QStringLiteral("warm.cube")));
    writeCube(dir.filePath(QStringLiteral("Film/stock 10.cube")));
    writeCube(dir.filePath(QStringLiteral("Film/stock 9.cube")));
    writeCube(dir.filePath(QStringLiteral(".hidden/secret.cube")));
    hideOnWindows(dir.filePath(QStringLiteral(".hidden")));
    touchFile(dir.filePath(QStringLiteral("notes.txt")));
    iv::ColorTableList tables;
    tables.setFolder(dir.path());
    ASSERT_TRUE(waitUntil([&] { return !tables.loading() && !tables.names().isEmpty(); }));
    EXPECT_EQ(tables.names(), (QStringList{"Film/stock 9", "Film/stock 10", "warm"}));
    EXPECT_EQ(tables.pathOf(QStringLiteral("Film/stock 10")), dir.filePath(QStringLiteral("Film/stock 10.cube")));
    EXPECT_EQ(tables.nameOf(dir.filePath(QStringLiteral("warm.cube"))), QStringLiteral("warm"));
    EXPECT_EQ(tables.nameOf(QStringLiteral("/elsewhere/warm.cube")), QString());

    EXPECT_EQ(tables.step(QString(), 1), QStringLiteral("Film/stock 9"));
    EXPECT_EQ(tables.step(QStringLiteral("Film/stock 9"), 2), QStringLiteral("warm"));
    EXPECT_EQ(tables.step(QStringLiteral("warm"), 1), QStringLiteral("warm")) << "stops at the last";
    EXPECT_EQ(tables.step(QStringLiteral("Film/stock 9"), -1), QString()) << "no table before the first";
    EXPECT_EQ(tables.step(QStringLiteral("not listed"), 1), QStringLiteral("Film/stock 9"));

    tables.setFolder(dir.filePath(QStringLiteral("missing")));
    EXPECT_TRUE(tables.names().isEmpty()) << "a folder that is not there lists nothing";
    EXPECT_FALSE(tables.loading());
}

// Why: trying looks should be quick: pick one by a few letters, or turn the wheel over the box
// to go through them, and None to drop it. Input: the Adjust panel with a folder of two tables.
// Truth: the box offers None and both; picking one loads it; the wheel moves to the next and
// back; None clears it; and the hint about Settings shows only while no folder is set.
TEST(Adjust, TablesOfTheFolderArePickedByNameOrByTheWheel) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    QTemporaryDir folder;
    writeCube(folder.filePath(QStringLiteral("a.cube")));
    writeCube(folder.filePath(QStringLiteral("b.cube")));
    TablesFolder kept(folder.path());
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    QQuickItem* box = f.named("adjustTableChoice");
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(waitUntil([&] { return box->property("names").toStringList().size() == 3; }));
    EXPECT_EQ(box->property("names").toStringList(), (QStringList{"None", "a", "b"}));
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("None"));
    EXPECT_FALSE(f.named("adjustTablesHint")->isVisible());

    QMetaObject::invokeMethod(box, "picked", Q_ARG(QString, QStringLiteral("a")));
    EXPECT_EQ(f.image->colorCubeName(), QStringLiteral("a"));
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("a"));

    // The panel slides in: the wheel must land where the box comes to rest, at the page's right
    // edge, which under a loaded machine is later than any fixed wait.
    QQuickItem* panel = f.named("adjustPanel");
    ASSERT_NE(panel, nullptr);
    ASSERT_TRUE(waitUntil([&] { return panel->x() + panel->width() == panel->parentItem()->width(); }));
    const QPointF at = box->mapToScene(QPointF(box->width() / 2, box->height() / 2));
    const auto turn = [&](int delta) {
        QWheelEvent wheel(at, f.view.mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&f.view, &wheel);
    };
    turn(-120);
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("b")) << "down goes to the next";
    EXPECT_EQ(f.image->colorCubeName(), QStringLiteral("b"));
    turn(60);
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("b")) << "half a notch is not a step yet";
    turn(60);
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("a")) << "up goes back";

    QMetaObject::invokeMethod(box, "picked", Q_ARG(QString, QStringLiteral("None")));
    EXPECT_EQ(f.image->colorCubeName(), QString());
    EXPECT_EQ(box->property("currentName").toString(), QStringLiteral("None"));

    iv::Preferences::instance()->setColorTablesFolder(QString());
    EXPECT_TRUE(waitUntil([&] { return f.named("adjustTablesHint")->isVisible(); }));
    EXPECT_EQ(box->property("names").toStringList(), QStringList{"None"});
}

TEST(Adjust, ALooksStrengthTonesItDown) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    const QString cubePath = dir.filePath(QStringLiteral("swap.cube"));
    {
        QFile cube(cubePath);
        ASSERT_TRUE(cube.open(QIODevice::WriteOnly));
        cube.write("LUT_3D_SIZE 2\n0 0 0\n0 0 1\n0 1 0\n0 1 1\n1 0 0\n1 0 1\n1 1 0\n1 1 1\n");
    }
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);
    QQuickItem* strength = f.named("adjustCubeStrength");
    ASSERT_NE(strength, nullptr);
    EXPECT_FALSE(strength->isEnabled()) << "nothing to tone down yet";

    ASSERT_EQ(f.image->loadColorCube(QUrl::fromLocalFile(cubePath)), QString());
    EXPECT_TRUE(strength->isEnabled());
    f.panel->setProperty("cubeStrength", 40);
    EXPECT_DOUBLE_EQ(f.image->colorPreviewCubeStrength(), 0.4);
    EXPECT_EQ(f.image->colorPreviewCubeSize(), 2);
    f.panel->setProperty("cubeStrength", 0);
    EXPECT_EQ(f.image->colorPreviewCubeSize(), 0) << "none of the table taken";
    EXPECT_EQ(f.image->colorPreviewLut().height(), 5) << "the curves and tone, whole and split for Local, alone, where the shader looks for them";
    EXPECT_FALSE(f.named("adjustLookHeader")->property("inUse").toBool());

    f.panel->setProperty("cubeStrength", 40);
    f.click(f.in("adjustLookHeader", "paneHeaderReset"));
    EXPECT_DOUBLE_EQ(f.panel->property("cubeStrength").toDouble(), 100);
    EXPECT_EQ(f.image->colorCubeName(), QString());
}

// Why: vibrance is one more value of the lightness and colour section, with a box for skin that
// matters only while vibrance acts. Input: vibrance 40, the box unticked, then the section's
// reset. The truth: the box greyed at 0 and live at 40; 0.4 and unprotected in the preview; the
// section in use; after reset vibrance 0 and the box ticked again.
TEST(Adjust, VibranceHasABoxForSkinAndResetsWithItsSection) {
    QTemporaryDir dir;
    writeTiltedJpeg(dir);
    AdjustFixture f(dir.path());
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    waitUntil([] { return false; }, 300);
    QQuickItem* box = f.named("adjustProtectSkin");
    ASSERT_NE(f.named("adjustVibrance"), nullptr);
    ASSERT_NE(box, nullptr);
    EXPECT_FALSE(box->isEnabled()) << "nothing to protect from at 0";
    EXPECT_TRUE(box->property("checked").toBool());

    f.panel->setProperty("vibrance", 40);
    EXPECT_TRUE(box->isEnabled());
    f.click(box);
    EXPECT_FALSE(f.panel->property("protectSkin").toBool());
    EXPECT_DOUBLE_EQ(f.image->colorPreviewVibrance(), 0.4);
    EXPECT_FALSE(f.image->colorPreviewProtectSkin());
    EXPECT_TRUE(f.named("adjustOklabHeader")->property("inUse").toBool());

    f.click(f.in("adjustOklabHeader", "paneHeaderReset"));
    EXPECT_DOUBLE_EQ(f.panel->property("vibrance").toDouble(), 0);
    EXPECT_TRUE(f.panel->property("protectSkin").toBool());
    EXPECT_TRUE(box->property("checked").toBool()) << "the box follows the panel";
}

// Why: Clarity and Local reach the preview and Apply from the panel, and the section of local
// contrast switched off leaves Clarity out. Input: a TIFF of a checker of 100 and 140 on gray,
// Clarity 80. The truth: the preview reads the base, with the clarity the slider gives; nothing
// of it while off; applied, the checker's two levels further apart than before. Local alone, with
// no zone moved, changes nothing, so the tone section is in use but nothing is to be applied.
TEST(Adjust, ClarityAndLocalArePreviewedAndApplied) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("checker.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 80, .height = 60, .pixel = [](int x, int y) {
                              const std::uint8_t v = ((x / 2 + y / 2) % 2) ? 140 : 100;
                              return Rgb{v, v, v};
                          }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");

    EXPECT_FALSE(f.named("adjustLocal")->isVisible()) << "not offered until it is tried on enough photos";
    EXPECT_DOUBLE_EQ(f.panel->property("local").toDouble(), 0.0);
    f.panel->setProperty("local", 100);
    EXPECT_TRUE(f.named("adjustToneHeader")->property("inUse").toBool());
    EXPECT_FALSE(f.panel->property("changes").toBool() && f.image->colorPreviewUsesBase()) << "Local alone reads nothing";
    f.panel->setProperty("local", 0);

    f.panel->setProperty("clarity", 80);
    EXPECT_TRUE(f.named("adjustDetailHeader")->property("inUse").toBool());
    EXPECT_DOUBLE_EQ(f.image->colorPreviewClarity(), 0.8);
    EXPECT_TRUE(waitUntil([&] { return f.image->colorPreviewUsesBase(); })) << "the base made on a worker";
    f.click(f.in("adjustDetailHeader", "paneHeaderSwitch"));
    EXPECT_DOUBLE_EQ(f.image->colorPreviewClarity(), 0.0);
    f.click(f.in("adjustDetailHeader", "paneHeaderSwitch"));
    EXPECT_DOUBLE_EQ(f.image->colorPreviewClarity(), 0.8);

    QMetaObject::invokeMethod(f.page, "applyAdjust");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified(); }));
    const auto green = [&](QPointF at) {
        QSignalSpy probed(f.image, &ImageView::probed);
        f.image->probe(at);
        EXPECT_TRUE(probed.wait());
        return probed.isEmpty() ? 0 : probed.first().first().toMap().value(QStringLiteral("color")).value<QColor>().green();
    };
    const int dark = green(QPointF(40.5, 30.5));
    const int light = green(QPointF(42.5, 30.5));
    EXPECT_GT(std::abs(light - dark), 40 + 15) << dark << " and " << light;
}

// Why: Haze reaches the preview from the panel, its other sliders wait for it, and the section
// switched off leaves it out. Input: a TIFF of a checker on gray; Haze 50. The truth: the map made
// on a worker and read; the limit and the sky enabled only with Haze set; nothing while off.
TEST(Adjust, HazeIsPreviewedFromThePanel) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("checker.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(),
                        {{.width = 80, .height = 60, .pixel = [](int x, int y) {
                              const std::uint8_t v = ((x / 2 + y / 2) % 2) ? 140 : 100;
                              return Rgb{v, static_cast<std::uint8_t>(v + 10), static_cast<std::uint8_t>(v + 20)};
                          }}});
    AdjustFixture f(path);
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startAdjust");
    EXPECT_FALSE(f.named("adjustHazeLimit")->isEnabled());
    EXPECT_FALSE(f.named("adjustHazeSky")->isEnabled());

    f.panel->setProperty("haze", 50);
    EXPECT_TRUE(f.named("adjustHazeLimit")->isEnabled());
    EXPECT_TRUE(f.named("adjustHazeSky")->isEnabled());
    EXPECT_TRUE(f.named("adjustDetailHeader")->property("inUse").toBool());
    EXPECT_TRUE(waitUntil([&] { return f.image->colorPreviewUsesHaze(); })) << "the map made on a worker";
    EXPECT_NEAR(f.image->colorPreviewHaze().x(), iv::kHazeStrength * 0.5, 1e-6);
    f.click(f.in("adjustDetailHeader", "paneHeaderSwitch"));
    EXPECT_FALSE(f.image->colorPreviewUsesHaze());
}

// Black and White, the other panel over the same edit. The fixture's picture is replaced by one of a
// blue and a yellow half, made here, so that a filter shows.
namespace {

struct BlackWhiteFixture : AdjustFixture {
    explicit BlackWhiteFixture(const QString& path) : AdjustFixture(withoutKept(path)) {
        panel = page->findChild<QObject*>(QStringLiteral("blackWhitePanel"));
    }
    double stop(int colour) const { return panel->property("mix").toList().value(colour).toDouble(); }

private:
    // Before the page is made, which reads which sections were left folded.
    static const QString& withoutKept(const QString& path) {
        QSettings().remove(QStringLiteral("BlackWhite"));
        return path;
    }
};

QString writeTwoColours(const QTemporaryDir& dir) {
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.pixel = [](int x, int) { return x < 150 ? Rgb{70, 110, 190} : Rgb{190, 170, 60}; };
    const QString path = dir.filePath(QStringLiteral("two.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    return path;
}

}  // namespace

// Why: the panel must do what it shows, from opening to the applied picture. Input: the red filter
// chosen by the panel, then Apply, over a blue and a yellow half. The truth: gray at once on
// opening and Apply enabled, though nothing was set; after Apply a gray picture with blue much
// darker than yellow, one step of Undo from the colours.
TEST(BlackWhite, AFilterIsAppliedAsOneEdit) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    EXPECT_EQ(f.page->property("tool").toString(), QStringLiteral("blackWhite"));
    EXPECT_TRUE(f.image->colorPreviewMixes()) << "gray from the start";
    EXPECT_TRUE(f.panel->property("changes").toBool());

    QObject* filter = f.named("bwFilter");
    ASSERT_NE(filter, nullptr);
    QMetaObject::invokeMethod(filter, "activated", Q_ARG(int, 3));
    EXPECT_EQ(f.panel->property("filter").toInt(), 3);
    EXPECT_LT(f.stop(5), -1) << "the filter sets the sliders";
    QMetaObject::invokeMethod(f.page, "applyTool");
    ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && f.image->modified() && !f.image->colorPreviewActive(); }));
    EXPECT_EQ(f.page->property("tool").toString(), QString());

    std::array<QColor, 2> read;
    for (int i = 0; i < 2; ++i) {
        QSignalSpy spy(f.image, &ImageView::probed);
        f.image->probe({i == 0 ? 50.0 : 250.0, 100.0});
        ASSERT_TRUE(waitUntil([&] { return spy.count() > 0; }));
        read[static_cast<std::size_t>(i)] = spy.last().first().toMap().value(QStringLiteral("color")).value<QColor>();
        EXPECT_EQ(read[static_cast<std::size_t>(i)].red(), read[static_cast<std::size_t>(i)].blue());
    }
    EXPECT_LT(read[0].red() + 60, read[1].red());
    f.image->undo();
    EXPECT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready && !f.image->modified(); }));
}

// Why: moving the colour seen is quicker than guessing its name. Input: On Picture, a press on the
// blue half and a drag 100 points down with the mouse, then the same on Esc. The truth: blue a stop
// darker, yellow where it was, the filter shown as set by hand; Esc leaving the mode before the tool.
TEST(BlackWhite, DraggingOnTheBlueDarkensTheBlue) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    waitUntil([] { return false; }, 300);
    f.click(f.named("bwPick"));
    ASSERT_TRUE(f.panel->property("picking").toBool());

    QSignalSpy picked(f.image, &ImageView::mixColourPicked);
    const QPoint blue = f.image->mapToScene(f.image->imageToItem({60, 100})).toPoint();
    QTest::mousePress(&f.view, Qt::LeftButton, Qt::NoModifier, blue);
    // Before the colour is known: the drag must be taken up all the same.
    QTest::mouseMove(&f.view, blue + QPoint(0, 60));
    QTest::mouseMove(&f.view, blue + QPoint(0, 100));
    ASSERT_TRUE(waitUntil([&] { return picked.count() > 0; }));
    QTest::mouseRelease(&f.view, Qt::LeftButton, Qt::NoModifier, blue + QPoint(0, 100));
    EXPECT_LT(f.stop(5), -0.8);
    EXPECT_DOUBLE_EQ(f.stop(2), 0);
    EXPECT_EQ(f.panel->property("filter").toInt(), -1);

    QVariant stepped;
    QMetaObject::invokeMethod(f.page, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    EXPECT_FALSE(f.panel->property("picking").toBool());
    EXPECT_EQ(f.page->property("tool").toString(), QStringLiteral("blackWhite"));
    QMetaObject::invokeMethod(f.page, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    EXPECT_EQ(f.page->property("tool").toString(), QString());
    EXPECT_FALSE(f.image->colorPreviewActive());
}

// Why: Clarity's base must follow the mix, or a filter's edge is taken for detail, and dragging must
// not queue a base for each step. Input: Clarity set, then the mix changed twenty times at once.
// The truth: the base there is in the end made with the last mix.
TEST(BlackWhite, ClarityFollowsTheMix) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    f.panel->setProperty("clarity", 80);
    ASSERT_TRUE(waitUntil([&] { return f.image->colorPreviewUsesBase() && f.image->colorPreviewBaseMixed(); }));
    for (int i = 1; i <= 20; ++i) {
        QMetaObject::invokeMethod(f.panel, "setColour", Q_ARG(QVariant, 5), Q_ARG(QVariant, -0.1 * i));
    }
    EXPECT_TRUE(waitUntil([&] { return std::abs(f.image->colorPreviewBaseMixHigh().y() + 2.0F) < 1e-5F; }));
    EXPECT_EQ(f.image->colorPreviewBaseMixHigh(), f.image->colorPreviewMixHigh());
}

// Why: the maps of Clarity and the others are made on a worker that reports to the view, and a view closed
// meanwhile was written to after it was gone, which crashed. Input: a picture large enough for the maps to take
// a while, Clarity set, and the window closed at once, ten times. The truth: nothing but getting to the end.
TEST(BlackWhite, ClosingWhileTheMapsAreMadeIsSafe) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 1600;
    image.height = 1200;
    image.pixel = [](int x, int y) { return Rgb{static_cast<std::uint8_t>(x / 8), static_cast<std::uint8_t>(y / 6), 90}; };
    const QString path = dir.filePath(QStringLiteral("large.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    for (int i = 0; i < 10; ++i) {
        BlackWhiteFixture f(path);
        ASSERT_TRUE(waitUntil([&] { return f.image->status() == ImageView::Status::Ready; }));
        QMetaObject::invokeMethod(f.page, "startBlackWhite");
        f.panel->setProperty("clarity", 80);
        waitUntil([] { return false; }, 5 * i);  // the worker at another place each time
    }
}

// Why: the two sliders must reach the edit as themselves, not each other, and go back with their section. Input:
// Dark areas at 70 and Light areas at -30 by their rows, then the section switched off, on and reset. The
// truth: the preview's own values each time, a share of 1, and 0 once off or reset.
TEST(BlackWhite, DarkAndLightAreasReachThePreviewAndReset) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    ASSERT_NE(f.named("bwDarkAreas"), nullptr);
    ASSERT_NE(f.named("bwLightAreas"), nullptr);
    QMetaObject::invokeMethod(f.named("bwDarkAreas"), "modified", Q_ARG(double, 70));
    QMetaObject::invokeMethod(f.named("bwLightAreas"), "modified", Q_ARG(double, -30));
    const auto expect = [&](double dark, double light) {
        EXPECT_DOUBLE_EQ(f.image->colorPreviewDarkAreas(), dark);
        EXPECT_DOUBLE_EQ(f.image->colorPreviewLightAreas(), light);
    };
    expect(0.7, -0.3);
    EXPECT_TRUE(f.panel->property("detailInUse").toBool());
    EXPECT_TRUE(waitUntil([&] { return f.image->colorPreviewUsesBase(); }));
    f.panel->setProperty("detailOn", false);
    expect(0, 0);
    f.panel->setProperty("detailOn", true);
    expect(0.7, -0.3);
    QMetaObject::invokeMethod(f.panel, "resetDetail");
    expect(0, 0);
}

// Why: Haze is applied before the colours are mixed but stands with Clarity, so it must go with that
// section and not with the filter's. Input: Haze at 40 by its row, then each section switched off, and
// each reset. The truth: the edit's haze is 0.4, whatever the filter's section does, and 0 once
// its own is off or reset.
TEST(BlackWhite, HazeGoesWithLocalContrast) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    const auto haze = [&] { return f.panel->property("settings").toMap().value(QStringLiteral("haze")).toDouble(); };
    ASSERT_NE(f.named("bwHaze"), nullptr);
    QMetaObject::invokeMethod(f.named("bwHaze"), "modified", Q_ARG(double, 40));
    EXPECT_DOUBLE_EQ(haze(), 0.4);
    EXPECT_TRUE(f.panel->property("detailInUse").toBool());
    EXPECT_FALSE(f.panel->property("mixInUse").toBool());
    f.panel->setProperty("mixOn", false);
    QMetaObject::invokeMethod(f.panel, "resetMix");
    EXPECT_DOUBLE_EQ(haze(), 0.4);
    f.panel->setProperty("detailOn", false);
    EXPECT_DOUBLE_EQ(haze(), 0);
    f.panel->setProperty("detailOn", true);
    EXPECT_DOUBLE_EQ(haze(), 0.4);
    QMetaObject::invokeMethod(f.panel, "resetDetail");
    EXPECT_DOUBLE_EQ(haze(), 0);
}

// Why: the graph shows Exposure and Contrast, which stay when the zones are folded away, so it must stay too,
// and be measured. Input: the panel as first opened, its zones folded; then a click that opens them. The truth: the
// graph is visible over Exposure and has data both times, while the Whites slider shows only once opened.
TEST(BlackWhite, TheGraphStaysWhenTheZonesAreFolded) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    QQuickItem* graph = f.named("bwToneGraph");
    ASSERT_NE(graph, nullptr);
    const auto expectShown = [&] {
        EXPECT_TRUE(waitUntil([&] { return graph->isVisible(); })) << "once the panel is open";
        EXPECT_LT(graph->y(), f.named("bwExposure")->y());
        EXPECT_TRUE(waitUntil([&] { return bool(graph->property("graph").value<std::shared_ptr<const iv::ToneGraph>>()); }));
    };
    expectShown();
    EXPECT_FALSE(f.named("bwWhites")->isVisible());
    QMetaObject::invokeMethod(f.named("bwZonesHeader"), "toggled");
    EXPECT_TRUE(f.named("bwWhites")->isVisible());
    expectShown();
}

// Why: the other half of that promise: the view must hand over the same maps while a slider moves, not a copy made
// anew. Input: Clarity set and its maps made, then sliders that read them moved. The truth: one image throughout, by
// its cache key, until the mix of colours changes and new maps are due.
TEST(BlackWhite, SlidersKeepTheMapsTheyRead) {
    QTemporaryDir dir;
    BlackWhiteFixture f(writeTwoColours(dir));
    ASSERT_TRUE(settled(f.image));
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    f.panel->setProperty("clarity", 10);
    ASSERT_TRUE(waitUntil([&] { return f.image->colorPreviewUsesBase() && f.image->colorPreviewBaseMixed(); }));
    const qint64 maps = f.image->colorPreviewToneBase().cacheKey();
    for (int i = 1; i <= 5; ++i) {
        f.panel->setProperty("clarity", 10 + i);
        f.panel->setProperty("darkAreas", 10 * i);
        f.panel->setProperty("exposure", 0.1 * i);
        EXPECT_EQ(f.image->colorPreviewToneBase().cacheKey(), maps);
    }
    QMetaObject::invokeMethod(f.panel, "setColour", Q_ARG(QVariant, 5), Q_ARG(QVariant, -1));
    EXPECT_TRUE(waitUntil([&] { return f.image->colorPreviewToneBase().cacheKey() != maps; }));
}

// Why: a picture that is gray already has no colours to mix, but tone and Clarity still serve it.
// Input: the panel over a gray picture. The truth: the colours and Haze unavailable, nothing to apply until
// exposure is set.
TEST(BlackWhite, AGrayPictureTakesAllButTheColours) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 60;
    image.height = 40;
    image.samples = 1;
    image.pixel = [](int x, int) { const auto v = static_cast<std::uint8_t>(60 + x); return Rgb{v, v, v}; };
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    BlackWhiteFixture f(path);
    ASSERT_TRUE(settled(f.image));
    ASSERT_TRUE(f.image->grayImage());
    QMetaObject::invokeMethod(f.page, "startBlackWhite");
    EXPECT_FALSE(f.named("bwMix")->property("available").toBool());
    EXPECT_FALSE(f.named("bwHaze")->isEnabled()) << "haze is known by its colour";
    EXPECT_FALSE(f.panel->property("changes").toBool());
    f.panel->setProperty("exposure", 0.5);
    EXPECT_TRUE(f.panel->property("changes").toBool());
}
