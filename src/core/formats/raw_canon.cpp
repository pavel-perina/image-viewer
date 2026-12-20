#include "core/formats/raw_container.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <span>
#include <string>
#include <string_view>

namespace iv::raw {

namespace {

// CR3: boxes as in MP4, big-endian, each a length, a name and what it holds.

constexpr int kMaxBoxes = 512;
constexpr std::size_t kUuidSize = 16;
constexpr std::string_view kCanonUuid = "\x85\xc0\xb6\x87\x82\x0f\x11\xe0\x81\x11\xf4\xce\x46\x2b\x6a\x48";
constexpr std::string_view kPreviewUuid = "\xea\xf4\x2b\x5e\x1c\x98\x4b\x88\xb9\xfb\xb7\xdc\x40\x6e\x4d\x16";

bool startsWith(const Bytes& bytes, std::string_view text) {
    return bytes.size() >= text.size() && std::ranges::equal(text, std::span(bytes).first(text.size()), {}, [](char c) { return static_cast<std::uint8_t>(c); });
}

class Cr3 {
public:
    explicit Cr3(RawFile& file) : m_file(file) {}

    RawContents read() {
        boxes(0, m_file.size(), 0);
        // The tags of the first directory, EXIF and GPS are a TIFF structure each.
        RawContents contents{std::move(m_jpegs), {}, std::nullopt, {}};
        const Bytes header = m_tags[0] ? m_file.read(m_tags[0], 8) : Bytes();
        if (header.size() != 8) {
            return contents;
        }
        const bool little = header[0] == 'I';
        ExifBlock exif(little);
        const auto entriesOf = [&](std::uint64_t base) {
            const Bytes start = base ? m_file.read(base, 8) : Bytes();
            return start.size() == 8 && (start[0] == 'I') == little ? exif.read(m_file, base, readNumber(start, 4, 4, little))
                                                                    : std::vector<ExifBlock::Entry>();
        };
        auto entries = entriesOf(m_tags[0]);
        const auto shortOf = [&](std::uint32_t tag) -> std::uint32_t {
            const auto entry = std::ranges::find(entries, tag, &ExifBlock::Entry::tag);
            return entry != entries.end() && entry->type == 3 && entry->count == 1 ? readNumber(entry->value, 0, 2, little) : 0;
        };
        contents.fullSize = {static_cast<int>(shortOf(0x0100)), static_cast<int>(shortOf(0x0101))};
        if (const std::uint32_t turned = shortOf(0x0112); turned >= 1 && turned <= 8) {
            contents.orientation = static_cast<Orientation>(turned);
        }
        if (auto photo = entriesOf(m_tags[1]); !photo.empty()) {
            entries.push_back(exif.link(0x8769, std::move(photo)));
        }
        if (auto gps = entriesOf(m_tags[2]); !gps.empty()) {
            entries.push_back(exif.link(0x8825, std::move(gps)));
        }
        contents.exif = exif.finish(std::move(entries));
        return contents;
    }

private:
    void boxes(std::uint64_t at, std::uint64_t end, int depth) {
        while (depth < 8 && at < end && end - at >= 8 && m_count++ < kMaxBoxes) {
            const Bytes head = m_file.read(at, 8);
            if (head.size() != 8) {
                return;
            }
            std::uint64_t length = readNumber(head, 0, 4, false);
            std::uint64_t inside = at + 8;
            if (length == 1) {
                const Bytes longer = m_file.read(at + 8, 8);
                if (longer.size() != 8) {
                    return;
                }
                length = static_cast<std::uint64_t>(readNumber(longer, 0, 4, false)) << 32 | readNumber(longer, 4, 4, false);
                inside += 8;
            } else if (length == 0) {
                length = end - at;
            }
            if (length < inside - at || length > end - at) {
                return;
            }
            box(std::string(head.begin() + 4, head.end()), inside, at + length, depth);
            at += length;
        }
    }

    void box(std::string_view name, std::uint64_t at, std::uint64_t end, int depth) {
        if (name == "moov" || name == "mdia" || name == "minf" || name == "stbl") {
            boxes(at, end, depth + 1);
        } else if (name == "trak") {
            m_sampleSize = m_sampleAt = 0;
            boxes(at, end, depth + 1);
            // A track has one sample: the full JPEG, or the RAW data, which is not one.
            add(m_sampleAt, m_sampleSize);
        } else if (name == "uuid") {
            const Bytes uuid = m_file.read(at, kUuidSize);
            if (startsWith(uuid, kCanonUuid)) {
                boxes(at + kUuidSize, end, depth + 1);
            } else if (startsWith(uuid, kPreviewUuid)) {
                boxes(at + kUuidSize + 8, end, depth + 1);
            }
        } else if (name == "PRVW") {
            constexpr std::uint64_t kBeforeJpeg = 16;
            if (end - at > kBeforeJpeg) {
                add(at + kBeforeJpeg, end - at - kBeforeJpeg);
            }
        } else if (name == "CMT1" || name == "CMT2") {
            m_tags[name[3] - '1'] = at;
        } else if (name == "CMT4") {
            m_tags[2] = at;
        } else if (name == "stsz") {
            // Version and flags, the size all samples have or 0, their number, the size of each.
            if (const Bytes sizes = m_file.read(at, std::min<std::uint64_t>(end - at, 16)); sizes.size() >= 12) {
                const std::uint32_t common = readNumber(sizes, 4, 4, false);
                m_sampleSize = common ? common : sizes.size() == 16 ? readNumber(sizes, 12, 4, false) : 0;
            }
        } else if (name == "co64") {
            if (const Bytes offset = m_file.read(at, 16); offset.size() == 16 && end - at >= 16) {
                m_sampleAt = static_cast<std::uint64_t>(readNumber(offset, 8, 4, false)) << 32 | readNumber(offset, 12, 4, false);
            }
        }
    }

    void add(std::uint64_t at, std::uint64_t length) {
        if (at == 0 || length == 0) {
            return;
        }
        if (auto jpeg = probeJpeg(m_file, at, length)) {
            m_jpegs.push_back(std::move(*jpeg));
        }
    }

    RawFile& m_file;
    int m_count = 0;
    std::uint64_t m_tags[3] = {};  // of the first directory, EXIF, GPS
    std::uint64_t m_sampleSize = 0;
    std::uint64_t m_sampleAt = 0;
    std::vector<EmbeddedJpeg> m_jpegs;
};

// CRW: heaps within heaps, each with its directory at the end, whose last four bytes say where it
// starts. An entry is a tag, a length and a place in the heap, or eight bytes of value instead.

class Crw {
public:
    explicit Crw(RawFile& file) : m_file(file) {}

    RawContents read(std::uint32_t headerLength) {
        if (headerLength < m_file.size()) {
            heap(headerLength, m_file.size(), 0);
        }
        // There is no EXIF in the file, so the block is made of the few tags of Canon's that match.
        ExifBlock exif(true);
        std::vector<ExifBlock::Entry> entries;
        const auto text = [](std::uint32_t tag, std::string_view value) {
            ExifBlock::Entry entry{tag, 2, static_cast<std::uint32_t>(value.size() + 1), Bytes(value.begin(), value.end())};
            entry.value.push_back(0);
            return entry;
        };
        const std::string_view names(reinterpret_cast<const char*>(m_makeModel.data()), m_makeModel.size());
        if (const auto first = names.find('\0'); first != std::string_view::npos) {
            const auto model = names.substr(first + 1);
            entries.push_back(text(0x010F, names.substr(0, first)));
            entries.push_back(text(0x0110, model.substr(0, model.find('\0'))));
        }
        if (m_taken != 0) {
            // Seconds since 1970 of the camera's clock, whose zone is not told, as in EXIF.
            const std::chrono::sys_seconds taken{std::chrono::seconds(m_taken)};
            entries.push_back(exif.link(0x8769, {text(0x9003, std::format("{:%Y:%m:%d %H:%M:%S}", taken))}));
        }
        return {std::move(m_jpegs), m_size, m_orientation, exif.finish(std::move(entries))};
    }

private:
    void heap(std::uint64_t start, std::uint64_t end, int depth) {
        constexpr int kMaxDepth = 4;
        constexpr std::uint32_t kMaxEntries = 512;
        if (depth > kMaxDepth || end - start < 6) {
            return;
        }
        const Bytes last = m_file.read(end - 4, 4);
        if (last.size() != 4 || readNumber(last, 0, 4, true) > end - start - 6) {
            return;
        }
        const std::uint64_t directory = start + readNumber(last, 0, 4, true);
        const Bytes countBytes = m_file.read(directory, 2);
        const std::uint32_t count = countBytes.size() == 2 ? readNumber(countBytes, 0, 2, true) : 0;
        const Bytes entries = count <= kMaxEntries ? m_file.read(directory + 2, count * 10) : Bytes();
        for (std::size_t e = 0; e < entries.size(); e += 10) {
            const std::uint32_t tag = readNumber(entries, e, 2, true);
            const std::uint64_t length = readNumber(entries, e + 2, 4, true);
            const std::uint64_t offset = readNumber(entries, e + 6, 4, true);
            if ((tag & 0xC000) != 0 || offset > end - start || length > end - start - offset) {
                continue;  // the value is in the entry itself, and none of those matter here
            }
            const std::uint64_t at = start + offset;
            const std::uint32_t kind = tag & 0x3800;
            if (kind == 0x2800 || kind == 0x3000) {
                // Smaller than the heap it is in, so that a damaged file cannot go round.
                if (length < end - start) {
                    heap(at, at + length, depth + 1);
                }
            } else if (tag == 0x2007) {
                if (auto jpeg = probeJpeg(m_file, at, length)) {
                    m_jpegs.push_back(std::move(*jpeg));
                }
            } else if (tag == 0x080A) {
                m_makeModel = m_file.read(at, std::min<std::uint64_t>(length, 64));
            } else if (tag == 0x180E && length >= 4) {
                m_taken = readNumber(m_file.read(at, 4), 0, 4, true);
            } else if (tag == 0x1810 && length >= 16) {
                const Bytes info = m_file.read(at, 16);
                const auto edge = [&](std::size_t place) { return static_cast<int>(std::min(readNumber(info, place, 4, true), 1u << 20)); };
                m_size = {edge(0), edge(4)};
                switch (readNumber(info, 12, 4, true)) {
                case 0: m_orientation = Orientation::Normal; break;
                case 90: m_orientation = Orientation::Rotate90CW; break;
                case 180: m_orientation = Orientation::Rotate180; break;
                case 270: m_orientation = Orientation::Rotate270CW; break;
                default: break;
                }
            }
        }
    }

    RawFile& m_file;
    std::vector<EmbeddedJpeg> m_jpegs;
    Bytes m_makeModel;
    std::uint32_t m_taken = 0;
    Size m_size;
    std::optional<Orientation> m_orientation;
};

}  // namespace

RawContents readCr3(RawFile& file) { return Cr3(file).read(); }

RawContents readCrw(RawFile& file, const Bytes& header) { return Crw(file).read(readNumber(header, 2, 4, true)); }

}  // namespace iv::raw
