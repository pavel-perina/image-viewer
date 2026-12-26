// The job of Batch Convert (ui/files/batch_convert.h): many pictures into a folder. The pictures are
// made up, in temporary folders. The truth is the files written, read back, and that every other
// file is byte for byte what it was.

#include "core/model/image_source.h"
#include "ui/files/batch_convert.h"
#include "ui/files/batch_plan.h"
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

// Why: the rules come from QML by name, where a misspelt one would silently do nothing. Input: a map
// as the dialog gives it, and an empty one. The truth: each field of the recipe.
TEST(BatchConvert, TheRulesOfTheDialogAreUnderstood) {
    const iv::BatchRecipe recipe = iv::batchRecipeFrom({{QStringLiteral("rule"), QStringLiteral("box")}, {QStringLiteral("width"), 1920},
        {QStringLiteral("height"), 1080}, {QStringLiteral("enlarge"), true}, {QStringLiteral("exactRatio"), true}, {QStringLiteral("sharpening"), 2}, {QStringLiteral("gray"), true},
        {QStringLiteral("frame"), QVariantMap{{QStringLiteral("shadow"), 7}}}});
    EXPECT_EQ(recipe.size.rule, iv::BatchSize::Rule::Box);
    EXPECT_EQ(recipe.size.box, (iv::Size{1920, 1080}));
    EXPECT_TRUE(recipe.size.enlarge && recipe.size.exactRatio && recipe.gray);
    EXPECT_EQ(recipe.sharpening, iv::Sharpening::High);
    ASSERT_TRUE(recipe.frame);
    EXPECT_EQ(recipe.frame->shadow, 7);
    const iv::BatchRecipe plain = iv::batchRecipeFrom({});
    EXPECT_EQ(plain.size.rule, iv::BatchSize::Rule::Keep);
    EXPECT_EQ(plain.sharpening, iv::Sharpening::Standard);
    EXPECT_FALSE(plain.frame || plain.gray || plain.size.enlarge);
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

namespace {

// a.jpg, b.png and c.jpg in a folder, and the plan for their copies.
struct PlannedBatch {
    QTemporaryDir dir;
    QStringList paths;
    iv::BatchPlan plan;

    PlannedBatch() {
        for (const char* name : {"a.jpg", "b.png", "c.jpg"}) {
            paths << dir.filePath(QLatin1String(name));
            writeJpeg(paths.last());
        }
        plan.setFolder(QStringLiteral("export"));
    }
    bool settled() {
        return waitUntil([&] { return plan.ready() || plan.clashes() > 0 || !plan.problem().isEmpty(); });
    }
    void touch(const QString& name) const {
        QFile file(QDir(plan.outputFolder()).filePath(name));
        EXPECT_TRUE(QDir().mkpath(plan.outputFolder()) && file.open(QIODevice::WriteOnly));
    }
    QString at(int row, iv::BatchPlan::Role role) const { return plan.data(plan.index(row), role).toString(); }
    QStringList names() const {
        QStringList names;
        for (int row = 0; row < plan.count(); ++row) {
            names << at(row, iv::BatchPlan::NewNameRole);
        }
        return names;
    }
};

}  // namespace

// Why: the names must be seen before anything is written, and follow what is typed. Input: three
// photos, a pattern with a counter, a new format, and an unknown part. The truth: names worked out by hand,
// and no folder made by only looking.
TEST(BatchPlan, NamesFollowThePatternAtOnce) {
    PlannedBatch batch;
    batch.plan.start(batch.paths);
    ASSERT_TRUE(batch.settled());
    EXPECT_TRUE(batch.plan.ready());
    EXPECT_TRUE(batch.plan.newFolder());
    EXPECT_EQ(batch.plan.outputFolder(), batch.dir.filePath(QStringLiteral("export")));
    EXPECT_EQ(batch.names(), (QStringList{QStringLiteral("a.jpg"), QStringLiteral("b.jpg"), QStringLiteral("c.jpg")}));

    batch.plan.setPattern(QStringLiteral("trip-{counter}"));
    batch.plan.setCounterStart(9);
    batch.plan.setCounterDigits(2);
    batch.plan.setExtension(QStringLiteral("webp"));
    EXPECT_EQ(batch.names(), (QStringList{QStringLiteral("trip-09.webp"), QStringLiteral("trip-10.webp"), QStringLiteral("trip-11.webp")}));
    EXPECT_TRUE(batch.plan.ready());

    batch.plan.setPattern(QStringLiteral("{nonsense}"));
    EXPECT_FALSE(batch.plan.ready());
    EXPECT_FALSE(batch.plan.problem().isEmpty());
    EXPECT_TRUE(batch.plan.files().isEmpty());
    EXPECT_FALSE(QFileInfo::exists(batch.plan.outputFolder()));
}

// Why: a clash found only while writing would lose a photo. Input: all named alike, then one name
// in the folder in another case and with a letter beyond A to Z, then the originals' own folder. The truth:
// not ready with the rows marked, and ready once numbers are allowed.
TEST(BatchPlan, ClashesAreMarkedUntilSettled) {
    PlannedBatch batch;
    batch.plan.setPattern(QStringLiteral("same"));
    batch.plan.start(batch.paths);
    ASSERT_TRUE(batch.settled());
    EXPECT_EQ(batch.plan.clashes(), 3);
    EXPECT_FALSE(batch.plan.ready());

    batch.plan.setPattern(QStringLiteral("Žluť {name}"));
    batch.touch(QStringLiteral("žLUŤ A.jpg"));
    batch.plan.start(batch.paths);
    ASSERT_TRUE(waitUntil([&] { return batch.plan.clashes() == 1; }));
    EXPECT_FALSE(batch.at(0, iv::BatchPlan::ProblemRole).isEmpty());
    EXPECT_TRUE(batch.at(1, iv::BatchPlan::ProblemRole).isEmpty());
    batch.plan.setNumberTaken(true);
    EXPECT_TRUE(batch.plan.ready());
    EXPECT_EQ(batch.names().first(), QStringLiteral("Žluť a (1).jpg"));

    batch.plan.setNumberTaken(false);
    batch.plan.setPattern(QStringLiteral("{name}"));
    batch.plan.setFolder(QString());
    ASSERT_TRUE(waitUntil([&] { return batch.plan.clashes() == 2; })) << "a.jpg and c.jpg would replace themselves";
    EXPECT_EQ(batch.plan.outputFolder(), batch.dir.path());
}

// Why: a name by date must not pass off the file's date as when the photo was taken. Input: a photo
// taken 2024-05-01 12:30:00 by its EXIF, and one without a date in a file of another time. The
// truth: both dates in the names, and only the second marked.
TEST(BatchPlan, NamesByDateSayWhenItIsTheFilesOwn) {
    PlannedBatch batch;
    JpegOptions options;
    options.exif = iv::test::exampleExifBlock(true);
    writeJpeg(batch.paths[0], options);
    QFile file(batch.paths[1]);
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(QDateTime(QDate(2020, 2, 3), QTime(4, 5, 6)), QFileDevice::FileModificationTime));
    file.close();
    batch.plan.setPattern(QStringLiteral("{year}{month}{day}-{hour}{minute}{second}"));
    batch.plan.start(batch.paths.first(2));
    ASSERT_TRUE(batch.settled());
    EXPECT_EQ(batch.names(), (QStringList{QStringLiteral("20240501-123000.jpg"), QStringLiteral("20200203-040506.jpg")}));
    EXPECT_FALSE(batch.plan.data(batch.plan.index(0), iv::BatchPlan::FileTimeRole).toBool());
    EXPECT_TRUE(batch.plan.data(batch.plan.index(1), iv::BatchPlan::FileTimeRole).toBool());
}

// Why: the whole way, from the menu to the files. Input: the window with three photos selected,
// first a clash and then none, long edge 16 and gray. The truth: Convert is off for the clash; then
// the files are there at that size, and the photo shown and the selection are as before.
TEST(BatchConvert, TheDialogWritesTheSelectedPhotos) {
    MainFixture f(3);
    ASSERT_TRUE(f.context);
    f.context->selectAll();
    QMetaObject::invokeMethod(f.find(QStringLiteral("batchConvertAction")), "trigger");
    QObject* dialog = f.find(QStringLiteral("batchConvertDialog"));
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitUntil([&] { return dialog->property("visible").toBool(); }));
    auto* plan = dialog->findChild<iv::BatchPlan*>();
    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    auto* button = findNamed(content, QStringLiteral("batchConvertButton"));
    ASSERT_TRUE(plan && button);
    ASSERT_TRUE(waitUntil([&] { return plan->ready(); }));
    EXPECT_TRUE(button->isEnabled());
    EXPECT_TRUE(findNamed(content, QStringLiteral("srgbCheck"))->property("checked").toBool()) << "copies are to share";

    const auto type = [&](const QString& text) {
        QQuickItem* field = findNamed(content, QStringLiteral("batchPattern"));
        field->setProperty("text", text);
        QMetaObject::invokeMethod(field, "textEdited");
    };
    type(QStringLiteral("same"));
    EXPECT_EQ(plan->clashes(), 3);
    EXPECT_FALSE(button->isEnabled());
    type(QStringLiteral("x-{name}"));
    ASSERT_TRUE(waitUntil([&] { return button->isEnabled(); }));

    QQuickItem* rule = findNamed(content, QStringLiteral("batchRule"));
    rule->setProperty("currentIndex", 1);
    QMetaObject::invokeMethod(rule, "activated", Q_ARG(int, 1));
    QQuickItem* edge = findNamed(content, QStringLiteral("batchLongEdge"));
    EXPECT_TRUE(edge->isVisible());
    // Typed and not entered: pressing Convert has to take it, exactly.
    auto* window = qobject_cast<QQuickWindow*>(dialog);
    window->requestActivate();
    ASSERT_TRUE(waitUntil([&] { return window->isActive(); }));
    QQuickItem* number = findNamed(content, QStringLiteral("batchLongEdgeField"));
    ASSERT_NE(number, nullptr);
    number->forceActiveFocus();
    ASSERT_TRUE(waitUntil([&] { return number->hasActiveFocus(); }));
    QTest::keyClick(window, Qt::Key_1);
    QTest::keyClick(window, Qt::Key_6);
    EXPECT_EQ(number->property("text").toString(), QStringLiteral("16")) << "not completed to 1600";
    const QString shown = f.context->currentName();
    QMetaObject::invokeMethod(button, "clicked");
    EXPECT_FALSE(dialog->property("visible").toBool());

    const QDir out(f.dir.filePath(QStringLiteral("export")));
    ASSERT_TRUE(waitUntil([&] { return !f.context->busy() && out.exists(QStringLiteral("x-c.jpg")); }));
    const QSize size = QImage(out.filePath(QStringLiteral("x-a.jpg"))).size();
    EXPECT_EQ(std::max(size.width(), size.height()), 16);
    EXPECT_EQ(f.context->currentName(), shown);
    EXPECT_EQ(f.context->selectedCount(), 3);
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}
