// Saving an edited picture while the user goes on: moves to another, edits further, or stops it.
// The pictures are made up. To hold a save up for as long as a test needs, a picture whose decoding
// waits for the test is saved first, and the save that matters waits behind it. The truth is what
// is on disk, which picture is shown, and what is asked.

#include <future>

#include "core/model/whole_image_source.h"
#include "ui/viewer/edited_image.h"
#include "ui_test_support.h"

namespace {

// Saves a gray picture that cannot be read until released, which keeps the context busy.
class HeldSave {
public:
    HeldSave(BrowseContext& context, const QString& target) {
        iv::SubimageInfo info;
        info.format = iv::PixelFormat::Gray8;
        const iv::Size size{8, 8};
        auto source = iv::makeWholeImageSource(info, size, [size, gate = m_gate.get_future().share()](const std::stop_token&) -> iv::Result<iv::ImageBuffer> {
            gate.wait();
            return iv::ImageBuffer::create(size, iv::PixelFormat::Gray8);
        });
        context.saveAs(QStringLiteral("held"), 0, target, {}, QVariant::fromValue(source));
    }
    ~HeldSave() { release(); }
    HeldSave(const HeldSave&) = delete;
    HeldSave& operator=(const HeldSave&) = delete;

    void release() {
        if (!m_released) {
            m_released = true;
            m_gate.set_value();
        }
    }

private:
    std::promise<void> m_gate;
    bool m_released = false;
};

// The main window on a.jpg of two pictures of 32 x 64, cropped to 16 x 16.
struct EditedWindow : MainFixture {
    ImageView* view = nullptr;
    QTemporaryDir elsewhere;

    EditedWindow()
        : MainFixture([](const QTemporaryDir& folder) {
              writeTurnedJpeg(folder, QStringLiteral("a.jpg"));
              writeTurnedJpeg(folder, QStringLiteral("b.jpg"));
          }, QStringLiteral("a.jpg")) {
        if (!window || !waitUntil([&] { return context->fileCount() == 2; })) {
            return;
        }
        view = window->property("activeView").value<ImageView*>();
        waitUntil([&] { return shows(QStringLiteral("a.jpg")); });
        crop(QRect(0, 0, 16, 16));
    }

    bool shows(const QString& name) const { return view->status() == ImageView::Status::Ready && view->source().endsWith(name); }
    bool crop(QRect rect) {
        view->crop(rect);
        return waitUntil([&] { return view->modified() && view->status() == ImageView::Status::Ready && view->imageWidth() == rect.width(); });
    }
    bool opened(const char* dialog) const { return find(QLatin1String(dialog))->property("opened").toBool(); }
    void call(const char* dialog, const char* method) const { QMetaObject::invokeMethod(find(QLatin1String(dialog)), method); }
    void next() const { QMetaObject::invokeMethod(window, "next"); }
    bool idle() const {
        return waitUntil([&] { return !context->busy(); });
    }
    QString heldTarget() const { return elsewhere.filePath(QStringLiteral("held.png")); }
    // Saves the picture as it is now, behind whatever runs.
    void save(const QString& target) const { context->saveAs(dir.filePath(QStringLiteral("a.jpg")), 0, target, {}, view->editedImage()); }
};

}  // namespace

// Why: a save asked for during another was dropped without a word. Input: two saves, the first
// held up. The truth: both files are written.
TEST(BackgroundSave, ASecondSaveWaitsForTheFirst) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    HeldSave held(*f.context, f.heldTarget());
    const QString target = f.elsewhere.filePath(QStringLiteral("second.png"));
    const QVariant edited = f.view->editedImage();
    EXPECT_FALSE(f.context->isSaving(edited));
    f.save(target);
    EXPECT_TRUE(f.context->isSaving(edited));
    EXPECT_FALSE(QFileInfo::exists(target));
    held.release();
    ASSERT_TRUE(f.idle());
    EXPECT_TRUE(QFileInfo::exists(f.heldTarget()));
    EXPECT_EQ(QImage(target).size(), QSize(16, 16));
    EXPECT_FALSE(f.context->isSaving(edited));
}

// Why: Cancel was heeded only before encoding, and the file was written all the same. Input: a
// save held up and one waiting, both stopped; the second would replace a file. The truth: no new
// file, the old one as it was, no error shown, and the edits still unsaved.
TEST(BackgroundSave, AStoppedSaveWritesNothing) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    const QString target = f.elsewhere.filePath(QStringLiteral("old.png"));
    QFile old(target);
    ASSERT_TRUE(old.open(QIODevice::WriteOnly));
    old.write("old");
    old.close();
    HeldSave held(*f.context, f.heldTarget());
    f.save(target);
    f.context->cancelJob();
    held.release();
    ASSERT_TRUE(f.idle());
    EXPECT_FALSE(QFileInfo::exists(f.heldTarget()));
    EXPECT_EQ(QFileInfo(target).size(), 3);
    EXPECT_FALSE(f.opened("problemDialog"));
    EXPECT_FALSE(f.opened("notSavedDialog")) << "the picture is still there, edited";
    EXPECT_TRUE(f.view->modified());
}

// Why: moving on during a long save asked whether to save what was being saved. Input: the edited
// picture being saved into its folder, and Next. The truth: no question, the next picture is
// shown and stays shown when the save ends, and the file holds the edited picture.
TEST(BackgroundSave, LeavingAPictureBeingSavedDoesNotAsk) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    HeldSave held(*f.context, f.heldTarget());
    const QString target = f.dir.filePath(QStringLiteral("c.png"));
    f.save(target);
    f.next();
    EXPECT_FALSE(f.opened("unsavedDialog"));
    ASSERT_TRUE(waitUntil([&] { return f.shows(QStringLiteral("b.jpg")); }));
    held.release();
    ASSERT_TRUE(f.idle());
    ASSERT_TRUE(waitUntil([&] { return f.context->fileCount() == 3; }));
    EXPECT_EQ(QImage(target).size(), QSize(16, 16));
    EXPECT_EQ(f.context->currentName(), QStringLiteral("b.jpg"));
    EXPECT_FALSE(f.opened("notSavedDialog"));
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// Why: when a save ended, the picture was loaded again or the new file shown instead, and edits
// made since were gone without a question. Input: a save over the file and one to a new file in
// the folder, and a further crop to 8 x 8 meanwhile. The truth: still that crop, unsaved.
TEST(BackgroundSave, EditsMadeDuringASaveAreKept) {
    for (const QString& name : {QStringLiteral("a.jpg"), QStringLiteral("c.png")}) {
        EditedWindow f;
        ASSERT_NE(f.view, nullptr);
        HeldSave held(*f.context, f.heldTarget());
        const QString target = f.dir.filePath(name);
        f.save(target);
        ASSERT_TRUE(f.crop(QRect(0, 0, 8, 8)));
        held.release();
        ASSERT_TRUE(f.idle());
        waitUntil([] { return false; }, 300);  // for the folder to be read again
        EXPECT_EQ(iv::openImageSource(QFileInfo(target).filesystemFilePath()).value()->subimages()[0].levels[0].size.width, 16);
        EXPECT_EQ(f.context->currentName(), QStringLiteral("a.jpg"));
        EXPECT_EQ(f.view->imageWidth(), 8);
        EXPECT_TRUE(f.view->modified());
    }
}

// Why: the question on leaving offered Save during another save, and the newer edits were not
// saved by it. Input: a save held up, a further crop to 8 x 8, Next, Save and Overwrite. The truth:
// it asks, stays until both saves end, then goes on, with the last crop in the file.
TEST(BackgroundSave, NewerEditsAreAskedAboutAndSavedInTurn) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    HeldSave held(*f.context, f.heldTarget());
    const QString path = f.dir.filePath(QStringLiteral("a.jpg"));
    f.save(path);
    ASSERT_TRUE(f.crop(QRect(0, 0, 8, 8)));
    f.next();
    ASSERT_TRUE(waitUntil([&] { return f.opened("unsavedDialog"); }));
    f.call("unsavedDialog", "accept");
    ASSERT_TRUE(waitUntil([&] { return f.opened("overwriteDialog"); }));
    f.call("overwriteDialog", "accept");
    EXPECT_EQ(f.context->currentIndex(), 0);
    held.release();
    ASSERT_TRUE(waitUntil([&] { return f.shows(QStringLiteral("b.jpg")); }));
    ASSERT_TRUE(f.idle());
    EXPECT_EQ(jpegSize(path), QSize(8, 8));
}

// Why: once the user has moved on, only the save holds the edits, so a failure must not lose
// them. Input: a save to a folder that does not exist, left by Next; then Save As, called off,
// failing again and at last to a good place. The truth: it asks each time, the window does not
// close over it, and the edited picture ends in the file.
TEST(BackgroundSave, AFailedSaveOfAPictureLeftOffersToSaveItElsewhere) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    const QString bad = f.elsewhere.filePath(QStringLiteral("missing/x.png"));
    const QString good = f.elsewhere.filePath(QStringLiteral("x.png"));
    HeldSave held(*f.context, f.heldTarget());
    f.save(bad);
    f.next();
    held.release();
    ASSERT_TRUE(waitUntil([&] { return f.opened("notSavedDialog"); }));
    EXPECT_FALSE(f.opened("problemDialog")) << "told once";
    f.window->close();
    EXPECT_TRUE(f.window->isVisible());

    auto* chooser = f.find(QStringLiteral("saveDialog"));
    f.call("notSavedDialog", "accept");
    ASSERT_TRUE(waitUntil([&] { return f.opened("saveDialog"); }));
    f.call("saveDialog", "close");
    ASSERT_TRUE(waitUntil([&] { return f.opened("notSavedDialog"); })) << "called off, so asked again";

    for (const QString& target : {bad, good}) {
        f.call("notSavedDialog", "accept");
        ASSERT_TRUE(waitUntil([&] { return f.opened("saveDialog"); }));
        QMetaObject::invokeMethod(chooser, "chosen", Q_ARG(QString, target));
        ASSERT_TRUE(waitUntil([&] { return f.opened("saveOptionsDialog"); }));
        chooser->setProperty("finished", true);
        QMetaObject::invokeMethod(chooser, "close");
        f.call("saveOptionsDialog", "accept");
        ASSERT_TRUE(f.idle());
        ASSERT_TRUE(waitUntil([&] { return f.opened("notSavedDialog") == (target == bad); }));
    }
    EXPECT_EQ(QImage(good).size(), QSize(16, 16));
    EXPECT_FALSE(f.find(QStringLiteral("fileActions"))->property("holdsUnsaved").toBool());
    EXPECT_TRUE(f.warnings.isEmpty()) << f.warnings.join(u'\n').toStdString();
}

// Why: a save chosen on leaving that failed left the wish to leave behind, and a later save
// moved on by itself. Input: Next answered with Save, then a save that fails, as its folder does
// not exist, and one that works. The truth: a.jpg is still shown.
TEST(BackgroundSave, AFailedSaveForgetsTheWishToLeave) {
    EditedWindow f;
    ASSERT_NE(f.view, nullptr);
    f.next();
    ASSERT_TRUE(waitUntil([&] { return f.opened("unsavedDialog"); }));
    f.call("unsavedDialog", "accept");
    ASSERT_TRUE(waitUntil([&] { return f.opened("overwriteDialog"); }));
    f.call("overwriteDialog", "close");
    EXPECT_TRUE(f.window->property("pendingLeave").isValid());
    f.save(f.elsewhere.filePath(QStringLiteral("missing/x.png")));
    ASSERT_TRUE(waitUntil([&] { return f.opened("problemDialog"); }));
    f.call("problemDialog", "close");
    f.save(f.elsewhere.filePath(QStringLiteral("x.png")));
    ASSERT_TRUE(waitUntil([&] { return !f.view->modified(); }));
    waitUntil([] { return false; }, 200);
    EXPECT_EQ(f.context->currentName(), QStringLiteral("a.jpg"));
}
