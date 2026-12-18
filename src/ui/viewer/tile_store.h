#pragma once

#include <QImage>

#include <map>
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
// Used from the GUI thread, and from the render thread while the GUI thread is blocked, as
// updatePaintNode is.
class TileStore {
public:
    struct Upload {
        TileKey key;
        QImage image;
    };

    // Forgets everything, for a new picture or way of showing it, and takes the coarsest level's
    // tiles, made already. A rough preview, a likeness of that level, is read again when wanted.
    void start(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough);
    TileFormat format() const { return m_format; }

    // Of the tiles wanted, in order, those to read now: neither held nor being read, nor failed.
    std::vector<TileKey> toRequest(std::span<const TileKey> wanted) const;
    void requested(const TileKey& key, WorkQueue::TaskId task);
    // Readings of tiles no longer wanted, to cancel; forgotten here.
    std::vector<WorkQueue::TaskId> dropRequests(std::span<const TileKey> wanted);
    // Forgets every reading, as when the queue's group was cancelled.
    void forgetRequests() { m_inFlight.clear(); }

    void arrived(const TileKey& key, QImage image);
    void failed(const TileKey& key);
    // A reading that was cancelled, which may be asked for again.
    void cancelled(const TileKey& key) { m_inFlight.erase(key); }

    // On the render thread: tiles to upload, up to about this many bytes; true in more if some
    // are left for the next frame.
    std::vector<Upload> takeUploads(qint64 budget, bool& more);
    void uploaded(const TileKey& key) { m_uploaded.insert(key); }
    void evicted(const TileKey& key) { m_uploaded.erase(key); }
    // The textures went with the scene graph: everything is to be read again.
    bool texturesLost();

private:
    TileFormat m_format = TileFormat::Eight;
    std::map<TileKey, WorkQueue::TaskId> m_inFlight;
    std::map<TileKey, QImage> m_pending;
    std::set<TileKey> m_uploaded;
    std::set<TileKey> m_failed;
    std::set<TileKey> m_rough;  // shown, but still to be read
};

}  // namespace iv
