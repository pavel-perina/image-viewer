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
    store.arrived(wanted[1], pixels());
    store.arrived(wanted[2], pixels());
    bool more = true;
    const auto uploads = store.takeUploads(1 << 30, more);
    EXPECT_FALSE(more);
    ASSERT_EQ(uploads.size(), 2U);
    store.uploaded(uploads[0].key);
    store.uploaded(uploads[1].key);
    EXPECT_TRUE(store.toRequest(wanted).empty());
}

// The coarsest level shown at once from a rough likeness is still read for real; a preview
// that is the level itself is not.
TEST(TileStore, ARoughPreviewIsReadAgain) {
    TileStore rough;
    rough.start(TileFormat::Wide, {{{2, 0, 0}, pixels()}}, true);
    EXPECT_EQ(rough.toRequest(row(2, 1)).size(), 1U);
    rough.arrived({2, 0, 0}, pixels());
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
    store.cancelled(keys[1]);
    store.failed(keys[2]);
    EXPECT_EQ(store.toRequest(keys), (std::vector<TileKey>{keys[0], keys[1]}));
}

// Uploads stop at the budget for a frame and say that more are left.
TEST(TileStore, UploadsKeepToTheBudgetOfAFrame) {
    TileStore store;
    store.start(TileFormat::Wide, {}, false);
    for (const TileKey& key : row(0, 4)) {
        store.arrived(key, pixels());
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
        store.arrived(key, pixels());
    }
    bool more = false;
    for (const auto& upload : store.takeUploads(1 << 30, more)) {
        store.uploaded(upload.key);
    }
    store.evicted(keys[0]);
    EXPECT_EQ(store.toRequest(keys), (std::vector<TileKey>{keys[0]}));
    EXPECT_TRUE(store.texturesLost());
    EXPECT_EQ(store.toRequest(keys), keys);
    EXPECT_FALSE(store.texturesLost());
}
