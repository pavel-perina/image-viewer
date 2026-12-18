#include "ui/viewer/tile_store.h"

#include <QFloat16>

#include <algorithm>

#include "core/color/color.h"
#include "ui/viewer/qimage_bridge.h"

namespace iv {

namespace {

// Rgba16 or Rgba32F as half floats, a row at a time: QImage's own conversion from RGBA64 takes
// about 9 ms for a 256 x 256 tile, this about 0.15 ms (performance-notes.md).
QImage halfFloatImage(const ImageBuffer& pixels) {
    QImage result(pixels.width(), pixels.height(), QImage::Format_RGBA16FPx4);
    const auto samples = static_cast<std::size_t>(pixels.width()) * 4;
    const bool floats = pixels.format() == PixelFormat::Rgba32F;
    std::vector<float> row(floats ? 0 : samples);
    for (int y = 0; y < pixels.height(); ++y) {
        const float* in = reinterpret_cast<const float*>(pixels.row(y));
        if (!floats) {
            const auto* wide = reinterpret_cast<const std::uint16_t*>(pixels.row(y));
            for (std::size_t i = 0; i < samples; ++i) {
                row[i] = static_cast<float>(wide[i]) * (1.0F / 65535.0F);
            }
            in = row.data();
        }
        qFloatToFloat16(reinterpret_cast<qfloat16*>(result.scanLine(y)), in, static_cast<qsizetype>(samples));
    }
    return result;
}

}  // namespace

QImage tileImage(const ImageBuffer& tile, DisplayRange range, const ColorTransform* color, TileFormat format, const Backdrop& backdrop) {
    if (format == TileFormat::Eight) {
        return toQImage(toDisplay(tile, range, color, backdrop));
    }
    if (format == TileFormat::Linear) {
        return halfFloatImage(toPreviewLinear(tile, range, color, backdrop));
    }
    const ImageBuffer shown = toDisplayWide(tile, range, color, backdrop);
    if (shown.format() != PixelFormat::Rgba16) {
        return toQImage(shown);
    }
    return halfFloatImage(shown);
}

TileStore::Set TileStore::made(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough) {
    Set set;
    set.format = format;
    for (auto& [key, image] : preview) {
        set.pending.insert_or_assign(key, std::move(image));
        if (rough) {
            set.rough.insert(key);
        }
    }
    return set;
}

TileStore::Set* TileStore::find(TileFormat format) {
    if (m_next && m_next->format == format) {
        return &*m_next;
    }
    return m_shown.format == format ? &m_shown : nullptr;
}

void TileStore::start(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough) {
    m_shown = made(format, std::move(preview), rough);
    m_next.reset();
}

std::optional<TileFormat> TileStore::preparing() const {
    return m_next ? std::optional(m_next->format) : std::nullopt;
}

std::vector<WorkQueue::TaskId> TileStore::prepare(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough) {
    if (m_next && m_next->format == format) {
        return {};
    }
    std::vector<WorkQueue::TaskId> cancel;
    if (m_next) {
        for (const auto& [key, task] : m_next->inFlight) {
            cancel.push_back(task);
        }
        m_next.reset();
    }
    if (format != m_shown.format) {
        m_next = made(format, std::move(preview), rough);
    }
    return cancel;
}

bool TileStore::covers(std::span<const TileKey> visible) const {
    return m_next && std::ranges::all_of(visible, [&](const TileKey& key) { return m_next->uploaded.contains(key); });
}

void TileStore::changeOver() {
    if (m_next) {
        m_shown = std::move(*m_next);
        m_next.reset();
    }
}

std::vector<TileKey> TileStore::toRequest(std::span<const TileKey> wanted) const {
    const Set& set = m_next ? *m_next : m_shown;
    std::vector<TileKey> result;
    for (const TileKey& key : wanted) {
        const bool missing = set.rough.contains(key) || (!set.uploaded.contains(key) && !set.pending.contains(key));
        if (missing && !set.inFlight.contains(key) && !set.failed.contains(key)) {
            result.push_back(key);
        }
    }
    return result;
}

void TileStore::requested(const TileKey& key, WorkQueue::TaskId task) {
    (m_next ? *m_next : m_shown).inFlight.insert_or_assign(key, task);
}

std::vector<WorkQueue::TaskId> TileStore::dropRequests(std::span<const TileKey> wanted) {
    std::vector<WorkQueue::TaskId> dropped;
    for (Set* set : {&m_shown, m_next ? &*m_next : nullptr}) {
        if (!set) {
            continue;
        }
        for (auto it = set->inFlight.begin(); it != set->inFlight.end();) {
            if (std::ranges::find(wanted, it->first) == wanted.end()) {
                dropped.push_back(it->second);
                it = set->inFlight.erase(it);
            } else {
                ++it;
            }
        }
    }
    return dropped;
}

void TileStore::forgetRequests() {
    m_shown.inFlight.clear();
    if (m_next) {
        m_next->inFlight.clear();
    }
}

void TileStore::arrived(TileFormat format, const TileKey& key, QImage image) {
    if (Set* set = find(format)) {
        set->inFlight.erase(key);
        set->rough.erase(key);
        set->pending.insert_or_assign(key, std::move(image));
    }
}

void TileStore::failed(TileFormat format, const TileKey& key) {
    if (Set* set = find(format)) {
        set->inFlight.erase(key);
        set->failed.insert(key);
    }
}

void TileStore::cancelled(TileFormat format, const TileKey& key) {
    if (Set* set = find(format)) {
        set->inFlight.erase(key);
    }
}

std::vector<TileStore::Upload> TileStore::takeUploads(qint64 budget, bool& more) {
    std::vector<Upload> result;
    more = false;
    for (Set* set : {&m_shown, m_next ? &*m_next : nullptr}) {
        if (!set) {
            continue;
        }
        auto it = set->pending.begin();
        for (; it != set->pending.end() && budget > 0; it = set->pending.erase(it)) {
            budget -= it->second.sizeInBytes();
            result.push_back({set->format, it->first, std::move(it->second)});
        }
        more = more || it != set->pending.end();
    }
    return result;
}

void TileStore::uploaded(TileFormat format, const TileKey& key) {
    if (Set* set = find(format)) {
        set->uploaded.insert(key);
    }
}

void TileStore::evicted(TileFormat format, const TileKey& key) {
    if (Set* set = find(format)) {
        set->uploaded.erase(key);
    }
}

bool TileStore::texturesLost() {
    const bool had = !m_shown.uploaded.empty() || (m_next && !m_next->uploaded.empty());
    m_shown.uploaded.clear();
    if (m_next) {
        m_next->uploaded.clear();
    }
    return had;
}

}  // namespace iv
