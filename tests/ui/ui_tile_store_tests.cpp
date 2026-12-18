// What a view has of its tiles (src/ui/viewer/tile_store.h): what to read, what to upload, and
// what to read again. Pure bookkeeping, so it needs neither a window nor a GPU. The truth is the
// view's behaviour before the store was taken out of it: nothing is read twice, a rough
// preview is read again, failures are not retried, textures lost are read again.

#include <gtest/gtest.h>

#include <QImage>

#include <vector>

#include "ui/viewer/tile_store.h"

using namespace iv;

namespace {

QImage pixels() { return QImage(4, 4, QImage::Format_RGBA8888); }

std::vector<TileKey> row(int level, int count) {
    std::vector<TileKey> keys;
    for (int col = 0; col < count; ++col) {
        keys.push_back({level, col, 0});
    }
    return keys;
}

}  // namespace

// A tile is read once: not while it is being read, waiting for upload, or on the card.
TEST(TileStore, ATileIsReadOnce) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    const std::vector<TileKey> wanted = row(0, 3);
    EXPECT_EQ(store.toRequest(wanted), wanted);
    store.requested(wanted[0], 1);
    store.arrived(TileFormat::Wide, wanted[1], pixels());
    store.arrived(TileFormat::Wide, wanted[2], pixels());
    bool more = true;
    const auto uploads = store.takeUploads(1 << 30, more);
    EXPECT_FALSE(more);
    ASSERT_EQ(uploads.size(), 2U);
    store.uploaded(TileFormat::Wide, uploads[0].key);
    store.uploaded(TileFormat::Wide, uploads[1].key);
    EXPECT_TRUE(store.toRequest(wanted).empty());
}

// The coarsest level shown at once from a rough likeness is still read for real; a preview
// that is the level itself is not.
TEST(TileStore, ARoughPreviewIsReadAgain) {
    TileStore rough;
    rough.start(TileFormat::Wide, {{{2, 0, 0}, pixels()}}, true);
    EXPECT_EQ(rough.toRequest(row(2, 1)).size(), 1U);
    rough.arrived(TileFormat::Wide, {2, 0, 0}, pixels());
    EXPECT_TRUE(rough.toRequest(row(2, 1)).empty());

    TileStore exact;
    exact.start(TileFormat::Wide, {{{2, 0, 0}, pixels()}}, false);
    EXPECT_TRUE(exact.toRequest(row(2, 1)).empty());
}

// Readings of tiles that left the view are handed back to cancel; a cancelled or failed one
// differs: the first may be asked for again, the second is not retried.
TEST(TileStore, ReadingsOutOfViewAreCancelledAndFailuresAreNotRetried) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    const std::vector<TileKey> keys = row(0, 3);
    store.requested(keys[0], 10);
    store.requested(keys[1], 11);
    store.requested(keys[2], 12);
    const std::vector<TileKey> stillWanted{keys[1]};
    EXPECT_EQ(store.dropRequests(stillWanted), (std::vector<WorkQueue::TaskId>{10, 12}));
    EXPECT_EQ(store.toRequest(keys), (std::vector<TileKey>{keys[0], keys[2]}));
    store.cancelled(TileFormat::Wide, keys[1]);
    store.failed(TileFormat::Wide, keys[2]);
    EXPECT_EQ(store.toRequest(keys), (std::vector<TileKey>{keys[0], keys[1]}));
}

// Uploads stop at the budget for a frame and say that more are left.
TEST(TileStore, UploadsKeepToTheBudgetOfAFrame) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    for (const TileKey& key : row(0, 4)) {
        store.arrived(TileFormat::Wide, key, pixels());
    }
    bool more = false;
    EXPECT_EQ(store.takeUploads(pixels().sizeInBytes() * 2, more).size(), 2U);
    EXPECT_TRUE(more);
    EXPECT_EQ(store.takeUploads(1 << 30, more).size(), 2U);
    EXPECT_FALSE(more);
}

// Textures lost with the scene graph, or evicted, make their tiles wanted again.
TEST(TileStore, LostOrEvictedTexturesAreReadAgain) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    const std::vector<TileKey> keys = row(0, 2);
    for (const TileKey& key : keys) {
        store.arrived(TileFormat::Wide, key, pixels());
    }
    bool more = false;
    for (const auto& upload : store.takeUploads(1 << 30, more)) {
        store.uploaded(TileFormat::Wide, upload.key);
    }
    store.evicted(TileFormat::Wide, keys[0]);
    EXPECT_EQ(store.toRequest(keys), (std::vector<TileKey>{keys[0]}));
    EXPECT_TRUE(store.texturesLost());
    EXPECT_EQ(store.toRequest(keys), keys);
    EXPECT_FALSE(store.texturesLost());
}

// While Adjust is open, tiles of a second format are prepared alongside those shown: new readings
// are in that format, the shown ones stay, and the new ones take over only once they cover the
// view. Until then nothing of the shown format is lost.
TEST(TileStore, ASecondFormatTakesOverOnlyOnceItCoversTheView) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    const std::vector<TileKey> visible = row(0, 2);
    bool more = false;
    for (const TileKey& key : visible) {
        store.arrived(TileFormat::Wide, key, pixels());
    }
    for (const auto& upload : store.takeUploads(1 << 30, more)) {
        store.uploaded(upload.format, upload.key);
    }

    EXPECT_TRUE(store.prepare(TileFormat::Linear, {}, false).empty());
    EXPECT_EQ(store.format(), TileFormat::Wide);
    EXPECT_EQ(store.preparing(), TileFormat::Linear);
    EXPECT_EQ(store.requesting(), TileFormat::Linear);
    EXPECT_EQ(store.toRequest(visible), visible) << "held in the shown format only";
    EXPECT_FALSE(store.covers(visible));

    store.arrived(TileFormat::Linear, visible[0], pixels());
    const auto first = store.takeUploads(1 << 30, more);
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0].format, TileFormat::Linear);
    store.uploaded(first[0].format, first[0].key);
    EXPECT_FALSE(store.covers(visible)) << "half the view";

    store.arrived(TileFormat::Linear, visible[1], pixels());
    for (const auto& upload : store.takeUploads(1 << 30, more)) {
        store.uploaded(upload.format, upload.key);
    }
    EXPECT_TRUE(store.covers(visible));
    store.changeOver();
    EXPECT_EQ(store.format(), TileFormat::Linear);
    EXPECT_FALSE(store.preparing());
    EXPECT_TRUE(store.toRequest(visible).empty());
}

// Going back to the format shown stops preparing and hands back its readings to cancel;
// tiles that arrive afterwards in the abandoned format are dropped.
TEST(TileStore, PreparingStopsWhenTheShownFormatIsWantedAgain) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    store.prepare(TileFormat::Linear, {}, false);
    store.requested({0, 0, 0}, 7);
    EXPECT_EQ(store.prepare(TileFormat::Wide, {}, false), (std::vector<WorkQueue::TaskId>{7}));
    EXPECT_FALSE(store.preparing());
    store.arrived(TileFormat::Linear, {0, 0, 0}, pixels());
    bool more = false;
    EXPECT_TRUE(store.takeUploads(1 << 30, more).empty());
}

// The coarsest level of the format prepared comes made already, so the view has a placeholder
// in that format when it pans after the change.
TEST(TileStore, APreparedFormatStartsFromItsOwnPreview) {
    TileStore store;
    store.start(TileFormat::Wide, {{{1, 0, 0}, pixels()}}, false);
    store.prepare(TileFormat::Linear, {{{1, 0, 0}, pixels()}}, false);
    bool more = false;
    const auto uploads = store.takeUploads(1 << 30, more);
    ASSERT_EQ(uploads.size(), 2U);
    EXPECT_EQ(uploads[0].format, TileFormat::Wide) << "the shown format first";
    EXPECT_EQ(uploads[1].format, TileFormat::Linear);
}
