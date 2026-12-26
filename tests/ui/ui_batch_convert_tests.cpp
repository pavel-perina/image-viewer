// The job of Batch Convert (ui/files/batch_convert.h): many pictures into a folder. The pictures are
// made up, in temporary folders. The truth is the files written, read back, and that every other
// file is byte for byte what it was.

#include "core/model/image_source.h"
#include "ui/files/batch_convert.h"
#include "ui_test_support.h"

namespace {

QByteArray contentsOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Three photos stored 32 x 24, two of them turned a quarter by EXIF, and a file that is no picture.
struct Batch {
    QTemporaryDir dir;
    QString out = dir.filePath(QStringLiteral("export"));
    QList<iv::BatchFile> files;
    QList<int> progress;

    Batch() {
        JpegOptions options;
        options.width = 32;
        options.height = 24;
        for (const char* name : {"a", "b", "c"}) {
            const QString path = dir.filePath(QLatin1String(name) + QStringLiteral(".jpg"));
            writeJpeg(path, options);
            files << iv::BatchFile{path, QLatin1String(name) + QStringLiteral(".png")};
            options.orientation = 6;
        }
    }

    iv::FileJobResult run(const iv::BatchRecipe& recipe = {}, std::stop_source stop = {}, int stopAt = -1) {
        return iv::convertFiles(files, out, recipe, {}, stop.get_token(), [&, stopAt](int done) mutable {
            progress << done;
            if (done == stopAt) {
                stop.request_stop();
            }
        });
    }
    QStringList written() const { return QDir(out).entryList(QDir::Files | QDir::Hidden); }
    QSize sizeOf(const char* name) const { return QImage(QDir(out).filePath(QLatin1String(name))).size(); }
};

}  // namespace

// Why: the whole of it. Input: the three photos, long edge 16, into a folder not there yet. The
// truth: three PNG files of the right size and way up, the originals untouched, progress to 3.
TEST(BatchConvert, WritesACopyOfEachAndLeavesTheOriginals) {
    Batch batch;
    const QByteArray original = contentsOf(batch.files[1].source);
    const auto result = batch.run({.size = {.rule = iv::BatchSize::Rule::LongEdge, .edge = 16}});
    EXPECT_TRUE(result.problems.isEmpty()) << result.problems.join(u'\n').toStdString();
    EXPECT_FALSE(result.cancelled);
    EXPECT_EQ(result.created.size(), 3);
    EXPECT_EQ(batch.written(), (QStringList{QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("c.png")}));
    EXPECT_EQ(batch.sizeOf("a.png"), QSize(16, 12));
    EXPECT_EQ(batch.sizeOf("b.png"), QSize(12, 16));
    EXPECT_EQ(contentsOf(batch.files[1].source), original);
    EXPECT_EQ(batch.progress, (QList<int>{0, 1, 2, 3}));
}

// Why: one bad file must not stop the rest, and nothing may be replaced, even a file that came
// after the dialog had checked. Input: a file that is no picture, and one already in the folder.
// The truth: both named in the problems, that file as it was, and the good one written.
TEST(BatchConvert, ABadFileAndATakenNameAreReportedAndTheRestGoOn) {
    Batch batch;
    QFile bad(batch.files[0].source);
    ASSERT_TRUE(bad.open(QIODevice::WriteOnly));
    bad.write("no picture");
    bad.close();
    ASSERT_TRUE(QDir().mkpath(batch.out));
    QFile taken(QDir(batch.out).filePath(QStringLiteral("b.png")));
    ASSERT_TRUE(taken.open(QIODevice::WriteOnly));
    taken.write("mine");
    taken.close();

    const auto result = batch.run();
    ASSERT_EQ(result.problems.size(), 2);
    EXPECT_TRUE(result.problems[0].startsWith(QStringLiteral("a.jpg: ")));
    EXPECT_TRUE(result.problems[1].startsWith(QStringLiteral("b.png: ")));
    EXPECT_EQ(result.failed, (QStringList{batch.files[0].source, batch.files[1].source}));
    EXPECT_EQ(contentsOf(taken.fileName()), "mine");
    EXPECT_EQ(batch.sizeOf("c.png"), QSize(24, 32));
    EXPECT_FALSE(result.cancelled);
}

// Why: Cancel keeps what is done and leaves nothing half made. Input: stopped as the second begins.
// The truth: the first file alone, no problem reported, and the job says it was stopped.
TEST(BatchConvert, StoppedItKeepsTheCopiesFinished) {
    Batch batch;
    const auto result = batch.run({}, {}, 1);
    EXPECT_TRUE(result.cancelled);
    EXPECT_TRUE(result.problems.isEmpty()) << result.problems.join(u'\n').toStdString();
    EXPECT_EQ(batch.written(), QStringList{QStringLiteral("a.png")});
    EXPECT_EQ(batch.progress.last(), 1);
}

// Why: a folder that cannot be made is one problem, not one for each photo. Input: a file in place
// of the folder. The truth: one line, and all three listed as failed.
TEST(BatchConvert, AFolderThatCannotBeMadeIsToldOnce) {
    Batch batch;
    QFile file(batch.out);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
    const auto result = batch.run();
    EXPECT_EQ(result.problems.size(), 1);
    EXPECT_EQ(result.failed.size(), 3);
}

// Why: JPEG has no transparency, and a shadow meant for a transparent background would come out on
// gray. Input: a frame with such a shadow, written as JPEG and as PNG. The truth: the corner that
// the shadow hardly reaches is nearly white in the JPEG, and see-through in the PNG.
TEST(BatchConvert, ATransparentShadowIsPutOnWhiteInJpeg) {
    Batch batch;
    batch.files[0].name = QStringLiteral("a.jpg");
    iv::BatchRecipe recipe;
    recipe.frame.emplace();
    recipe.frame->frames[0].width = 4;
    recipe.frame->shadow = 12;
    recipe.frame->transparent = true;
    const auto result = batch.run(recipe);
    EXPECT_TRUE(result.problems.isEmpty()) << result.problems.join(u'\n').toStdString();
    const QImage jpeg(QDir(batch.out).filePath(QStringLiteral("a.jpg")));
    ASSERT_FALSE(jpeg.isNull());
    EXPECT_GT(qGray(jpeg.pixel(0, 0)), 235);
    const QImage png(QDir(batch.out).filePath(QStringLiteral("b.png")));
    ASSERT_FALSE(png.isNull());
    EXPECT_LT(qAlpha(png.pixel(0, 0)), 30);
}
