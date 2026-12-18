#pragma once

#include <QImage>

#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "core/background/work_queue.h"
#include "core/edit/image_ops.h"

namespace iv {

class ColorTransform;

// How a view keeps its tiles on the graphics card.
enum class TileFormat {
    Eight,   // 8 bits in display encoding, for the software renderer, which shows no more
    Wide,    // half floats in display encoding where the image has more than 8 bits, 8 bits otherwise
    Linear,  // half floats in linear light, unclipped, for shaders that encode at the end
};

// A tile of one level of the picture shown.
struct TileKey {
    int level = 0;
    int col = 0;
    int row = 0;
    auto operator<=>(const TileKey&) const = default;
};

// The pixels of a tile's texture, in the format asked for: Wide so that the colour preview and
// sharp resampling work on all of the bits, Linear so that they also see past white.
QImage tileImage(const ImageBuffer& tile, DisplayRange range, const ColorTransform* color, TileFormat format, const Backdrop& backdrop);

// What a view has of the tiles of the picture it shows, apart from the textures themselves, which
// the scene graph owns: which are being read, which wait to be uploaded, which are on the graphics
// card, and which failed. The view asks it what to read and what to upload; it decides nothing
// about where the picture is or which level it needs.
//
// Tiles of a second format can be prepared while those of the first are shown, so that the view
// changes over in one frame once the new ones cover what is visible, rather than drawing the old
// tiles as if they were new (adjustments-draft.md, build order 1).
//
// Used from the GUI thread, and from the render thread while the GUI thread is blocked, as
// updatePaintNode is.
class TileStore {
public:
    struct Upload {
        TileFormat format = TileFormat::Eight;
        TileKey key;
        QImage image;
    };

    // Forgets everything, for a new picture or way of showing it, and takes the coarsest level's
    // tiles, made already. A rough preview, a likeness of that level, is read again when wanted.
    void start(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough);
    // The format shown.
    TileFormat format() const { return m_shown.format; }
    // The format prepared alongside, if any.
    std::optional<TileFormat> preparing() const;
    // Starts preparing another format, with its coarsest level made already; the format shown
    // stops preparing. Returns readings to cancel, of a format prepared before.
    std::vector<WorkQueue::TaskId> prepare(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough);
    // Whether the format prepared has all of these on the card, ready to be shown instead.
    bool covers(std::span<const TileKey> visible) const;
    // Shows the format prepared, forgetting the one shown before.
    void changeOver();
    // The format that new readings are for: the one prepared, else the one shown.
    TileFormat requesting() const { return m_next ? m_next->format : m_shown.format; }

    // Of the tiles wanted, in order, those to read now in that format: neither held nor being
    // read, nor failed.
    std::vector<TileKey> toRequest(std::span<const TileKey> wanted) const;
    void requested(const TileKey& key, WorkQueue::TaskId task);
    // Readings of tiles no longer wanted, in either format, to cancel; forgotten here.
    std::vector<WorkQueue::TaskId> dropRequests(std::span<const TileKey> wanted);
    // Forgets every reading, as when the queue's group was cancelled.
    void forgetRequests();

    // A tile read in a format; ignored when that format is neither shown nor prepared any more.
    void arrived(TileFormat format, const TileKey& key, QImage image);
    void failed(TileFormat format, const TileKey& key);
    // A reading that was cancelled, which may be asked for again.
    void cancelled(TileFormat format, const TileKey& key);

    // On the render thread: tiles to upload, those shown first, up to about this many bytes;
    // true in more if some are left for the next frame.
    std::vector<Upload> takeUploads(qint64 budget, bool& more);
    void uploaded(TileFormat format, const TileKey& key);
    void evicted(TileFormat format, const TileKey& key);
    // The textures went with the scene graph: everything is to be read again.
    bool texturesLost();

private:
    struct Set {
        TileFormat format = TileFormat::Eight;
        std::map<TileKey, WorkQueue::TaskId> inFlight;
        std::map<TileKey, QImage> pending;
        std::set<TileKey> uploaded;
        std::set<TileKey> failed;
        std::set<TileKey> rough;  // shown, but still to be read
    };

    static Set made(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough);
    Set* find(TileFormat format);

    Set m_shown;
    std::optional<Set> m_next;
};

}  // namespace iv
