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

void TileStore::start(TileFormat format, std::vector<std::pair<TileKey, QImage>> preview, bool rough) {
    m_format = format;
    m_inFlight.clear();
    m_pending.clear();
    m_uploaded.clear();
    m_failed.clear();
    m_rough.clear();
    for (auto& [key, image] : preview) {
        m_pending.insert_or_assign(key, std::move(image));
        if (rough) {
            m_rough.insert(key);
        }
    }
}

std::vector<TileKey> TileStore::toRequest(std::span<const TileKey> wanted) const {
    std::vector<TileKey> result;
    for (const TileKey& key : wanted) {
        const bool missing = m_rough.contains(key) || (!m_uploaded.contains(key) && !m_pending.contains(key));
        if (missing && !m_inFlight.contains(key) && !m_failed.contains(key)) {
            result.push_back(key);
        }
    }
    return result;
}

void TileStore::requested(const TileKey& key, WorkQueue::TaskId task) { m_inFlight.insert_or_assign(key, task); }

std::vector<WorkQueue::TaskId> TileStore::dropRequests(std::span<const TileKey> wanted) {
    std::vector<WorkQueue::TaskId> dropped;
    for (auto it = m_inFlight.begin(); it != m_inFlight.end();) {
        if (std::ranges::find(wanted, it->first) == wanted.end()) {
            dropped.push_back(it->second);
            it = m_inFlight.erase(it);
        } else {
            ++it;
        }
    }
    return dropped;
}

void TileStore::arrived(const TileKey& key, QImage image) {
    m_inFlight.erase(key);
    m_rough.erase(key);
    m_pending.insert_or_assign(key, std::move(image));
}

void TileStore::failed(const TileKey& key) {
    m_inFlight.erase(key);
    m_failed.insert(key);
}

std::vector<TileStore::Upload> TileStore::takeUploads(qint64 budget, bool& more) {
    std::vector<Upload> result;
    auto it = m_pending.begin();
    for (; it != m_pending.end() && budget > 0; it = m_pending.erase(it)) {
        budget -= it->second.sizeInBytes();
        result.push_back({it->first, std::move(it->second)});
    }
    more = it != m_pending.end();
    return result;
}

bool TileStore::texturesLost() {
    const bool had = !m_uploaded.empty();
    m_uploaded.clear();
    return had;
}

}  // namespace iv
