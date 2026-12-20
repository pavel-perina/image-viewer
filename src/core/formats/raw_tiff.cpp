#include "core/formats/raw_container.h"

#include <algorithm>
#include <string_view>

namespace iv::raw {

namespace {

constexpr std::size_t kMaxDirectories = 32;
constexpr std::size_t kMaxEntries = 1024;
constexpr std::size_t kMaxSubDirectories = 16;

enum Tag : std::uint32_t {
    // Panasonic's own, in place of TIFF's.
    SensorTopBorder = 0x0004,
    SensorLeftBorder = 0x0005,
    SensorBottomBorder = 0x0006,
    SensorRightBorder = 0x0007,
    JpgFromRaw = 0x002E,
    JpgFromRaw2 = 0x0127,  // of full size, in newer cameras

    ImageWidth = 0x0100,
    ImageHeight = 0x0101,
    StripOffsets = 0x0111,
    OrientationTag = 0x0112,
    StripByteCounts = 0x0117,
    SubIfds = 0x014A,
    JpegOffset = 0x0201,
    JpegLength = 0x0202,
    ExifIfd = 0x8769,
    MakerNote = 0x927C,
    DefaultCropSize = 0xC620,

    // In Olympus's maker note, and in its directories.
    OlympusCameraSettings = 0x2020,
    OlympusImageProcessing = 0x2040,
    OlympusPreviewStart = 0x0101,
    OlympusPreviewLength = 0x0102,
    OlympusCropWidth = 0x0614,
    OlympusCropHeight = 0x0615,
    PixelXDimension = 0xA002,
    PixelYDimension = 0xA003,
};

// Walks the directories of a RAW built as a TIFF, collecting the JPEGs in it.
class TiffWalk {
public:
    TiffWalk(RawFile& file, bool little) : m_file(file), m_little(little) {}

    // True once every directory reached was visited.
    void walk(std::uint64_t first) {
        m_pending.push_back(first);
        while (!m_pending.empty() && m_visited.size() < kMaxDirectories) {
            const std::uint64_t at = m_pending.front();
            m_pending.erase(m_pending.begin());
            if (at != 0 && std::ranges::find(m_visited, at) == m_visited.end()) {
                m_visited.push_back(at);
                directory(at);
            }
        }
    }

    std::vector<EmbeddedJpeg> jpegs;

    std::optional<Orientation> orientation;  // as the first directory says

    // Of the photo: inside the sensor's borders, else as DNG crops it, else as EXIF says, else the
    // largest picture stored, which tells also when EXIF speaks of the preview.
    Size fullSize() const {
        const auto valid = [](Size size) { return size.width > 0 && size.height > 0; };
        return valid(m_bordered) ? m_bordered : valid(m_cropped) ? m_cropped : valid(m_photo) && m_photo.width >= m_largest.width / 2 ? m_photo : m_largest;
    }

private:
    struct Entry {
        std::uint32_t tag = 0;
        std::uint32_t type = 0;
        std::uint32_t count = 0;
        std::uint64_t at = 0;  // of the value
        std::uint32_t value = 0;
    };

    std::uint32_t number(const Bytes& bytes, std::size_t at, unsigned width) const {
        return readNumber(bytes, at, width, m_little);
    }

    // The entries of a directory, whose offsets and place count from the base. Nothing if damaged.
    std::vector<Entry> entriesAt(std::uint64_t base, std::uint64_t offset) const {
        const std::uint64_t at = base + offset;
        const Bytes countBytes = m_file.read(at, 2);
        if (countBytes.size() != 2) {
            return {};
        }
        const std::size_t count = number(countBytes, 0, 2);
        const Bytes bytes = m_file.read(at + 2, count * 12);
        if (count > kMaxEntries || bytes.size() != count * 12) {
            return {};
        }
        std::vector<Entry> entries;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t e = i * 12;
            Entry entry{number(bytes, e, 2), number(bytes, e + 2, 2), number(bytes, e + 4, 4), 0, 0};
            const std::uint64_t unit = entry.type == 3 ? 2 : entry.type == 4 || entry.type == 13 ? 4 : entry.type == 5 ? 8 : 1;
            entry.value = number(bytes, e + 8, unit == 2 ? 2 : 4);
            entry.at = entry.count * unit <= 4 ? at + 2 + e + 8 : base + number(bytes, e + 8, 4);
            entries.push_back(entry);
        }
        return entries;
    }

    static std::uint32_t valueIn(const std::vector<Entry>& entries, std::uint32_t tag) {
        const auto entry = std::ranges::find(entries, tag, &Entry::tag);
        return entry != entries.end() && entry->count == 1 ? entry->value : 0;
    }

    // Olympus keeps its larger JPEG behind the maker note, a TIFF structure of its own after a
    // signature, where every offset counts from the note's start.
    void olympusNote(std::uint64_t note) {
        constexpr std::string_view kOlympus{"OLYMPUS\0II\x03\0", 12};
        constexpr std::string_view kOmSystem{"OM SYSTEM\0\0\0II\x04\0", 16};
        const Bytes start = m_file.read(note, kOmSystem.size());
        const auto startsWith = [&](std::string_view signature) {
            return start.size() >= signature.size() && std::equal(signature.begin(), signature.end(), start.begin());
        };
        const std::size_t first = startsWith(kOmSystem) ? kOmSystem.size() : startsWith(kOlympus) ? kOlympus.size() : 0;
        if (first == 0 || !m_little) {
            return;
        }
        const auto entries = entriesAt(note, first);
        if (const std::uint32_t settings = valueIn(entries, OlympusCameraSettings)) {
            const auto inner = entriesAt(note, settings);
            if (const std::uint32_t preview = valueIn(inner, OlympusPreviewStart)) {
                add(note + preview, valueIn(inner, OlympusPreviewLength));
            }
        }
        if (const std::uint32_t processing = valueIn(entries, OlympusImageProcessing)) {
            const auto inner = entriesAt(note, processing);
            m_cropped = sizeOf(valueIn(inner, OlympusCropWidth), valueIn(inner, OlympusCropHeight));
        }
    }

    static Size sizeOf(std::uint32_t width, std::uint32_t height) {
        constexpr std::uint32_t kMaxEdge = 1u << 20;
        return width <= kMaxEdge && height <= kMaxEdge ? Size{static_cast<int>(width), static_cast<int>(height)} : Size{};
    }

    void directory(std::uint64_t at) {
        const std::vector<Entry> entries = entriesAt(0, at);
        if (entries.empty()) {
            return;
        }
        const auto valueOf = [&](std::uint32_t tag) { return valueIn(entries, tag); };

        for (const std::uint32_t tag : {JpgFromRaw, JpgFromRaw2}) {
            const auto entry = std::ranges::find(entries, tag, &Entry::tag);
            if (entry != entries.end()) {
                add(entry->at, entry->count);
            }
        }
        add(valueOf(JpegOffset), valueOf(JpegLength));
        add(valueOf(StripOffsets), valueOf(StripByteCounts));

        const std::uint32_t right = valueOf(SensorRightBorder);
        const std::uint32_t bottom = valueOf(SensorBottomBorder);
        if (right > valueOf(SensorLeftBorder) && bottom > valueOf(SensorTopBorder)) {
            m_bordered = sizeOf(right - valueOf(SensorLeftBorder), bottom - valueOf(SensorTopBorder));
        }
        if (const std::uint32_t turned = valueOf(OrientationTag); m_visited.size() == 1 && turned >= 1 && turned <= 8) {
            orientation = static_cast<Orientation>(turned);
        }
        if (const auto crop = std::ranges::find(entries, DefaultCropSize, &Entry::tag); crop != entries.end() && crop->count == 2) {
            const unsigned unit = crop->type == 3 ? 2 : crop->type == 5 ? 8 : 4;
            const Bytes pair = m_file.read(crop->at, 2 * unit);
            const auto edge = [&](std::size_t place) {
                const std::uint32_t whole = number(pair, place, unit == 2 ? 2 : 4);
                return unit == 8 ? whole / std::max(number(pair, place + 4, 4), 1u) : whole;
            };
            if (pair.size() == 2 * unit) {
                m_cropped = sizeOf(edge(0), edge(unit));
            }
        }
        if (const Size photo = sizeOf(valueOf(PixelXDimension), valueOf(PixelYDimension)); photo.width > 0 && photo.height > 0) {
            m_photo = photo;
        }
        const Size picture = sizeOf(valueOf(ImageWidth), valueOf(ImageHeight));
        if (static_cast<std::int64_t>(picture.width) * picture.height >
            static_cast<std::int64_t>(m_largest.width) * m_largest.height) {
            m_largest = picture;
        }

        if (const auto note = std::ranges::find(entries, MakerNote, &Entry::tag); note != entries.end() && note->count > 16) {
            olympusNote(note->at);
        }
        m_pending.push_back(valueOf(ExifIfd));
        if (const auto subs = std::ranges::find(entries, SubIfds, &Entry::tag); subs != entries.end()) {
            const std::size_t subCount = std::min<std::size_t>(subs->count, kMaxSubDirectories);
            const Bytes offsets = m_file.read(subs->at, subCount * 4);
            for (std::size_t i = 0; i + 4 <= offsets.size(); i += 4) {
                m_pending.push_back(number(offsets, i, 4));
            }
        }
        if (const Bytes next = m_file.read(at + 2 + entries.size() * 12, 4); next.size() == 4) {
            m_pending.push_back(number(next, 0, 4));
        }
    }

    void add(std::uint64_t at, std::uint64_t length) {
        if (at == 0 || length == 0) {
            return;
        }
        if (auto jpeg = probeJpeg(m_file, at, length)) {
            jpegs.push_back(std::move(*jpeg));
        }
    }

    RawFile& m_file;
    bool m_little;
    std::vector<std::uint64_t> m_pending;
    std::vector<std::uint64_t> m_visited;
    Size m_bordered;
    Size m_cropped;
    Size m_photo;
    Size m_largest;
};

}  // namespace

RawContents readTiffLike(RawFile& file, const Bytes& header) {
    const bool little = header[0] == 'I';
    const std::uint32_t first = readNumber(header, 4, 4, little);
    TiffWalk walk(file, little);
    walk.walk(first);
    ExifBlock exif(little);
    return {std::move(walk.jpegs), walk.fullSize(), walk.orientation, exif.finish(exif.read(file, 0, first))};
}

}  // namespace iv::raw
