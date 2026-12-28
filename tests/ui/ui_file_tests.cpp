#include "ui_test_support.h"
#include "core/background/thumbnail_cache.h"

#include <QScreen>
#include <QStorageInfo>
#include <QTimeZone>
#include <QXmlStreamReader>

#include "core/metadata/exif.h"
#include "core/metadata/image_details.h"
#include "core/metadata/metadata_edit.h"
#include "core/model/image_source.h"
#include "core/save/file_io.h"
#include "test_exif.h"
#include "ui/files/metadata_jobs.h"

TEST(FileOperations, TrashKeepsTheFileRecoverableAndMovesToTheNextImage) {
    FileOpsFixture f;
    f.context.clickFile(2);
    QSignalSpy resets(f.context.files(), &QAbstractItemModel::modelReset);

    const QString unique = QStringLiteral("trash-%1.jpg").arg(QCoreApplication::applicationPid());
    ASSERT_TRUE(QFile::rename(f.path(QStringLiteral("c.jpg")), f.path(unique)));
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.currentName() != QStringLiteral("c.jpg"); }));

    f.context.trash({f.path(unique)});
    f.settle([&] { return f.context.fileCount() == 5; });

    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
    EXPECT_FALSE(QFileInfo::exists(f.path(unique)));
    EXPECT_TRUE(isInTrash(unique)) << "looked in " << trashFolder().toStdString();
    EXPECT_EQ(resets.count(), 0) << "a view would lose its scroll position";
}

// The view keeps a TIFF open while it is shown, and the file must still go to the trash. On
// Windows the Recycle Bin refused it twice: while libtiff's own opening shared no deletion
// (0x80270027), then while the file stayed mapped (0x80270028). The core test of renaming and
// deleting an open TIFF does not catch the second, so this one goes through the trash itself.
TEST(FileOperations, AShownTiffCanBeTrashedAndIsStillRead) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("trash-shown-%1.tif").arg(QCoreApplication::applicationPid()));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {{.width = 512, .height = 512, .tileSize = 256}});
    const auto source = iv::openImageSource(QFileInfo(path).filesystemFilePath());
    ASSERT_TRUE(source.has_value()) << source.error();
    ASSERT_TRUE((*source)->readTile({0, 0, 0, 0}, {}).has_value());

    const iv::FileJobResult result = iv::trashFiles({path}, {}, [](int) {});
    EXPECT_TRUE(result.problems.isEmpty()) << result.problems.join(u'|').toStdString();
    EXPECT_FALSE(QFileInfo::exists(path));
    EXPECT_TRUE((*source)->readTile({0, 0, 1, 1}, {}).has_value()) << "a tile not read before comes from the open file";
}

TEST(FileOperations, RemovingTheCurrentImageShowsTheNextAndTheLastShowsThePrevious) {
    FileOpsFixture f(3);
    f.context.clickFile(1);
    f.context.trash({f.path(QStringLiteral("b.jpg"))});
    f.settle([&] { return f.context.fileCount() == 2; });
    EXPECT_EQ(f.context.currentName(), QStringLiteral("c.jpg"));
    EXPECT_EQ(f.names(), QStringLiteral("c"));

    f.context.trash({f.path(QStringLiteral("c.jpg"))});
    f.settle([&] { return f.context.fileCount() == 1; });
    EXPECT_EQ(f.context.currentName(), QStringLiteral("a.jpg"));

    QSignalSpy emptied(&f.context, &BrowseContext::emptied);
    f.context.trash({f.path(QStringLiteral("a.jpg"))});
    f.settle([&] { return f.context.fileCount() == 0; });
    EXPECT_EQ(f.context.currentPath(), QString());
    EXPECT_EQ(emptied.count(), 1);
}

TEST(FileOperations, PermanentDeleteBypassesTheTrash) {
    FileOpsFixture f(3);
    f.context.clickFile(1);
    const int trashedBefore = static_cast<int>(QDir(trashFolder()).entryList(QDir::Files).size());

    f.context.deletePermanently({f.path(QStringLiteral("b.jpg"))});
    f.settle([&] { return f.context.fileCount() == 2; });
    EXPECT_TRUE(f.problems.isEmpty());
    EXPECT_FALSE(QFileInfo::exists(f.path(QStringLiteral("b.jpg"))));
    EXPECT_EQ(QDir(trashFolder()).entryList(QDir::Files).size(), trashedBefore);
    EXPECT_EQ(f.context.currentName(), QStringLiteral("c.jpg"));
}

TEST(FileOperations, PermanentDeleteReportsProblemsAndLeavesFolders) {
    FileOpsFixture f(1);
    const QString folder = f.path(QStringLiteral("sub"));
    ASSERT_TRUE(QDir().mkpath(folder));
    writeJpeg(QDir(folder).filePath(QStringLiteral("inside.jpg")));

    f.context.deletePermanently({folder, f.path(QStringLiteral("missing.jpg")), f.path(QStringLiteral("a.jpg"))});
    f.settle([&] { return f.context.fileCount() == 0; });
    EXPECT_EQ(f.problems.size(), 2) << f.problems.join(u'|').toStdString();
    EXPECT_TRUE(QFileInfo::exists(QDir(folder).filePath(QStringLiteral("inside.jpg"))));
}

TEST(FileOperations, RefreshFindsChangesAndKeepsCurrentAndSelectionByName) {
    FileOpsFixture f(3);
    f.context.clickFile(1);
    f.context.clickFile(2, Qt::ControlModifier);

    writeJpeg(f.path(QStringLiteral("0.jpg")));  // sorts first, so the rows move
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 4; }));
    EXPECT_EQ(f.context.currentName(), QStringLiteral("c.jpg"));
    EXPECT_EQ(f.context.currentIndex(), 3);
    EXPECT_EQ(f.names(), QStringLiteral("bc"));
}

TEST(FileOperations, NoticesChangesInTheFolderByItself) {
    FileOpsFixture f(2);
    writeJpeg(f.path(QStringLiteral("z.jpg")));
    EXPECT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
}

TEST(FileOperations, AChangedFileGetsANewThumbnailUrl) {
    FileOpsFixture f(1);
    const QModelIndex first = f.context.files()->index(0, 0);
    const auto url = [&] { return f.context.files()->data(first, f.context.files()->roleNames().key("thumbnail")).toString(); };
    const QString before = url();

    QFile file(f.path(QStringLiteral("a.jpg")));
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
    file.close();
    f.context.refresh();
    EXPECT_TRUE(waitUntil([&] { return url() != before; }));
}

TEST(FileOperations, CopiesKeepTheOriginalAndItsTime) {
    FileOpsFixture f(2);
    const QDateTime old = QDateTime::currentDateTime().addDays(-10);
    {
        QFile file(f.path(QStringLiteral("a.jpg")));
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(old, QFileDevice::FileModificationTime));
    }
    f.context.copyTo({f.path(QStringLiteral("a.jpg"))}, f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return QFileInfo::exists(f.otherPath(QStringLiteral("a.jpg"))); });
    EXPECT_TRUE(QFileInfo::exists(f.path(QStringLiteral("a.jpg"))));
    EXPECT_LT(std::abs(QFileInfo(f.otherPath(QStringLiteral("a.jpg"))).lastModified().secsTo(old)), 2);
}

// Why: photos from a CD, or locked in the camera, are read-only. Their copies took the attribute
// along, which kept the time from being set, and nobody wants it on a copy. Input: a read-only
// file ten days old. The truth: the copy has its time and can be written, the original is as it was.
TEST(FileOperations, CopiesOfReadOnlyFilesKeepTheTimeAndCanBeWritten) {
    FileOpsFixture f(2);
    const QString source = f.path(QStringLiteral("a.jpg"));
    const QDateTime old = QDateTime::currentDateTime().addDays(-10);
    {
        QFile file(source);
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(old, QFileDevice::FileModificationTime));
    }
    const auto writing = QFile::WriteOwner | QFile::WriteUser | QFile::WriteGroup | QFile::WriteOther;
    ASSERT_TRUE(QFile::setPermissions(source, QFile::permissions(source) & ~writing));
    f.context.copyTo({source}, f.other.path(), BrowseContext::SkipExisting);
    const QString copy = f.otherPath(QStringLiteral("a.jpg"));
    f.settle([&] { return QFileInfo::exists(copy); });
    EXPECT_LT(std::abs(QFileInfo(copy).lastModified().secsTo(old)), 2);
    EXPECT_TRUE(QFile::permissions(copy).testFlag(QFile::WriteOwner));
    EXPECT_FALSE(QFile::permissions(source).testFlag(QFile::WriteOwner));
    QFile::setPermissions(source, QFile::permissions(source) | QFile::WriteOwner);  // Windows could not remove it
}

TEST(FileOperations, MovesLeaveTheFolder) {
    FileOpsFixture f(3);
    f.context.moveTo({f.path(QStringLiteral("a.jpg")), f.path(QStringLiteral("b.jpg"))}, f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return f.context.fileCount() == 1; });
    EXPECT_TRUE(QFileInfo::exists(f.otherPath(QStringLiteral("a.jpg"))));
    EXPECT_TRUE(QFileInfo::exists(f.otherPath(QStringLiteral("b.jpg"))));
    EXPECT_EQ(f.context.currentName(), QStringLiteral("c.jpg"));
}

TEST(FileOperations, ConflictsFollowThePolicyAndNeverLoseAFile) {
    FileOpsFixture f(1);
    const QString source = f.path(QStringLiteral("a.jpg"));
    const QString existing = f.otherPath(QStringLiteral("a.jpg"));
    f.writeBytes(existing, 7);
    EXPECT_EQ(f.context.conflictCount({source}, f.other.path()), 1);
    const qint64 sourceSize = FileOpsFixture::size(source);

    f.context.copyTo({source}, f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return true; });
    EXPECT_EQ(FileOpsFixture::size(existing), 7) << "skip";

    f.context.copyTo({source}, f.other.path(), BrowseContext::KeepBoth);
    f.settle([&] { return QFileInfo::exists(f.otherPath(QStringLiteral("a (1).jpg"))); });
    EXPECT_EQ(FileOpsFixture::size(existing), 7) << "keep both";
    EXPECT_EQ(FileOpsFixture::size(f.otherPath(QStringLiteral("a (1).jpg"))), sourceSize);

    const int trashedBefore = static_cast<int>(QDir(trashFolder()).entryList(QDir::Files).size());
    f.context.copyTo({source}, f.other.path(), BrowseContext::ReplaceExisting);
    f.settle([&] { return FileOpsFixture::size(existing) == sourceSize; });
    EXPECT_TRUE(f.problems.isEmpty());
#ifndef Q_OS_WIN
    EXPECT_EQ(QDir(trashFolder()).entryList(QDir::Files).size(), trashedBefore + 1) << "the old file went to the trash";
#else
    Q_UNUSED(trashedBefore);
#endif
}

TEST(FileOperations, AFileNeverReplacesItself) {
    FileOpsFixture f(1);
    const QString source = f.path(QStringLiteral("a.jpg"));
    const qint64 size = FileOpsFixture::size(source);
    EXPECT_EQ(f.context.conflictCount({source}, f.dir.path()), 0);

    f.context.moveTo({source}, f.dir.path(), BrowseContext::ReplaceExisting);
    f.settle([&] { return true; });
    EXPECT_EQ(FileOpsFixture::size(source), size);
    EXPECT_TRUE(f.problems.isEmpty());

    f.context.copyTo({source}, f.dir.path(), BrowseContext::ReplaceExisting);
    f.settle([&] { return f.context.fileCount() == 2; });
    EXPECT_EQ(FileOpsFixture::size(source), size);
    EXPECT_EQ(FileOpsFixture::size(f.path(QStringLiteral("a (1).jpg"))), size);
    EXPECT_EQ(f.context.currentName(), QStringLiteral("a (1).jpg")) << "the new file is selected";
    EXPECT_EQ(f.names(), QStringLiteral("a (1)"));
}

TEST(FileOperations, FailuresAreReportedPerFileAndTheRestContinue) {
    FileOpsFixture f(2);
    const QStringList paths{f.path(QStringLiteral("missing.jpg")), f.path(QStringLiteral("a.jpg"))};
    f.context.copyTo(paths, f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return QFileInfo::exists(f.otherPath(QStringLiteral("a.jpg"))); });
    ASSERT_EQ(f.problems.size(), 1);
    EXPECT_TRUE(f.problems.front().startsWith(QStringLiteral("missing.jpg: ")));
}

TEST(FileOperations, CancellingStopsBeforeTheNextFile) {
    FileOpsFixture f(6);
    QSignalSpy finished(&f.context, &BrowseContext::operationFinished);
    f.context.copyTo(f.context.selectedPaths(), f.other.path(), BrowseContext::SkipExisting);
    f.context.cancelJob();
    f.settle([&] { return finished.count() == 1; });
    EXPECT_FALSE(f.context.busy());
}

TEST(FileOperations, RenameChecksTheNameAndSelectsTheResult) {
    FileOpsFixture f(3);
    const QString a = f.path(QStringLiteral("a.jpg"));
    EXPECT_FALSE(f.context.rename(a, QString()).isEmpty());
    EXPECT_FALSE(f.context.rename(a, QStringLiteral("x/y.jpg")).isEmpty());
    EXPECT_FALSE(f.context.rename(a, QStringLiteral("b.jpg")).isEmpty()) << "exists";
    EXPECT_TRUE(QFileInfo::exists(a));

    EXPECT_TRUE(f.context.rename(a, QStringLiteral("z.jpg")).isEmpty());
    f.settle([&] { return f.context.currentName() == QStringLiteral("z.jpg"); });
    EXPECT_FALSE(QFileInfo::exists(a));
    EXPECT_EQ(f.context.currentIndex(), 2);
    EXPECT_EQ(f.names(), QStringLiteral("z"));
}

TEST(FileOperations, FoldersCanBeCreatedRenamedAndTrashed) {
    FileOpsFixture f(1);
    QSignalSpy created(&f.context, &iv::BrowseContext::folderCreated);
    EXPECT_TRUE(f.context.createFolder(f.dir.path(), QStringLiteral("sub")).isEmpty());
    f.settle([&] { return QFileInfo(f.path(QStringLiteral("sub"))).isDir(); });
    // Said once the folder exists, for the file chooser to open it.
    ASSERT_TRUE(waitUntil([&] { return created.size() == 1; }));
    EXPECT_EQ(created.at(0).at(0).toString(), f.path(QStringLiteral("sub")));
    EXPECT_FALSE(f.context.createFolder(f.dir.path(), QStringLiteral("sub")).isEmpty());
    EXPECT_EQ(created.size(), 1) << "a name in use makes nothing";

    const QString sub = f.path(QStringLiteral("sub"));
    writeJpeg(QDir(sub).filePath(QStringLiteral("inside.jpg")));
    f.context.openPath(sub);
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 1; }));

    // Renaming the folder being shown follows it, and the image stays current.
    EXPECT_TRUE(f.context.rename(sub, QStringLiteral("renamed")).isEmpty());
    const QString renamed = f.path(QStringLiteral("renamed"));
    f.settle([&] { return f.context.directory() == renamed && f.context.fileCount() == 1; });
    EXPECT_EQ(f.context.currentName(), QStringLiteral("inside.jpg"));

    // Trashing it goes to its parent.
    const QString unique = QStringLiteral("folder-%1").arg(QCoreApplication::applicationPid());
    EXPECT_TRUE(f.context.rename(renamed, unique).isEmpty());
    const QString named = f.path(unique);
    f.settle([&] { return f.context.directory() == named && f.context.fileCount() == 1; });
    f.context.trashFolder(named);
    f.settle([&] { return !QFileInfo::exists(named) && f.context.directory() == f.dir.path(); });
    EXPECT_TRUE(isInTrash(unique));
    EXPECT_TRUE(f.problems.isEmpty());
}

TEST(FileOperations, RefusesToTrashHomeOrItsParents) {
    FileOpsFixture f(1);
    for (const QString& folder : {QDir::homePath(), QFileInfo(QDir::homePath()).absolutePath(), QDir::rootPath()}) {
        f.problems.clear();
        f.context.trashFolder(folder);
        EXPECT_FALSE(f.problems.isEmpty()) << folder.toStdString();
        EXPECT_TRUE(QFileInfo::exists(folder));
    }
}

TEST(FileOperations, SortsByEachKeyAndKeepsTheCurrentImage) {
    FileOpsFixture f(0);
    const auto write = [&](const char* name, int bytes, int age) {
        const QString path = f.path(QString::fromLatin1(name));
        f.writeBytes(path, bytes);
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addDays(-age), QFileDevice::FileModificationTime));
    };
    write("a.png", 30, 1);
    write("b.jpg", 10, 2);
    write("c.tif", 20, 3);
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    f.context.clickFile(1);

    const auto order = [&] {
        QString out;
        const auto* model = f.context.files();
        for (int row = 0; row < model->rowCount(); ++row) {
            out += model->data(model->index(row, 0)).toString().front();
        }
        return out;
    };
    const auto expectOrder = [&](BrowseContext::SortKey key, bool descending, const char* expected) {
        f.context.setSortKey(key);
        f.context.setSortDescending(descending);
        EXPECT_TRUE(waitUntil([&] { return order() == QString::fromLatin1(expected); })) << expected << " but " << order().toStdString();
        EXPECT_EQ(f.context.currentName(), QStringLiteral("b.jpg"));
        EXPECT_EQ(f.context.currentIndex(), order().indexOf(QLatin1Char('b')));
        EXPECT_EQ(f.names(), QStringLiteral("b"));
    };
    expectOrder(BrowseContext::SortBySize, false, "bca");
    expectOrder(BrowseContext::SortByDate, false, "cba");
    expectOrder(BrowseContext::SortByType, false, "bac");
    expectOrder(BrowseContext::SortByName, true, "cba");
    expectOrder(BrowseContext::SortByName, false, "abc");
}

// Why: photos of two cameras, or copied ones, are in order only by the time they were taken.
// Input: photos taken in the order c, a, b, with files dated otherwise and one zone written, which
// must not matter; d has no EXIF and a file date between a and b. Truth: c, a, d, b, and the
// reverse; the current image kept; a file added later takes its place; and a folder opened
// in this order ends in it too, from what was read before as from the files.
TEST(FileOperations, SortsByWhenPhotosWereTaken) {
    FileOpsFixture f(0);
    const auto write = [&](const char* name, const char* taken, const char* offset, const QDateTime& modified) {
        const QString path = f.path(QString::fromLatin1(name));
        auto bytes = iv::test::encodeJpeg(JpegOptions{});
        if (*taken) {
            ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {taken, offset}, {}}), true);
        }
        ASSERT_TRUE(iv::writeFileSafely(QFileInfo(path).filesystemFilePath(), bytes, false));
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(modified, QFileDevice::FileModificationTime));
    };
    const auto at = [](int hour) { return QDateTime(QDate(2026, 7, 10), QTime(hour, 0)); };
    write("a.jpg", "2026-07-10 11:00:00", "", at(23));
    write("b.jpg", "2026-07-10 14:00:00", "+12:00", at(20));  // the earliest, were zones counted
    write("c.jpg", "2026-07-10 10:00:00", "", at(22));
    write("d.jpg", "", "", at(13));
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 4; }));
    f.context.clickFile(1);

    const auto order = [](const BrowseContext& context) {
        QString out;
        const auto* model = context.files();
        for (int row = 0; row < model->rowCount(); ++row) {
            out += model->data(model->index(row, 0)).toString().front();
        }
        return out;
    };
    f.context.setSortKey(BrowseContext::SortByTaken);
    EXPECT_TRUE(waitUntil([&] { return order(f.context) == QStringLiteral("cadb"); })) << order(f.context).toStdString();
    EXPECT_EQ(f.context.currentName(), QStringLiteral("b.jpg"));
    EXPECT_EQ(f.names(), QStringLiteral("b"));
    f.context.setSortDescending(true);
    EXPECT_TRUE(waitUntil([&] { return order(f.context) == QStringLiteral("bdac"); })) << order(f.context).toStdString();
    f.context.setSortDescending(false);
    write("e.jpg", "2026-07-10 10:30:00", "", at(21));
    f.context.refresh();
    EXPECT_TRUE(waitUntil([&] { return order(f.context) == QStringLiteral("ceadb"); })) << order(f.context).toStdString();

    for (const bool known : {true, false}) {
        if (!known) {
            ASSERT_TRUE(iv::ThumbnailProvider::diskCache()->clear());
        }
        BrowseContext other;
        other.setSortKey(BrowseContext::SortByTaken);
        other.openPath(f.context.directory());
        EXPECT_TRUE(waitUntil([&] { return order(other) == QStringLiteral("ceadb"); })) << known << order(other).toStdString();
    }
}

namespace {

// A photo p of a JPEG, its RAW and two sidecars, with another photo and a text file beside it.
// The files other than the JPEGs hold only bytes, as nothing reads them.
struct PhotoFixture : FileOpsFixture {
    PhotoFixture() : FileOpsFixture(1) {
        writeJpeg(path(QStringLiteral("p.JPG")));
        writeBytes(path(QStringLiteral("p.RW2")), 20);
        writeBytes(path(QStringLiteral("p.RW2.pp3")), 21);
        writeBytes(path(QStringLiteral("p.xmp")), 22);
        writeBytes(path(QStringLiteral("notes.txt")), 23);
        context.refresh();
        EXPECT_TRUE(waitUntil([&] { return context.fileCount() == 2 && photo().size() == 4; }));
    }
    QStringList photo() const { return context.photoFiles({path(QStringLiteral("p.JPG"))}); }
    // What a folder holds, in the order of plain names.
    static QString listing(const QTemporaryDir& folder) {
        return QDir(folder.path()).entryList(QDir::Files, QDir::Name).join(u' ');
    }
};

const QString kPhoto = QStringLiteral("p.JPG p.RW2 p.RW2.pp3 p.xmp");

}  // namespace

// Why: a RAW and sidecars left behind when their JPEG is moved or trashed are as good as lost, as
// the browser does not show them. The truth is what is in the folders afterwards.
TEST(Photos, AreCopiedMovedAndDeletedWhole) {
    PhotoFixture f;
    f.context.copyTo(f.photo(), f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return PhotoFixture::listing(f.other) == kPhoto; });
    EXPECT_EQ(FileOpsFixture::size(f.otherPath(QStringLiteral("p.RW2.pp3"))), 21);

    QTemporaryDir third;
    f.context.moveTo(f.photo(), third.path(), BrowseContext::SkipExisting);
    f.settle([&] { return f.context.fileCount() == 1; });
    EXPECT_EQ(PhotoFixture::listing(third), kPhoto);
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt"));

    f.context.openPath(third.path());
    ASSERT_TRUE(waitUntil([&] { return f.photo().size() == 1 && f.context.fileCount() == 1; }));
    f.context.deletePermanently(f.context.photoFiles(f.context.selectedPaths()));
    f.settle([&] { return f.context.fileCount() == 0; });
    EXPECT_EQ(PhotoFixture::listing(third), QString());
    EXPECT_TRUE(f.problems.isEmpty()) << f.problems.join(u'|').toStdString();
}

// Why: camera numbers repeat. With a free name looked for file by file, a copied JPEG became
// "p (1).JPG" while its RAW kept the name, next to the other photo's JPEG. Input: a target with
// another p.RW2 alone. The truth: one new name for all four.
TEST(Photos, KeepBothFindsOneNameForTheWhole) {
    PhotoFixture f;
    f.writeBytes(f.otherPath(QStringLiteral("p.RW2")), 5);
    f.writeBytes(f.otherPath(QStringLiteral("p (1).xmp")), 6);
    EXPECT_EQ(f.context.conflictCount(f.photo(), f.other.path()), 1);
    f.context.copyTo(f.photo(), f.other.path(), BrowseContext::KeepBoth);
    const QString expected = QStringLiteral("p (1).xmp p (2).JPG p (2).RW2 p (2).RW2.pp3 p (2).xmp p.RW2");
    f.settle([&] { return PhotoFixture::listing(f.other) == expected; });
    EXPECT_EQ(PhotoFixture::listing(f.other).toStdString(), expected.toStdString());
    EXPECT_EQ(FileOpsFixture::size(f.otherPath(QStringLiteral("p.RW2"))), 5);

    // Copied onto itself it gets a name the same way.
    f.context.copyTo(f.photo(), f.dir.path(), BrowseContext::SkipExisting);
    f.settle([&] { return f.context.fileCount() == 3; });
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt p (1).JPG p (1).RW2 p (1).RW2.pp3 p (1).xmp ") + kPhoto);
}

// Skip must not put a JPEG beside another photo's RAW, yet bring the RAWs of photos whose JPEGs
// were copied before, which is how a card is copied in two goes.
TEST(Photos, SkipBringsWhatIsMissingButNeverMixesTwoPhotos) {
    PhotoFixture f;
    f.writeBytes(f.otherPath(QStringLiteral("p.RW2")), 5);
    f.context.copyTo(f.photo(), f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return true; });
    EXPECT_EQ(PhotoFixture::listing(f.other), QStringLiteral("p.RW2"));

    ASSERT_TRUE(QFile::remove(f.otherPath(QStringLiteral("p.RW2"))));
    f.context.copyTo({f.path(QStringLiteral("p.JPG"))}, f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return PhotoFixture::listing(f.other) == QStringLiteral("p.JPG"); });
    f.context.copyTo(f.photo(), f.other.path(), BrowseContext::SkipExisting);
    f.settle([&] { return PhotoFixture::listing(f.other) == kPhoto; });
    EXPECT_EQ(PhotoFixture::listing(f.other), kPhoto);
}

// Why: two cameras, or two folders of a card, give the same numbers. Nothing in the target was in
// the way beforehand, so nothing was asked, and the second photo was left out without a word; with
// Replace it would send the first to the trash. Truth: both are there, each whole.
TEST(Photos, OfOneNameFromTwoFoldersAreBothBrought) {
    for (const auto policy : {iv::ConflictPolicy::Skip, iv::ConflictPolicy::Replace}) {
        PhotoFixture f;
        QTemporaryDir second;
        f.writeBytes(second.filePath(QStringLiteral("p.JPG")), 7);
        f.writeBytes(second.filePath(QStringLiteral("p.RW2")), 8);
        const QStringList both{f.path(QStringLiteral("p.JPG")), second.filePath(QStringLiteral("p.JPG")),
                               f.path(QStringLiteral("p.RW2")), second.filePath(QStringLiteral("p.RW2"))};
        const auto result = iv::copyFiles(both, f.other.path(), policy, {}, [](int) {});
        EXPECT_TRUE(result.problems.isEmpty()) << result.problems.join(u'|').toStdString();
        EXPECT_EQ(PhotoFixture::listing(f.other), QStringLiteral("p (1).JPG p (1).RW2 p.JPG p.RW2"));
        EXPECT_EQ(FileOpsFixture::size(f.otherPath(QStringLiteral("p (1).JPG"))), 7);
        EXPECT_EQ(FileOpsFixture::size(f.otherPath(QStringLiteral("p (1).RW2"))), 8);
    }
}

// Why: a JPEG in one folder and its RAW in another is worse than a move that did not happen, while
// for a lost sidecar the photo need not stay behind. Input: lists naming a file that is gone.
TEST(Photos, AreLeftWhereTheyWereWhenAPictureFailsButNotForASidecar) {
    const auto transfer = [](const QStringList& paths, const PhotoFixture& f, bool move) {
        return move ? iv::moveFiles(paths, f.other.path(), iv::ConflictPolicy::Skip, {}, [](int) {})
                    : iv::copyFiles(paths, f.other.path(), iv::ConflictPolicy::Skip, {}, [](int) {});
    };
    for (const bool move : {false, true}) {
        PhotoFixture f;
        const QStringList photo = f.photo();
        ASSERT_TRUE(QFile::remove(f.path(QStringLiteral("p.RW2"))));
        auto result = transfer(photo + QStringList{f.path(QStringLiteral("a.jpg"))}, f, move);
        EXPECT_EQ(result.problems.size(), 1) << result.problems.join(u'|').toStdString();
        EXPECT_EQ(PhotoFixture::listing(f.other), QStringLiteral("a.jpg")) << "the next photo is not held up, move " << move;
        EXPECT_TRUE(QFileInfo::exists(f.path(QStringLiteral("p.JPG"))));

        f.writeBytes(f.path(QStringLiteral("p.RW2")), 20);
        ASSERT_TRUE(QFile::remove(f.path(QStringLiteral("p.RW2.pp3"))));
        result = transfer(photo, f, move);
        EXPECT_EQ(result.problems.size(), 1) << result.problems.join(u'|').toStdString();
        EXPECT_EQ(PhotoFixture::listing(f.other), QStringLiteral("a.jpg p.JPG p.RW2 p.xmp"));
        EXPECT_EQ(QFileInfo::exists(f.path(QStringLiteral("p.JPG"))), !move);
    }
}

// Between disks a move copies and removes, which is another path through the code. Needs a second
// file system, which Linux has in memory.
TEST(Photos, MoveBetweenDisksAndKeepTheirTimes) {
    PhotoFixture f;
    QTemporaryDir elsewhere(QStringLiteral("/dev/shm/iv-photos-XXXXXX"));
    if (!elsewhere.isValid() || QStorageInfo(elsewhere.path()).rootPath() == QStorageInfo(f.dir.path()).rootPath()) {
        GTEST_SKIP() << "no second file system";
    }
    const QDateTime old = QDateTime::currentDateTime().addDays(-10);
    {
        QFile file(f.path(QStringLiteral("p.RW2")));
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(old, QFileDevice::FileModificationTime));
    }
    const QStringList photo = f.photo();
    const QStringList broken = photo + QStringList{f.path(QStringLiteral("p.dng"))};  // not there, so nothing may move
    EXPECT_EQ(iv::moveFiles(broken, elsewhere.path(), iv::ConflictPolicy::Skip, {}, [](int) {}).problems.size(), 1);
    EXPECT_EQ(PhotoFixture::listing(elsewhere), QString());
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt ") + kPhoto);

    EXPECT_TRUE(iv::moveFiles(photo, elsewhere.path(), iv::ConflictPolicy::Skip, {}, [](int) {}).problems.isEmpty());
    EXPECT_EQ(PhotoFixture::listing(elsewhere), kPhoto);
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt"));
    EXPECT_LT(std::abs(QFileInfo(elsewhere.filePath(QStringLiteral("p.RW2"))).lastModified().secsTo(old)), 2);
}

// Why: a sidecar is found by its name, so a rename of the picture alone cuts it off. A name that
// any of the files cannot have is refused before the first is touched.
TEST(Photos, AreRenamedWhole) {
    PhotoFixture f;
    const QString p = f.path(QStringLiteral("p.JPG"));
    f.writeBytes(f.path(QStringLiteral("trip.xmp")), 3);
    EXPECT_TRUE(f.context.rename(p, QStringLiteral("trip.JPG")).contains(QStringLiteral("trip.xmp")));
    EXPECT_FALSE(f.context.rename(p, QStringLiteral("other.RW2")).isEmpty()) << "two files would get one name";
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt ") + kPhoto + QStringLiteral(" trip.xmp"));

    EXPECT_TRUE(f.context.rename(p, QStringLiteral("sea.JPG")).isEmpty());
    f.settle([&] { return f.context.currentName() == QStringLiteral("sea.JPG"); });
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt sea.JPG sea.RW2 sea.RW2.pp3 sea.xmp trip.xmp"));

    // Only the extension: what is named after the whole name follows it, the rest stays.
    const iv::Renames renames = iv::photoRenames({QStringLiteral("p.JPG"), QStringLiteral("p.RW2"), QStringLiteral("p.JPG.xmp")},
                                                 QStringLiteral("p.jpeg"));
    EXPECT_EQ(renames, (iv::Renames{{QStringLiteral("p.JPG"), QStringLiteral("p.jpeg")},
                                    {QStringLiteral("p.JPG.xmp"), QStringLiteral("p.jpeg.xmp")}}));
}

TEST(Photos, AFailedRenameGivesTheNamesBack) {
    PhotoFixture f;
    const iv::FileJobResult result = iv::renameFiles(
        f.dir.path(), {{QStringLiteral("p.JPG"), QStringLiteral("q.JPG")}, {QStringLiteral("gone.RW2"), QStringLiteral("q.RW2")}});
    EXPECT_EQ(result.problems.size(), 1);
    EXPECT_TRUE(result.created.isEmpty());
    EXPECT_EQ(PhotoFixture::listing(f.dir), QStringLiteral("a.jpg notes.txt ") + kPhoto);

    const iv::FileJobResult sidecar = iv::renameFiles(
        f.dir.path(), {{QStringLiteral("p.JPG"), QStringLiteral("q.JPG")}, {QStringLiteral("gone.xmp"), QStringLiteral("q.xmp")}});
    EXPECT_EQ(sidecar.problems.size(), 1);
    EXPECT_EQ(sidecar.created, QStringList{f.path(QStringLiteral("q.JPG"))}) << "a sidecar is not worth undoing it";
}

// Why: what Del takes has to be seen beforehand. Input: the photo of four files, a RAW alone with a
// sidecar, a JPEG alone. The truth is the badges, the names behind them and the counts.
TEST(Photos, ShowWhatBelongsToThem) {
    PhotoFixture f;
    f.writeBytes(f.path(QStringLiteral("r.ARW")), 10);
    f.writeBytes(f.path(QStringLiteral("r.xmp")), 10);
    f.writeBytes(f.path(QStringLiteral("a.xmp")), 10);
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    const auto* files = f.context.files();
    const auto value = [&](int row, const char* role) { return files->data(files->index(row, 0), files->roleNames().key(role)); };
    EXPECT_EQ(value(0, "badge").toString(), QStringLiteral("XMP"));
    EXPECT_EQ(value(1, "badge").toString(), QStringLiteral("RAW +2"));
    EXPECT_EQ(value(1, "files").toStringList().join(u' '), kPhoto);
    EXPECT_EQ(value(2, "name").toString(), QStringLiteral("r.ARW")) << "a RAW alone is listed too";
    EXPECT_EQ(value(2, "badge").toString(), QStringLiteral("RAW +1"));
    EXPECT_TRUE(f.context.summary().contains(QStringLiteral("3 photos, 8 files"))) << f.context.summary().toStdString();

    // A sidecar written later changes the badge and leaves the thumbnail and the rows alone.
    QSignalSpy changes(files, &QAbstractItemModel::dataChanged);
    QSignalSpy resets(files, &QAbstractItemModel::modelReset);
    ASSERT_TRUE(QFile::remove(f.path(QStringLiteral("a.xmp"))));
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return value(0, "badge").toString().isEmpty(); }));
    EXPECT_EQ(resets.count(), 0);
    for (const auto& change : changes) {
        EXPECT_FALSE(change.at(2).value<QList<int>>().contains(files->roleNames().key("thumbnail")));
    }
}

// Why: deleting just the JPEGs, or the RAWs not worth keeping, is common, and must never remove a
// photo there is only one picture of. A sidecar of the whole photo stays with what is left.
TEST(Photos, CanBeTakenByPart) {
    PhotoFixture f;
    f.writeBytes(f.path(QStringLiteral("r.ARW")), 10);
    f.context.refresh();
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    f.context.selectAll();
    const QStringList all = f.context.selectedPaths();
    const auto part = [&](bool raw, bool onlyFromPairs) {
        QStringList names;
        for (const QString& path : f.context.photoPart(all, raw, onlyFromPairs)) {
            names << QFileInfo(path).fileName();
        }
        return names.join(u' ').toStdString();
    };
    EXPECT_TRUE(f.context.hasRawAndJpeg(all));
    EXPECT_FALSE(f.context.hasRawAndJpeg({f.path(QStringLiteral("a.jpg")), f.path(QStringLiteral("r.ARW"))}));
    EXPECT_EQ(part(true, true), "p.RW2 p.RW2.pp3");
    EXPECT_EQ(part(true, false), "p.RW2 p.RW2.pp3 r.ARW");
    EXPECT_EQ(part(false, true), "p.JPG");
    EXPECT_EQ(part(false, false), "a.jpg p.JPG");
}

// Apart, each is listed and acted on alone; photo.xmp goes with the RAW, for which editors write it.
TEST(Photos, RawAndJpegCanBeListedApart) {
    PhotoFixture f;
    f.context.setJoinRawAndJpeg(false);
    ASSERT_TRUE(waitUntil([&] { return f.context.fileCount() == 3; }));
    EXPECT_EQ(f.photo(), QStringList{f.path(QStringLiteral("p.JPG"))});
    EXPECT_EQ(f.context.photoFiles({f.path(QStringLiteral("p.RW2"))}).size(), 3);
    f.context.setJoinRawAndJpeg(true);
    EXPECT_TRUE(waitUntil([&] { return f.photo().size() == 4; }));
}

// Through the window: the menus act on whole photos or the part asked for. A folder used before, in
// Copy To, once took the JPEG alone.
TEST(Photos, TheMenusTakeTheWholePhotoOrThePartAskedFor) {
    QTemporaryDir target;
    const auto write = [](const QString& path) {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("raw");
    };
    MainFixture f([&](const QTemporaryDir& dir) {
        writeJpeg(dir.filePath(QStringLiteral("p.JPG")));
        write(dir.filePath(QStringLiteral("p.RW2")));
        write(dir.filePath(QStringLiteral("p.xmp")));
    }, QString());
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 1 && f.context->selectedCount() == 1; }));
    QObject* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    EXPECT_TRUE(waitUntil([&] { return actions->property("pairTargets").toBool(); }));
    auto* badge = findNamed(f.window->contentItem(), QStringLiteral("thumbnailBadge"));
    ASSERT_NE(badge, nullptr);
    EXPECT_TRUE(badge->isVisible());

    QMetaObject::invokeMethod(actions, "transferTo", Q_ARG(QVariant, target.path()), Q_ARG(QVariant, false));
    ASSERT_TRUE(waitUntil([&] { return !f.context->busy() && PhotoFixture::listing(target) == QStringLiteral("p.JPG p.RW2 p.xmp"); }));

    QMetaObject::invokeMethod(actions, "deletePart", Q_ARG(QVariant, true));
    QObject* dialog = f.action(QStringLiteral("permanentDeleteDialog"));
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->property("opened").toBool(); }));
    EXPECT_EQ(dialog->property("paths").toStringList(), QStringList{f.dir.filePath(QStringLiteral("p.RW2"))});
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitUntil([&] { return !f.context->busy() && PhotoFixture::listing(f.dir) == QStringLiteral("p.JPG p.xmp"); }));
    EXPECT_TRUE(waitUntil([&] { return !actions->property("pairTargets").toBool(); }));
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'|').toStdString();
}

// Why: a JPEG brought from a file manager leaves its RAW where nobody looks for it again. Input:
// parts of the photo of four files. Truth: what is missing in the target, and nothing for a whole
// photo, for files the target has, or for a RAW that is listed as a photo of its own.
TEST(Photos, TellWhatAPartOfThemLeavesBehind) {
    PhotoFixture f;
    const auto rest = [&](const QStringList& names, bool join = true) {
        QStringList paths;
        for (const QString& name : names) {
            paths << f.path(name);
        }
        QStringList left;
        for (const QString& path : iv::restOfPhotos(paths, f.other.path(), join)) {
            left << QFileInfo(path).fileName();
        }
        left.sort();
        return left.join(u' ').toStdString();
    };
    const QString jpeg = QStringLiteral("p.JPG");
    EXPECT_EQ(rest({jpeg, QStringLiteral("a.jpg")}), "p.RW2 p.RW2.pp3 p.xmp");
    EXPECT_EQ(rest({QStringLiteral("p.xmp")}), "p.JPG p.RW2 p.RW2.pp3");
    EXPECT_EQ(rest(kPhoto.split(u' ')), "");
    EXPECT_EQ(rest({jpeg}, false), "");
    EXPECT_EQ(rest({QStringLiteral("notes.txt")}), "");
    f.writeBytes(f.otherPath(QStringLiteral("p.RW2")), 20);
    EXPECT_EQ(rest({jpeg}), "p.RW2.pp3 p.xmp");
}

// The same through the window: pasted from elsewhere it is told, after JPEG Only it is not, as that
// was asked for.
TEST(Photos, ANoticeTellsWhatAPasteLeftBehind) {
    PhotoFixture source;
    MainFixture f(1);
    ASSERT_NE(f.window, nullptr);
    iv::FileClipboard clipboard;
    auto* notice = findNamed(f.window->contentItem(), QStringLiteral("fileNotice"));
    QObject* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(notice, nullptr);
    ASSERT_NE(actions, nullptr);
    const QString jpeg = source.path(QStringLiteral("p.JPG"));
    const QString pasted = f.dir.filePath(QStringLiteral("p.JPG"));

    clipboard.copyPart({jpeg});
    EXPECT_TRUE(clipboard.isChosenPart());
    QMetaObject::invokeMethod(actions, "paste");
    ASSERT_TRUE(waitUntil([&] { return QFile::exists(pasted) && !f.context->busy(); }));
    QCoreApplication::processEvents();
    EXPECT_FALSE(notice->isVisible());

    // Its thumbnail is made first: Windows removes no file being read, and one gone before it is
    // read is warned of.
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 2; }));
    finishLoadingImages(f.window);
    ASSERT_TRUE(waitUntil([&] { return QFile::remove(pasted); }));
    clipboard.copyFiles({jpeg});
    QMetaObject::invokeMethod(actions, "paste");
    EXPECT_TRUE(waitUntil([&] { return notice->isVisible(); }));
    EXPECT_TRUE(notice->property("text").toString().startsWith(QStringLiteral("3 files"))) << notice->property("text").toString().toStdString();
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'|').toStdString();
}

// With the RAW there too, a copied photo is no longer a single file, and would not paste into a
// document as a picture.
TEST(Clipboard, AWholePhotoIsThereAsItsPictureToo) {
    PhotoFixture f;
    iv::FileClipboard clipboard;
    const QStringList photo = f.photo();
    clipboard.copyFiles(photo, f.path(QStringLiteral("p.JPG")));
    EXPECT_TRUE(waitUntil([] { return QGuiApplication::clipboard()->mimeData()->hasImage(); }));
    EXPECT_EQ(clipboard.files(), photo);
}

TEST(Clipboard, FilesReachTheClipboardAndASingleOneAlsoAsAnImage) {
    FileOpsFixture f(2);
    iv::FileClipboard clipboard;
    const QStringList both{f.path(QStringLiteral("a.jpg")), f.path(QStringLiteral("b.jpg"))};
    clipboard.copyFiles(both);
    EXPECT_EQ(clipboard.files(), both);
    EXPECT_FALSE(QGuiApplication::clipboard()->mimeData()->hasImage());

    clipboard.copyFiles({both[0]});
    EXPECT_EQ(clipboard.files(), QStringList{both[0]});
    EXPECT_TRUE(waitUntil([] { return QGuiApplication::clipboard()->mimeData()->hasImage(); }));
    EXPECT_EQ(clipboard.files(), QStringList{both[0]}) << "the image adds to the files";
    EXPECT_EQ(QGuiApplication::clipboard()->image().width(), 64);
    EXPECT_TRUE(clipboard.canPaste());
}

// Why: not every program pastes alpha, and one that ignores it would show the colours stored
// under it. Input: a copied PNG that is clear all over, with blue stored. Truth: mid gray.
TEST(Clipboard, ATransparentPictureIsPutThereOnMidGray) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("clear.png"));
    QImage picture(32, 32, QImage::Format_ARGB32);
    picture.fill(QColor(0, 0, 255, 0));
    ASSERT_TRUE(picture.save(path));
    iv::FileClipboard clipboard;
    clipboard.copyFiles({path});
    ASSERT_TRUE(waitUntil([] { return QGuiApplication::clipboard()->mimeData()->hasImage(); }));
    EXPECT_EQ(QGuiApplication::clipboard()->image().pixelColor(16, 16), QColor(128, 128, 128));
}

TEST(Clipboard, ALateImageDoesNotOverwriteANewerCopy) {
    FileOpsFixture f(1);
    iv::FileClipboard clipboard;
    clipboard.copyFiles({f.path(QStringLiteral("a.jpg"))});
    QGuiApplication::clipboard()->setText(QStringLiteral("newer"));
    waitUntil([] { return false; }, 300);
    EXPECT_EQ(QGuiApplication::clipboard()->text(), QStringLiteral("newer"));
    EXPECT_FALSE(clipboard.canPaste());
}

// Why: whether Paste is offered is kept rather than asked of the system clipboard at every
// read, which is a round trip to the program that owns it, and was taken while the window was
// being made. Input: an image already on the clipboard when the object is made, then text and
// an image put there by others. The truth is canPaste, and changed told each time: false
// until the first look after start, then following the clipboard.
TEST(Clipboard, WhatCanBePastedIsKeptFromTheClipboardsLastChange) {
    QGuiApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
    iv::FileClipboard clipboard;
    int told = 0;
    QObject::connect(&clipboard, &iv::FileClipboard::changed, [&] { ++told; });
    EXPECT_FALSE(clipboard.canPaste()) << "not looked at while the window is being made";
    ASSERT_TRUE(waitUntil([&] { return clipboard.canPaste(); }));
    EXPECT_EQ(told, 1);

    QGuiApplication::clipboard()->setText(QStringLiteral("words"));
    EXPECT_FALSE(clipboard.canPaste());
    QGuiApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
    EXPECT_TRUE(clipboard.canPaste());
    EXPECT_EQ(told, 3);
}

TEST(Clipboard, FullPathsAreText) {
    FileOpsFixture f(1);
    iv::FileClipboard clipboard;
    clipboard.copyPaths({f.path(QStringLiteral("a.jpg"))});
    EXPECT_EQ(QGuiApplication::clipboard()->text(), QDir::toNativeSeparators(f.path(QStringLiteral("a.jpg"))));
}

TEST(Clipboard, PastedImageBecomesATimeNamedPngAndIsSelected) {
    FileOpsFixture f(1);
    iv::FileClipboard clipboard;
    QImage image(20, 10, QImage::Format_ARGB32);
    image.fill(qRgba(10, 200, 30, 128));
    QGuiApplication::clipboard()->setImage(image);
    ASSERT_TRUE(clipboard.canPaste());
    EXPECT_TRUE(clipboard.files().isEmpty());

    const QRegularExpression pattern(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}_\\d{6}\\.png$"));
    f.context.pasteImage();
    f.settle([&] { return f.context.fileCount() == 2; });
    const QString name = f.context.currentName();
    EXPECT_TRUE(pattern.match(name).hasMatch()) << name.toStdString();
    EXPECT_EQ(f.context.selectedCount(), 1);
    const QImage saved(f.path(name));
    EXPECT_EQ(saved.size(), image.size());
    EXPECT_EQ(saved.pixelColor(3, 3).alpha(), 128) << "transparency survives";
}

TEST(Clipboard, TwoImagesInTheSameSecondBothGetFiles) {
    QTemporaryDir dir;
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QDateTime when(QDate(2026, 12, 24), QTime(12, 59, 59));
    const auto first = iv::saveNewImage(image, dir.path(), when);
    const auto second = iv::saveNewImage(image, dir.path(), when);
    ASSERT_EQ(first.created.size(), 1);
    ASSERT_EQ(second.created.size(), 1);
    EXPECT_EQ(QFileInfo(first.created[0]).fileName(), QStringLiteral("2026-12-24_125959.png"));
    EXPECT_EQ(QFileInfo(second.created[0]).fileName(), QStringLiteral("2026-12-24_125959_1.png"));
}

TEST(Drop, FilesFromAnotherApplicationGoIntoTheFolderShown) {
    MainFixture f(2);
    ASSERT_NE(f.window, nullptr);
    QTemporaryDir other;
    const QString first = other.filePath(QStringLiteral("first.jpg"));
    const QString second = other.filePath(QStringLiteral("second.jpg"));
    writeJpeg(first);
    writeJpeg(second);
    auto* grid = qobject_cast<QQuickItem*>(f.find(QStringLiteral("thumbnailGrid")));
    const QPointF overGrid = grid->mapToScene(QPointF(grid->width() / 2, grid->height() / 2));

    EXPECT_TRUE(dropFiles(f.window, overGrid, {first}));
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(f.dir.filePath(QStringLiteral("first.jpg"))); }));
    EXPECT_TRUE(QFile::exists(first)) << "copied";
    EXPECT_FALSE(f.window->property("viewing").toBool()) << "and not opened";
    ASSERT_TRUE(waitUntil([&] { return !f.context->busy(); }));  // a drop while copying is refused
    EXPECT_TRUE(dropFiles(f.window, overGrid, {second}, Qt::ShiftModifier));
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(f.dir.filePath(QStringLiteral("second.jpg"))) && !QFile::exists(second); }))
        << "moved with Shift";
    EXPECT_TRUE(waitUntil([&] { return f.context->fileCount() == 4; }));
    EXPECT_FALSE(dropFiles(f.window, overGrid, {f.dir.filePath(QStringLiteral("a.jpg"))})) << "not where they are already";
}

TEST(Drop, AFolderOpensAndAFileOpensInTheLargeView) {
    MainFixture f(2);
    ASSERT_NE(f.window, nullptr);
    QTemporaryDir other;
    const QString file = other.filePath(QStringLiteral("dropped.jpg"));
    writeJpeg(file);
    const QPointF middle(f.window->width() / 2, f.window->height() / 2);

    EXPECT_TRUE(dropFiles(f.window, middle, {other.path()}));
    EXPECT_TRUE(waitUntil([&] { return f.context->directory() == other.path() && f.context->fileCount() == 1; }))
        << "a folder opens in the browser";
    f.context->openPath(f.dir.filePath(QStringLiteral("a.jpg")));
    f.window->setProperty("viewing", true);
    EXPECT_TRUE(dropFiles(f.window, middle, {file}));
    EXPECT_TRUE(f.window->property("viewing").toBool());
    EXPECT_EQ(f.context->currentPath(), file) << "a file dropped on the large view opens";
    EXPECT_FALSE(QFile::exists(f.dir.filePath(QStringLiteral("dropped.jpg")))) << "nothing is copied";
}

TEST(Drop, FilesOnAFolderOfTheTreeAreCopiedOrWithShiftMoved) {
    MainFixture f(1, {QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    const QString sub = f.dir.filePath(QStringLiteral("sub"));
    QTemporaryDir other;
    const QString first = other.filePath(QStringLiteral("first.jpg"));
    const QString second = other.filePath(QStringLiteral("second.jpg"));
    writeJpeg(first);
    writeJpeg(second);
    ASSERT_FALSE(treeRowCentre(f, sub).isNull());

    EXPECT_TRUE(dropFiles(f.window, treeRowCentre(f, sub), {first}));
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(sub + QStringLiteral("/first.jpg")); }));
    EXPECT_TRUE(QFile::exists(first)) << "copied";
    EXPECT_EQ(f.context->directory(), f.dir.path()) << "the folder shown stays";
    ASSERT_TRUE(waitUntil([&] { return !f.context->busy(); }));

    EXPECT_TRUE(dropFiles(f.window, treeRowCentre(f, sub), {second}, Qt::ShiftModifier));
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(sub + QStringLiteral("/second.jpg")) && !QFile::exists(second); }))
        << "moved with Shift";
}

TEST(Drop, NotOnTheFolderTheFilesAreAlreadyIn) {
    MainFixture f(1, {QStringLiteral("sub")});
    ASSERT_NE(f.window, nullptr);
    const QString sub = f.dir.filePath(QStringLiteral("sub"));
    const QString file = f.dir.filePath(QStringLiteral("a.jpg"));
    ASSERT_FALSE(treeRowCentre(f, sub).isNull());
    EXPECT_FALSE(dropFiles(f.window, treeRowCentre(f, f.dir.path()), {file})) << "the folder it is in";
    EXPECT_FALSE(dropFiles(f.window, treeRowCentre(f, sub), {f.dir.path()})) << "a folder into its own subfolder";
    EXPECT_TRUE(dropFiles(f.window, treeRowCentre(f, sub), {file}, Qt::ControlModifier)) << "but elsewhere";
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(sub + QStringLiteral("/a.jpg")); }));
    waitUntil([] { return false; }, 200);
    EXPECT_FALSE(f.find(QStringLiteral("conflictDialog")) && f.find(QStringLiteral("conflictDialog"))->property("visible").toBool());
    EXPECT_EQ(QDir(sub).entryList(QDir::NoDotAndDotDot | QDir::AllEntries), QStringList{QStringLiteral("a.jpg")});
}

TEST(Clipboard, CutFilesAreMarkedForFileManagersAndMovedWhenPastedHere) {
    MainFixture f(1, {QStringLiteral("sub")});
    iv::FileClipboard clipboard;
    ASSERT_NE(f.window, nullptr);
    const QString file = f.dir.filePath(QStringLiteral("a.jpg"));
    const QString sub = f.dir.filePath(QStringLiteral("sub"));
    f.context->setCurrentIndex(0);
    QTest::keyClick(f.window, Qt::Key_X, Qt::ControlModifier);
    const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
    ASSERT_NE(mime, nullptr);
    EXPECT_EQ(mime->urls(), QList<QUrl>{QUrl::fromLocalFile(file)});
    EXPECT_EQ(mime->data(QStringLiteral("application/x-kde-cutselection")), QByteArray("1"));
    EXPECT_TRUE(mime->data(QStringLiteral("x-special/gnome-copied-files")).startsWith("cut\n"));
    EXPECT_FALSE(mime->hasImage()) << "a cut file is not offered as a picture";
    EXPECT_TRUE(clipboard.isCut());
    EXPECT_TRUE(QFile::exists(file)) << "nothing moves until it is pasted";

    f.context->openPath(sub);
    ASSERT_TRUE(waitUntil([&] { return f.context->directory() == sub; }));
    QTest::keyClick(f.window, Qt::Key_V, Qt::ControlModifier);
    EXPECT_TRUE(waitUntil([&] { return QFile::exists(sub + QStringLiteral("/a.jpg")) && !QFile::exists(file); })) << "moved";
    EXPECT_TRUE(clipboard.files().isEmpty()) << "and gone from the clipboard";

    clipboard.copyFiles({sub + QStringLiteral("/a.jpg")});
    EXPECT_FALSE(clipboard.isCut()) << "a copy is not a cut";
}

// Why: the zone fields suggest what they accept, which is what Qt knows, found by the country
// too, as there is no Europe/Germany. Input: Qt's zones on this machine, which differ: Windows
// lists cities and UTC+01:00, Linux also CET. Truth: every name is a zone Qt reads; a city has
// its country, a name without an area none; no Etc/GMT+1, whose sign is the opposite of what it
// looks like.
TEST(MetadataEdit, TheZoneFieldsSuggestQtsZonesWithTheirCountry) {
    const QList<iv::ZoneChoice> choices = iv::timeZoneChoices();
    ASSERT_GT(choices.size(), 300);
    QHash<QString, QString> labels;
    for (const iv::ZoneChoice& choice : choices) {
        EXPECT_FALSE(choice.name.startsWith(QStringLiteral("Etc/"))) << choice.name.toStdString();
        EXPECT_TRUE(QTimeZone(choice.name.toUtf8()).isValid()) << choice.name.toStdString();
        if (!choice.name.contains(u'/')) {
            EXPECT_EQ(choice.label, choice.name) << "CET is not Belgium's alone";
        }
        labels.insert(choice.name, choice.label);
    }
    EXPECT_EQ(labels.value(QStringLiteral("Europe/Berlin")), QStringLiteral("Europe/Berlin — Germany"));
    EXPECT_EQ(labels.value(QStringLiteral("America/Los_Angeles")), QStringLiteral("America/Los_Angeles — United States"));
}

// Why: an old camera writes no offset and most likely kept local time, so with the camera's zone
// left blank a conversion takes the computer's zone, as the field's hint says; a zone typed or
// an offset in the file comes first. Input: rows read from files, with and without an offset.
// Truth: the times Qt gives for the same instant, worked out here with the zone expected.
TEST(MetadataEdit, ABlankCameraZoneUsesTheFilesOffsetOrElseLocalTime) {
    const QDateTime clock(QDate(2017, 4, 29), QTime(0, 59));
    const auto expected = [&](const QTimeZone& camera) {
        return QDateTime(clock.date(), clock.time(), camera).toTimeZone(QTimeZone("America/New_York"))
            .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")).toStdString();
    };
    QList<iv::MetadataRow> rows(2);
    rows[0].original = {"2017-04-29 00:59:00", ""};
    rows[1].original = {"2017-04-29 00:59:00", "+09:00"};
    iv::MetadataOptions options{iv::MetadataCommand::ChangeZone};
    options.targetZone = QStringLiteral("America/New_York");

    iv::proposeMetadata(rows, options);
    EXPECT_TRUE(rows[0].problem.isEmpty()) << rows[0].problem.toStdString();
    EXPECT_EQ(rows[0].proposed.dateTime, expected(QTimeZone::systemTimeZone())) << "no offset: local time";
    EXPECT_EQ(rows[1].proposed.dateTime, expected(QTimeZone::fromSecondsAheadOfUtc(9 * 3600))) << "the file's offset";
    EXPECT_EQ(rows[1].proposed.dateTime, "2017-04-28 11:59:00");

    options.sourceZone = QStringLiteral("Asia/Tokyo");
    iv::proposeMetadata(rows, options);
    EXPECT_EQ(rows[0].proposed.dateTime, "2017-04-28 11:59:00") << "a zone typed comes first";
    EXPECT_EQ(rows[0].proposed.offset, "-04:00");

    // Add Location the same: the photo without an offset falls on a track laid a minute around
    // its moment in local time.
    const double local = static_cast<double>(QDateTime(clock.date(), clock.time(), QTimeZone::systemTimeZone()).toSecsSinceEpoch());
    iv::MetadataOptions location{iv::MetadataCommand::SetLocation};
    location.track = std::make_shared<const iv::GpsTrack>(std::vector<iv::TrackPoint>{
        {local - 30, 10, 20}, {local + 30, 10.002, 20}});
    QList<iv::MetadataRow> photo(1);
    photo[0].original = {"2017-04-29 00:59:00", ""};
    iv::proposeMetadata(photo, location);
    EXPECT_TRUE(photo[0].problem.isEmpty()) << photo[0].problem.toStdString();
    ASSERT_TRUE(photo[0].position.has_value()) << "placed by local time";
    EXPECT_NEAR(photo[0].position->latitude, 10.001, 1e-6);
}

// Why: the dialog's own zone field suggests as it is typed, and Enter puts the zone's name in it,
// which the preview then uses. Input: Change Time Zone on a photo; "los ang" typed into Target.
// Truth: the field holds America/Los_Angeles.
TEST(MetadataEdit, TypingAZoneSuggestsItAndEnterTakesItsName) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(true);
        writeJpeg(dir.filePath(QStringLiteral("camera.jpg")), options);
    }, QStringLiteral("camera.jpg"));
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !f.context->currentPath().isEmpty(); }));
    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::ChangeTimeZone))));
    auto* dialog = qobject_cast<QQuickWindow*>(f.action(QStringLiteral("metadataDialog")));
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->isExposed(); }));
    auto* target = qobject_cast<QQuickItem*>(f.action(QStringLiteral("metadataTargetZone")));
    ASSERT_NE(target, nullptr);
    dialog->requestActivate();
    target->forceActiveFocus();
    ASSERT_TRUE(waitUntil([&] { return target->hasActiveFocus(); }));
    for (const char c : std::string_view("los ang")) {
        QTest::keyClick(dialog, c);
    }
    QTest::keyClick(dialog, Qt::Key_Return);
    EXPECT_EQ(target->property("text").toString(), QStringLiteral("America/Los_Angeles"));
}

// Resize the actual Edit dialog and check that its file preview grows with it.
// A generated JPEG without an EXIF offset exercises the source override and the
// proposed instant, which must survive the confirmation for unsaved image edits.
TEST(MetadataEdit, MenuPreviewsAndAppliesTimeZoneConversion) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(true);
        writeJpeg(dir.filePath(QStringLiteral("camera.jpg")), options);
    }, QStringLiteral("camera.jpg"));
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !f.context->currentPath().isEmpty(); }));
    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    auto* rotate = f.find(QStringLiteral("rotateClockwiseAction"));
    ASSERT_NE(rotate, nullptr);
    ASSERT_TRUE(waitUntil([&] { return rotate->property("enabled").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(rotate, "trigger"));
    ASSERT_TRUE(waitUntil([&] { return f.window->property("edited").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::ChangeTimeZone))));
    auto* dialog = qobject_cast<QQuickWindow*>(f.action(QStringLiteral("metadataDialog")));
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->isExposed(); }));
    EXPECT_EQ(dialog->transientParent(), f.window);
    EXPECT_EQ(dialog->modality(), Qt::WindowModal);
    // A medium window the first time: wider than the old in-window dialog, far from the screen.
    EXPECT_EQ(dialog->width(), std::min(520, dialog->screen()->availableGeometry().width()));
    auto* preview = qobject_cast<QQuickItem*>(f.action(QStringLiteral("metadataPreviewRows")));
    ASSERT_NE(preview, nullptr);
    ASSERT_TRUE(waitUntil([&] { return preview->width() > 0 && preview->height() > 0; }));
    const auto previewSize = preview->size();
    dialog->resize(dialog->width() - 120, dialog->height() + 100);
    EXPECT_TRUE(waitUntil([&] { return preview->width() < previewSize.width() && preview->height() > previewSize.height(); }));
    auto* source = f.action(QStringLiteral("metadataSourceZone"));
    auto* target = f.action(QStringLiteral("metadataTargetZone"));
    auto* apply = f.action(QStringLiteral("metadataApplyButton"));
    ASSERT_NE(source, nullptr);
    ASSERT_NE(target, nullptr);
    ASSERT_NE(apply, nullptr);
    EXPECT_EQ(f.action(QStringLiteral("metadataPreviewButton")), nullptr) << "the preview follows the settings";
    // Before a target is typed, the file and its time show, and there is nothing to apply.
    ASSERT_TRUE(waitUntil([&] { return dialog->property("rows").toList().size() == 1; }));
    EXPECT_FALSE(apply->property("enabled").toBool());
    // Typing, as a person would: the preview follows shortly after the last change.
    source->setProperty("text", QStringLiteral("-04:00"));
    ASSERT_TRUE(QMetaObject::invokeMethod(source, "textEdited"));
    target->setProperty("text", QStringLiteral("Europe/Prague"));
    ASSERT_TRUE(QMetaObject::invokeMethod(target, "textEdited"));
    ASSERT_TRUE(waitUntil([&] { return apply->property("enabled").toBool(); }));
    const auto rows = dialog->property("rows").toList();
    ASSERT_EQ(rows.size(), 1);
    EXPECT_EQ(rows.front().toMap().value(QStringLiteral("original")).toString(), QStringLiteral("2024-05-01 12:30:00"));
    EXPECT_EQ(rows.front().toMap().value(QStringLiteral("proposed")).toString(), QStringLiteral("2024-05-01 18:30:00 +02:00"));
    QSignalSpy edited(f.context, &BrowseContext::filesEdited);
    ASSERT_TRUE(QMetaObject::invokeMethod(apply, "clicked"));
    auto* unsaved = f.find(QStringLiteral("unsavedDialog"));
    ASSERT_NE(unsaved, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !dialog->isVisible() && unsaved->property("opened").toBool(); }));
    EXPECT_EQ(edited.count(), 0);
    ASSERT_TRUE(QMetaObject::invokeMethod(unsaved, "discarded"));
    ASSERT_TRUE(waitUntil([&] { return edited.count() == 1; }));
    const auto bytes = iv::readFile(QFileInfo(f.context->currentPath()).filesystemFilePath());
    ASSERT_TRUE(bytes) << bytes.error();
    const auto date = iv::readCaptureTime(*bytes);
    ASSERT_TRUE(date) << date.error();
    EXPECT_EQ(*date, (iv::CaptureTime{"2024-05-01 18:30:00", "+02:00"}));
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// The files are read once, as the dialog opens. A new correction is worked out from the
// times read, at once, with no file job; deleting the file afterwards proves it is not read
// again. The times stay readable on separate lines.
TEST(MetadataEdit, ChangingASettingDoesNotReadTheFilesAgain) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(true);
        writeJpeg(dir.filePath(QStringLiteral("camera.jpg")), options);
    }, QStringLiteral("camera.jpg"));
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !f.context->currentPath().isEmpty(); }));
    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::FixTimeDrift))));
    auto* dialog = f.action(QStringLiteral("metadataDialog"));
    auto* correction = f.action(QStringLiteral("metadataDriftSeconds"));
    auto* apply = f.action(QStringLiteral("metadataApplyButton"));
    auto* preview = f.action(QStringLiteral("metadataPreviewRows"));
    ASSERT_NE(dialog, nullptr);
    ASSERT_NE(correction, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(preview, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->property("rows").toList().size() == 1; }));
    ASSERT_TRUE(correction->setProperty("value", 30));
    ASSERT_TRUE(QMetaObject::invokeMethod(correction, "valueModified"));
    ASSERT_TRUE(waitUntil([&] { return apply->property("enabled").toBool(); }));

    QQuickItem* row = nullptr;
    ASSERT_TRUE(QMetaObject::invokeMethod(preview, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, 0)));
    ASSERT_NE(row, nullptr);
    // The two times sit in one column, whatever the length of their labels.
    auto* original = row->findChild<QQuickItem*>(QStringLiteral("metadataOriginalTime"));
    auto* proposed = row->findChild<QQuickItem*>(QStringLiteral("metadataProposedTime"));
    ASSERT_NE(original, nullptr);
    ASSERT_NE(proposed, nullptr);
    EXPECT_EQ(original->property("text").toString(), QStringLiteral("2024-05-01 12:30:00"));
    EXPECT_EQ(proposed->property("text").toString(), QStringLiteral("2024-05-01 12:30:30"));
    EXPECT_EQ(original->mapToScene({0, 0}).x(), proposed->mapToScene({0, 0}).x());
    EXPECT_LT(original->mapToScene({0, 0}).y(), proposed->mapToScene({0, 0}).y());

    ASSERT_TRUE(QFile::remove(f.context->currentPath()));
    QSignalSpy jobs(f.context, &BrowseContext::jobChanged);
    ASSERT_TRUE(correction->setProperty("value", 60));
    ASSERT_TRUE(QMetaObject::invokeMethod(correction, "valueModified"));
    EXPECT_EQ(jobs.count(), 0);
    EXPECT_FALSE(f.context->busy());
    EXPECT_TRUE(apply->property("enabled").toBool());
    EXPECT_EQ(dialog->property("rows").toList().front().toMap().value(QStringLiteral("proposed")).toString(),
              QStringLiteral("2024-05-01 12:31:00"));
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// The dialog reads only what it shows; whether each file can be changed is found by Apply.
// Of two files, one has an image attached after its end, which the editor refuses. Apply
// changes the other, names the refused one, and selects it alone, so that trying again
// cannot apply the drift correction to the first file twice.
TEST(MetadataEdit, ApplyReportsAndSelectsTheFilesItCouldNotChange) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(true);
        writeJpeg(dir.filePath(QStringLiteral("a.jpg")), options);
        const auto path = dir.filePath(QStringLiteral("b.jpg"));
        writeJpeg(path, options);
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        const auto image = file.readAll();
        file.write(image);  // a second image after the first, as a camera's preview would be
    }, QString());
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 2; }));
    f.context->clickFile(0);
    f.context->clickFile(1, Qt::ControlModifier);
    ASSERT_EQ(f.context->selectedCount(), 2);
    const auto paths = f.context->selectedPaths();
    const auto refused = iv::readFile(QFileInfo(paths.at(1)).filesystemFilePath());
    ASSERT_TRUE(refused);

    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::FixTimeDrift))));
    auto* dialog = f.action(QStringLiteral("metadataDialog"));
    auto* correction = f.action(QStringLiteral("metadataDriftSeconds"));
    auto* apply = f.action(QStringLiteral("metadataApplyButton"));
    ASSERT_NE(dialog, nullptr);
    ASSERT_NE(correction, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->property("rows").toList().size() == 2; }));
    ASSERT_TRUE(correction->setProperty("value", 30));
    ASSERT_TRUE(QMetaObject::invokeMethod(correction, "valueModified"));
    ASSERT_TRUE(apply->property("enabled").toBool());

    QSignalSpy finished(f.context, &BrowseContext::operationFinished);
    ASSERT_TRUE(QMetaObject::invokeMethod(apply, "clicked"));
    ASSERT_TRUE(waitUntil([&] { return finished.count() == 1; }));
    const auto problems = finished.front().at(0).toStringList();
    ASSERT_FALSE(problems.isEmpty());
    EXPECT_TRUE(problems.front().startsWith(QStringLiteral("b.jpg: "))) << problems.front().toStdString();
    EXPECT_TRUE(problems.back().contains(QStringLiteral("selected"))) << problems.back().toStdString();

    const auto changed = iv::readFile(QFileInfo(paths.at(0)).filesystemFilePath());
    ASSERT_TRUE(changed);
    EXPECT_EQ(iv::readCaptureTime(*changed)->dateTime, "2024-05-01 12:30:30");
    EXPECT_EQ(iv::readFile(QFileInfo(paths.at(1)).filesystemFilePath()), refused);
    ASSERT_TRUE(waitUntil([&] { return f.context->selectedPaths() == QStringList{paths.at(1)}; }))
        << f.context->selectedPaths().join(u' ').toStdString();
}

// Alias prefixes and both XMP syntaxes occur in real files. Removing the EXIF and XMP
// locations must preserve a neighboring XMP property while leaving no GPS fields.
TEST(MetadataEdit, RemovesGpsFromExifAndXmpByNamespace) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(false);
        options.xmp = R"(<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:g="http://ns.adobe.com/exif/1.0/" xmlns:xmp="http://ns.adobe.com/xap/1.0/" g:GPSLatitude="49,12N" xmp:Rating="4"><g:GPSLongitude>16,36E</g:GPSLongitude></rdf:Description></rdf:RDF>)";
        writeJpeg(dir.filePath(QStringLiteral("gps.jpg")), options);
    }, QStringLiteral("gps.jpg"));
    ASSERT_NE(f.context, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !f.context->currentPath().isEmpty(); }));
    const QString path = f.context->currentPath();
    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    auto* apply = f.action(QStringLiteral("metadataApplyButton"));
    auto* checking = f.action(QStringLiteral("metadataChecking"));
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(checking, nullptr);
    QSignalSpy edited(f.context, &BrowseContext::filesEdited);
    // Another file job is running as the dialog opens. Its check waits for that job, and
    // says so, instead of being dropped and leaving Apply disabled for good.
    f.context->previewMetadataEdit({path}, 0, BrowseContext::RemoveMetadata, {});
    ASSERT_TRUE(f.context->busy());
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::RemoveGeolocation))));
    EXPECT_TRUE(checking->property("visible").toBool());
    EXPECT_TRUE(checking->property("text").toString().startsWith(QStringLiteral("Waiting")));
    ASSERT_TRUE(waitUntil([&] { return apply->property("enabled").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(apply, "clicked"));
    ASSERT_TRUE(waitUntil([&] { return edited.count() == 1; }));
    const auto bytes = iv::readFile(QFileInfo(path).filesystemFilePath());
    ASSERT_TRUE(bytes) << bytes.error();
    const auto decoded = iv::test::decodeJpeg(*bytes);
    EXPECT_FALSE(iv::parseExif(decoded.exif).latitude.has_value());
    EXPECT_EQ(decoded.xmp.find("GPS"), std::string::npos);
    EXPECT_NE(decoded.xmp.find("Rating=\"4\""), std::string::npos);
    QXmlStreamReader xmp(QByteArray::fromStdString(decoded.xmp));
    while (!xmp.atEnd()) {
        xmp.readNext();
    }
    EXPECT_FALSE(xmp.hasError()) << xmp.errorString().toStdString();
}

// One correction, in camera-clock seconds, moves every file alike. A simulated external
// replacement after the preview must fail instead of applying the correction to another file.
TEST(MetadataEdit, CorrectsDriftAndRejectsAFileChangedAfterPreview) {
    QTemporaryDir folder;
    const auto first = folder.filePath(QStringLiteral("first.jpg"));
    const auto middle = folder.filePath(QStringLiteral("middle.jpg"));
    const auto last = folder.filePath(QStringLiteral("last.jpg"));
    for (const auto& [path, time] : {std::pair{first, "2026-11-27 10:00:00"},
                                    std::pair{middle, "2026-11-27 10:05:00"},
                                    std::pair{last, "2026-11-27 10:10:00"}}) {
        auto bytes = iv::test::encodeJpeg(JpegOptions{});
        ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {time, "+01:00"}, {}}), true);
        ASSERT_TRUE(iv::writeFileSafely(QFileInfo(path).filesystemFilePath(), bytes, false));
    }
    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    QSignalSpy done(&context, &BrowseContext::operationFinished);
    context.previewMetadataEdit({first, middle, last}, 0, BrowseContext::FixTimeDrift,
                                {{QStringLiteral("seconds"), -10}});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 1; }));
    const auto rows = preview.front().at(0).toList();
    ASSERT_EQ(rows.size(), 3);
    EXPECT_EQ(rows.at(0).toMap().value(QStringLiteral("proposed")).toString(), QStringLiteral("2026-11-27 09:59:50 +01:00"));
    EXPECT_EQ(rows.at(1).toMap().value(QStringLiteral("proposed")).toString(), QStringLiteral("2026-11-27 10:04:50 +01:00"));
    EXPECT_EQ(rows.at(2).toMap().value(QStringLiteral("proposed")).toString(), QStringLiteral("2026-11-27 10:09:50 +01:00"));
    writeJpeg(last, JpegOptions{.width = 82});
    const auto replaced = iv::readFile(QFileInfo(last).filesystemFilePath());
    ASSERT_TRUE(replaced);
    context.applyMetadataEdit();
    ASSERT_TRUE(waitUntil([&] { return done.count() == 2; }));
    const auto problems = done.back().at(0).toStringList();
    ASSERT_FALSE(problems.isEmpty());
    EXPECT_TRUE(problems.front().startsWith(QStringLiteral("last.jpg: "))) << problems.front().toStdString();
    EXPECT_EQ(iv::readFile(QFileInfo(last).filesystemFilePath()), replaced);
}

// Why: copied or edited photos carry the wrong date, which file managers and backups go by.
// Input: photos taken at 10:00:30 with an offset of +02:00 and with none, one whose file has that
// time already, and one with no EXIF; their files dated by now. The truth: the file's time is
// the photo's moment, by the offset, else by the computer's own zone, else by a zone typed; the
// bytes stay the same; what needs no change or has no time is left alone, also the cached
// thumbnail, found under the new time.
TEST(MetadataEdit, SetsTheFilesTimeToWhenThePhotoWasTaken) {
    QTemporaryDir folder;
    const auto file = [&](const char* name) { return folder.filePath(QString::fromLatin1(name)); };
    const QDateTime withOffset(QDate(2026, 7, 10), QTime(8, 0, 30), QTimeZone::UTC);
    const QDateTime local(QDate(2026, 7, 10), QTime(10, 0, 30), QTimeZone::systemTimeZone());
    for (const auto& [name, offset] : {std::pair{"offset.jpg", "+02:00"}, std::pair{"local.jpg", ""}, std::pair{"right.jpg", "+02:00"}}) {
        auto bytes = iv::test::encodeJpeg(JpegOptions{});
        ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {"2026-07-10 10:00:30", offset}, {}}), true);
        ASSERT_TRUE(iv::writeFileSafely(QFileInfo(file(name)).filesystemFilePath(), bytes, false));
    }
    writeJpeg(file("bare.jpg"));
    {
        QFile right(file("right.jpg"));
        ASSERT_TRUE(right.open(QIODevice::ReadWrite));
        ASSERT_TRUE(right.setFileTime(withOffset.addMSecs(900), QFileDevice::FileModificationTime));
    }
    const auto before = iv::readFile(QFileInfo(file("offset.jpg")).filesystemFilePath());
    const auto bareTime = QFileInfo(file("bare.jpg")).lastModified();
    iv::ThumbnailCache* cache = iv::ThumbnailProvider::diskCache();
    ASSERT_NE(cache, nullptr);
    const auto path = QFileInfo(file("offset.jpg")).filesystemFilePath();
    const auto key = [&] {
        return iv::ThumbnailCache::Key{iv::thumbnailCachePath(path), 64, "srgb",
                                       iv::thumbnailCacheTime(std::filesystem::last_write_time(path)), std::filesystem::file_size(path)};
    };
    ASSERT_TRUE(iv::makeCachedThumbnail(cache, path, 64, {}));
    ASSERT_TRUE(cache->find(key()).has_value());

    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    QSignalSpy done(&context, &BrowseContext::operationFinished);
    context.previewMetadataEdit({file("offset.jpg"), file("local.jpg"), file("right.jpg"), file("bare.jpg")}, 0, BrowseContext::SetFileTime, {});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 1; }));
    EXPECT_EQ(preview.front().at(1).toInt(), 2);
    const auto rows = preview.front().at(0).toList();
    ASSERT_EQ(rows.size(), 4);
    EXPECT_EQ(rows.at(1).toMap().value(QStringLiteral("proposed")).toString(), QStringLiteral("2026-07-10 10:00:30"));
    EXPECT_EQ(rows.at(2).toMap().value(QStringLiteral("status")).toString(), QStringLiteral("No change"));
    EXPECT_TRUE(rows.at(3).toMap().value(QStringLiteral("noApplicableMetadata")).toBool());
    context.applyMetadataEdit(true);
    ASSERT_TRUE(waitUntil([&] { return done.count() == 2; }));
    EXPECT_TRUE(done.back().at(0).toStringList().isEmpty());

    const auto off = [&](const char* name, const QDateTime& expected) {
        return std::abs(QFileInfo(file(name)).lastModified().msecsTo(expected));
    };
    EXPECT_LT(off("offset.jpg", withOffset), 2000);
    EXPECT_LT(off("local.jpg", local), 2000);
    EXPECT_LT(off("right.jpg", withOffset.addMSecs(900)), 2000);
    EXPECT_LT(off("bare.jpg", bareTime), 2000);
    EXPECT_EQ(iv::readFile(path), before);
    EXPECT_FALSE(QFileInfo::exists(file("offset.jpg_original"))) << "the content is the same, so nothing to keep";
    EXPECT_TRUE(cache->find(key()).has_value()) << "not made again";

    // The camera was left on Tokyo's time.
    context.previewMetadataEdit({file("local.jpg")}, 0, BrowseContext::SetFileTime, {{QStringLiteral("source"), QStringLiteral("+09:00")}});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 2; }));
    context.applyMetadataEdit();
    ASSERT_TRUE(waitUntil([&] { return done.count() == 4; }));
    EXPECT_LT(off("local.jpg", QDateTime(QDate(2026, 7, 10), QTime(1, 0, 30), QTimeZone::UTC)), 2000);
}

// Geotagging from a recording. A photo's moment is its camera time in its zone, corrected by
// the seconds the clock was off; the track's times are UTC. Inputs: a made-up GPX of two fixes
// a minute apart, and three photos: on the track, ten minutes before it, and one that has a
// position already, which is kept until Replace is ticked. The source of truth is the track
// itself: halfway in time is halfway in place and height. A planned route, without times, is
// reported and adds nothing.
TEST(MetadataEdit, PlacesPhotosOnAGpsTrack) {
    QTemporaryDir folder;
    const auto onTrack = folder.filePath(QStringLiteral("on-track.jpg"));
    const auto early = folder.filePath(QStringLiteral("early.jpg"));
    const auto located = folder.filePath(QStringLiteral("located.jpg"));
    for (const auto& [path, time] : {std::pair{onTrack, "2026-07-10 10:00:30"}, std::pair{early, "2026-07-10 09:50:00"},
                                    std::pair{located, "2026-07-10 10:01:00"}}) {
        auto bytes = iv::test::encodeJpeg(JpegOptions{});
        ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {time, "+02:00"}, {}}), true);
        if (path == located) {
            ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::SetLocation, {}, {}, {1, 2, {}}}), true);
        }
        ASSERT_TRUE(iv::writeFileSafely(QFileInfo(path).filesystemFilePath(), bytes, false));
    }
    const auto writeText = [&](const QString& name, const char* text) {
        QFile file(folder.filePath(name));
        EXPECT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(text);
        return file.fileName();
    };
    const auto recorded = writeText(QStringLiteral("walk.gpx"), R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" version="1.1">
  <trk><trkseg>
    <trkpt lat="49.0" lon="16.0"><ele>200</ele><time>2026-07-10T08:00:00Z</time></trkpt>
    <trkpt lat="49.001" lon="16.0"><ele>260</ele><time>2026-07-10T08:01:00Z</time></trkpt>
  </trkseg></trk></gpx>)");
    const auto planned = writeText(QStringLiteral("plan.gpx"), R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" version="1.1">
  <trk><trkseg><trkpt lat="49" lon="16"/></trkseg></trk></gpx>)");

    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    QSignalSpy track(&context, &BrowseContext::metadataTrackChanged);
    QSignalSpy done(&context, &BrowseContext::operationFinished);
    const auto status = [&](int row) { return preview.back().at(0).toList().at(row).toMap().value(QStringLiteral("status")).toString(); };
    const auto proposed = [&](int row) { return preview.back().at(0).toList().at(row).toMap().value(QStringLiteral("proposed")).toString(); };
    context.previewMetadataEdit({onTrack, early, located}, 0, BrowseContext::AddLocation, {});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 1; }));
    EXPECT_EQ(preview.back().at(1).toInt(), 0) << "nothing to place before a track is added";

    context.addMetadataTrack(planned);
    ASSERT_TRUE(waitUntil([&] { return track.count() == 1; }));
    EXPECT_TRUE(track.back().at(0).toString().isEmpty());
    EXPECT_TRUE(track.back().at(1).toString().contains(QStringLiteral("planned route"))) << track.back().at(1).toString().toStdString();

    context.addMetadataTrack(recorded);
    ASSERT_TRUE(waitUntil([&] { return track.count() == 2 && preview.count() == 2; }));
    EXPECT_TRUE(track.back().at(0).toString().startsWith(QStringLiteral("walk.gpx: 2 points, 2026-07-10 08:00 to 08:01 UTC")))
        << track.back().at(0).toString().toStdString();
    EXPECT_EQ(preview.back().at(1).toInt(), 1);
    EXPECT_EQ(proposed(0), QString::fromUtf8("49.00050\u00B0 N, 16.00000\u00B0 E, 230 m"));
    EXPECT_EQ(status(1), QStringLiteral("10 min before the track starts"));
    EXPECT_EQ(status(2), QStringLiteral("Has a location; kept"));

    // A clock ten minutes slow puts the early photo at the start, and the first past the end.
    context.updateMetadataPreview({{QStringLiteral("seconds"), 600}});
    ASSERT_EQ(preview.count(), 3);
    EXPECT_EQ(proposed(1), QString::fromUtf8("49.00000\u00B0 N, 16.00000\u00B0 E, 200 m"));
    EXPECT_TRUE(status(0).endsWith(QStringLiteral("after the track ends"))) << status(0).toStdString();
    // A zone typed in stands for the one in EXIF: at +03:00, every moment is an hour earlier.
    context.updateMetadataPreview({{QStringLiteral("source"), QStringLiteral("+03:00")}});
    EXPECT_EQ(status(0), QStringLiteral("1 h 0 min before the track starts"));

    context.updateMetadataPreview({{QStringLiteral("replace"), true}});
    EXPECT_EQ(preview.back().at(1).toInt(), 2);
    EXPECT_EQ(status(2), QStringLiteral("Ready; replaces its location"));
    const auto earlyBytes = iv::readFile(QFileInfo(early).filesystemFilePath());
    const auto jobsBefore = done.count();  // reading the files and the tracks were jobs too
    context.applyMetadataEdit();
    ASSERT_TRUE(waitUntil([&] { return done.count() == jobsBefore + 1; }));
    EXPECT_TRUE(done.back().at(0).toStringList().isEmpty()) << done.back().at(0).toStringList().join(u'\n').toStdString();
    const auto latitude = [](const QString& path) {
        const auto bytes = iv::readFile(QFileInfo(path).filesystemFilePath());
        return bytes ? iv::parseExif(iv::test::decodeJpeg(*bytes).exif).latitude : std::nullopt;
    };
    ASSERT_TRUE(latitude(onTrack));
    EXPECT_NEAR(*latitude(onTrack), 49.0005, 1e-7);
    ASSERT_TRUE(latitude(located));
    EXPECT_NEAR(*latitude(located), 49.001, 1e-7);
    EXPECT_EQ(iv::readFile(QFileInfo(early).filesystemFilePath()), earlyBytes) << "off the track, so untouched";
}

// The dialog's own settings reach the matching: the sample photo has a position already and
// no zone in EXIF, so it is placed only once Replace, off when the dialog opens, is ticked, and
// by the zone typed: off the track in one, on it in another. (Left blank, it would be local time,
// which differs by machine; ABlankCameraZoneUsesTheFilesOffsetOrElseLocalTime covers that.) The
// track added shows as a line of what it holds.
TEST(MetadataEdit, LocationDialogAsksForTheZoneAndKeepsPositionsByDefault) {
    MainFixture f([](const QTemporaryDir& dir) {
        JpegOptions options;
        options.exif = iv::test::exampleExifBlock(true);  // taken 2024-05-01 12:30:00, no zone
        writeJpeg(dir.filePath(QStringLiteral("camera.jpg")), options);
        QFile gpx(dir.filePath(QStringLiteral("walk.gpx")));
        ASSERT_TRUE(gpx.open(QIODevice::WriteOnly));
        gpx.write(R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" version="1.1"><trk><trkseg>
            <trkpt lat="10" lon="20"><time>2024-05-01T10:29:30Z</time></trkpt>
            <trkpt lat="10.002" lon="20"><time>2024-05-01T10:30:30Z</time></trkpt></trkseg></trk></gpx>)");
    }, QStringLiteral("camera.jpg"));
    ASSERT_NE(f.window, nullptr);
    ASSERT_TRUE(waitUntil([&] { return !f.context->currentPath().isEmpty(); }));
    auto* actions = f.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "showMetadata", Q_ARG(QVariant, QVariant(BrowseContext::AddLocation))));
    auto* dialog = qobject_cast<QQuickWindow*>(f.action(QStringLiteral("metadataDialog")));
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->isExposed() && dialog->property("rows").toList().size() == 1; }));
    auto* zone = f.action(QStringLiteral("metadataCameraZone"));
    auto* replace = f.action(QStringLiteral("metadataReplaceLocation"));
    auto* summary = f.action(QStringLiteral("metadataTrackSummary"));
    auto* apply = f.action(QStringLiteral("metadataApplyButton"));
    ASSERT_TRUE(zone && replace && summary && apply);
    EXPECT_TRUE(f.action(QStringLiteral("metadataAddTrack"))->property("visible").toBool());
    EXPECT_FALSE(replace->property("checked").toBool());
    EXPECT_FALSE(f.action(QStringLiteral("metadataSourceZone"))->property("visible").toBool());

    const auto status = [&] { return dialog->property("rows").toList().front().toMap().value(QStringLiteral("status")).toString(); };
    f.context->addMetadataTrack(QDir(f.dir.path()).filePath(QStringLiteral("walk.gpx")));
    ASSERT_TRUE(waitUntil([&] { return summary->property("text").toString().startsWith(QStringLiteral("walk.gpx: 2 points")); }));
    // Kept, whatever the zone; replaced, by the zone: 12:30 at +05:00 is 07:30 UTC, hours early.
    ASSERT_TRUE(waitUntil([&] { return status() == QStringLiteral("Has a location; kept"); })) << status().toStdString();
    zone->setProperty("text", QStringLiteral("+05:00"));
    ASSERT_TRUE(QMetaObject::invokeMethod(zone, "textEdited"));
    replace->setProperty("checked", true);
    ASSERT_TRUE(QMetaObject::invokeMethod(replace, "toggled"));
    ASSERT_TRUE(waitUntil([&] { return status().endsWith(QStringLiteral("before the track starts")); })) << status().toStdString();
    EXPECT_FALSE(apply->property("enabled").toBool());
    zone->setProperty("text", QStringLiteral("+02:00"));
    ASSERT_TRUE(QMetaObject::invokeMethod(zone, "textEdited"));
    ASSERT_TRUE(waitUntil([&] { return apply->property("enabled").toBool(); })) << status().toStdString();
    EXPECT_EQ(status(), QStringLiteral("Ready; replaces its location"));
    EXPECT_EQ(f.action(QStringLiteral("metadataMatchCount"))->property("text").toString(),
              QStringLiteral("1 of 1 photos fall on the track."));
    // Beside the list, the track's shape with the photo on it, and a scale.
    auto* drawing = qobject_cast<QQuickItem*>(f.action(QStringLiteral("metadataTrackView")));
    ASSERT_NE(drawing, nullptr);
    EXPECT_TRUE(drawing->isVisible() && drawing->width() > 0 && drawing->height() > 0);
    EXPECT_TRUE(drawing->property("track").isValid());
    // Each photo by its thumbnail, as in the browser, and the position opens in the maps.
    const auto row = dialog->property("rows").toList().front().toMap();
    EXPECT_TRUE(row.value(QStringLiteral("thumbnail")).toString().startsWith(QStringLiteral("image://thumbnails/")));
    EXPECT_EQ(row.value(QStringLiteral("link")).toString(), QString::fromStdString(iv::mapLink(10.001, 20)));
    QQuickItem* entry = nullptr;
    ASSERT_TRUE(QMetaObject::invokeMethod(f.action(QStringLiteral("metadataPreviewRows")), "itemAtIndex",
                                          Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, 0)));
    ASSERT_NE(entry, nullptr);
    auto* thumbnail = entry->findChild<QQuickItem*>(QStringLiteral("metadataThumbnail"));
    auto* mapLink = entry->findChild<QQuickItem*>(QStringLiteral("metadataMapLink"));
    ASSERT_TRUE(thumbnail && mapLink);
    EXPECT_TRUE(waitUntil([&] { return thumbnail->property("status").toInt() == 1; })) << "the thumbnail loads";
    EXPECT_TRUE(mapLink->isEnabled());
    EXPECT_FALSE(f.action(QStringLiteral("metadataTrackScale"))->property("text").toString().isEmpty());
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// With Keep originals on, an edit in place leaves the file as it was beside it, for both kinds
// of in-place edit: a metadata edit and a lossless rotation. Off, nothing is left. Truth: the
// bytes of photo.jpg_original against the file before the edit.
TEST(MetadataEdit, KeepsTheOriginalOfAFileChangedInPlace) {
    QTemporaryDir folder;
    const auto kept = folder.filePath(QStringLiteral("kept.jpg"));
    const auto plain = folder.filePath(QStringLiteral("plain.jpg"));
    for (const auto& path : {kept, plain}) {
        auto bytes = iv::test::encodeJpeg(JpegOptions{.width = 64, .height = 32});
        ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {"2026-11-27 10:00:00", "+01:00"}, {}}), true);
        ASSERT_TRUE(iv::writeFileSafely(QFileInfo(path).filesystemFilePath(), bytes, false));
    }
    const auto before = iv::readFile(QFileInfo(kept).filesystemFilePath());
    ASSERT_TRUE(before);
    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    QSignalSpy done(&context, &BrowseContext::operationFinished);
    const auto edit = [&](const QString& path, bool keep) {
        const auto jobs = done.count();
        context.previewMetadataEdit({path}, 0, BrowseContext::FixTimeDrift, {{QStringLiteral("seconds"), 5}});
        EXPECT_TRUE(waitUntil([&] { return done.count() == jobs + 1 && !preview.isEmpty(); }));
        context.applyMetadataEdit(keep);
        EXPECT_TRUE(waitUntil([&] { return done.count() == jobs + 2; }));
        EXPECT_TRUE(done.back().at(0).toStringList().isEmpty()) << done.back().at(0).toStringList().join(u'\n').toStdString();
    };
    edit(kept, true);
    edit(plain, false);
    const auto original = [](const QString& path) { return QFileInfo(path).filesystemFilePath().concat("_original"); };
    EXPECT_EQ(iv::readFile(original(kept)), *before);
    EXPECT_NE(iv::readFile(QFileInfo(kept).filesystemFilePath()), *before) << "the edit itself was made";
    EXPECT_FALSE(std::filesystem::exists(original(plain)));

    // A lossless rotation keeps it the same way; the first original stays.
    const auto rotated = folder.filePath(QStringLiteral("rotated.jpg"));
    ASSERT_TRUE(iv::writeFileSafely(QFileInfo(rotated).filesystemFilePath(), *before, false));
    const auto jobs = done.count();
    context.editJpegs({rotated}, BrowseContext::RotateClockwise, false, true);
    ASSERT_TRUE(waitUntil([&] { return done.count() == jobs + 1; }));
    EXPECT_EQ(iv::readFile(original(rotated)), *before);
    EXPECT_NE(iv::readFile(QFileInfo(rotated).filesystemFilePath()), *before);
}

// A Prague wall time in the autumn fold is ambiguous. The preview must require a fixed offset
// rather than choosing which of the two instants the camera meant.
TEST(MetadataEdit, FlagAmbiguousSourceAndAllowAssigningAnExplicitOffset) {
    QTemporaryDir folder;
    const auto path = folder.filePath(QStringLiteral("fold.jpg"));
    auto bytes = iv::test::encodeJpeg(JpegOptions{});
    ASSERT_EQ(iv::editMetadata(bytes, {iv::MetadataOperation::CaptureTime, {"2026-10-25 02:30:00", ""}, {}}), true);
    ASSERT_TRUE(iv::writeFileSafely(QFileInfo(path).filesystemFilePath(), bytes, false));

    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    context.previewMetadataEdit({path}, 0, BrowseContext::ChangeTimeZone,
                                {{QStringLiteral("source"), QStringLiteral("Europe/Prague")},
                                 {QStringLiteral("target"), QStringLiteral("+00:00")}});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 1; }));
    EXPECT_EQ(preview.front().at(1).toInt(), 0);
    const auto first = preview.front().at(0).toList().front().toMap();
    EXPECT_TRUE(first.value(QStringLiteral("status")).toString().contains(QStringLiteral("ambiguous")));

    context.previewMetadataEdit({path}, 0, BrowseContext::ChangeTimeZone,
                                {{QStringLiteral("setOffset"), true}, {QStringLiteral("target"), QStringLiteral("+01:00")}});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 2; }));
    EXPECT_EQ(preview.back().at(1).toInt(), 1);
    const auto proposed = preview.back().at(0).toList().front().toMap().value(QStringLiteral("proposed")).toString();
    EXPECT_EQ(proposed, QStringLiteral("2026-10-25 02:30:00 +01:00"));
}

// A file without a capture time is a warning for a time edit, while the other files of a
// mixed selection remain eligible. Nothing to remove is not an error either.
TEST(MetadataEdit, WarnsAboutMissingMetadataInAMixedSelection) {
    QTemporaryDir folder;
    const auto bare = folder.filePath(QStringLiteral("bare.jpg"));
    const auto withExif = folder.filePath(QStringLiteral("with-exif.jpg"));
    writeJpeg(bare);
    JpegOptions options;
    options.exif = iv::test::exampleExifBlock(true);
    writeJpeg(withExif, options);

    BrowseContext context;
    QSignalSpy preview(&context, &BrowseContext::metadataPreviewReady);
    context.previewMetadataEdit({bare, withExif}, 0, BrowseContext::ChangeTimeZone,
                                {{QStringLiteral("setOffset"), true}, {QStringLiteral("target"), QStringLiteral("+01:00")}});
    ASSERT_TRUE(waitUntil([&] { return preview.count() == 1; }));
    EXPECT_EQ(preview.front().at(1).toInt(), 1);
    auto rows = preview.front().at(0).toList();
    ASSERT_EQ(rows.size(), 2);
    EXPECT_TRUE(rows.front().toMap().value(QStringLiteral("noApplicableMetadata")).toBool());
    EXPECT_FALSE(rows.back().toMap().value(QStringLiteral("noApplicableMetadata")).toBool());

    // A removal reads nothing before Apply. A file with nothing to remove is left as it is,
    // byte for byte, and is not reported as a failure.
    const auto original = iv::readFile(QFileInfo(bare).filesystemFilePath());
    ASSERT_TRUE(original);
    QSignalSpy done(&context, &BrowseContext::operationFinished);
    for (const auto action : {BrowseContext::RemoveGeolocation, BrowseContext::RemoveMetadata}) {
        const auto finished = done.count();
        context.previewMetadataEdit({bare}, 0, action, {});
        ASSERT_TRUE(waitUntil([&] { return done.count() == finished + 1 && !context.busy(); }));
        context.applyMetadataEdit();
        ASSERT_TRUE(waitUntil([&] { return done.count() == finished + 2; }));
        EXPECT_TRUE(done.back().at(0).toStringList().isEmpty()) << done.back().at(0).toStringList().join(u'\n').toStdString();
        EXPECT_EQ(iv::readFile(QFileInfo(bare).filesystemFilePath()), original);
    }
}
