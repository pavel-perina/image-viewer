#include "core/formats/raw_container.h"

#include <algorithm>
#include <span>

#include "core/metadata/exif_directories.h"

namespace iv::raw {

namespace {

constexpr std::uint64_t kMaxJpegBytes = 256u << 20;
constexpr std::size_t kMaxEntries = 1024;
constexpr std::uint64_t kMaxValueBytes = 64u << 10;
constexpr std::size_t kMaxBlockBytes = 1u << 20;

enum Tag : std::uint32_t { ExifIfd = 0x8769, GpsIfd = 0x8825, MakerNote = 0x927C, InteropIfd = 0xA005 };

std::uint64_t unitOf(std::uint32_t type) {
    switch (type) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: case 13: return 4;
    case 5: case 10: case 12: return 8;
    default: return 0;
    }
}

void put(Bytes& bytes, std::uint32_t value, unsigned width, bool little) {
    for (unsigned i = 0; i < width; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * (little ? i : width - 1 - i))));
    }
}

}  // namespace

RawFile::RawFile(const std::filesystem::path& path) : m_stream(path, std::ios::binary) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    m_size = error ? 0 : size;
}

Bytes RawFile::read(std::uint64_t at, std::uint64_t length) {
    if (at > m_size || length > m_size - at) {
        return {};
    }
    Bytes bytes(static_cast<std::size_t>(length));
    m_stream.clear();
    m_stream.seekg(static_cast<std::streamoff>(at));
    m_stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length));
    return m_stream.gcount() == static_cast<std::streamsize>(length) ? bytes : Bytes();
}

std::uint32_t readNumber(const Bytes& bytes, std::size_t at, unsigned width, bool little) {
    std::uint32_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        result |= static_cast<std::uint32_t>(bytes[at + i]) << (8 * (little ? i : width - 1 - i));
    }
    return result;
}

std::optional<EmbeddedJpeg> probeJpeg(RawFile& file, std::uint64_t at, std::uint64_t length) {
    if (length < 4 || length > kMaxJpegBytes || at > file.size() || length > file.size() - at) {
        return std::nullopt;
    }
    if (file.read(at, 2) != Bytes{0xFF, 0xD8}) {
        return std::nullopt;
    }
    EmbeddedJpeg jpeg{at, length, {}, {}};
    for (std::uint64_t pos = 2; pos + 4 <= length;) {
        const Bytes head = file.read(at + pos, 4);
        if (head.size() != 4 || head[0] != 0xFF) {
            return std::nullopt;
        }
        if (head[1] == 0xFF) {  // padding
            ++pos;
            continue;
        }
        const unsigned marker = head[1];
        const std::uint64_t segment = static_cast<std::uint64_t>(head[2] << 8 | head[3]);
        if (segment < 2 || pos + 2 + segment > length || marker == 0xDA || marker == 0xD9) {
            return std::nullopt;
        }
        if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
            const Bytes frame = file.read(at + pos + 4, 5);
            if (frame.size() != 5 || frame[0] != 8) {
                return std::nullopt;
            }
            jpeg.size = {frame[3] << 8 | frame[4], frame[1] << 8 | frame[2]};
            return jpeg.size.width > 0 && jpeg.size.height > 0 ? std::optional(std::move(jpeg)) : std::nullopt;
        }
        if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            return std::nullopt;
        }
        if (marker == 0xE1 && jpeg.exif.empty()) {
            const Bytes data = file.read(at + pos + 4, segment - 2);
            if (parseExif(data).present) {
                const auto tiff = exifTiffStructure(data);
                jpeg.exif.assign(tiff.begin(), tiff.end());
            }
        }
        pos += 2 + segment;
    }
    return std::nullopt;
}

ExifBlock::ExifBlock(bool little) : m_little(little), m_out{little ? std::uint8_t{'I'} : std::uint8_t{'M'}} {
    m_out.push_back(m_out.front());
    put(m_out, 42, 2, little);
    put(m_out, 0, 4, little);
}

std::vector<ExifBlock::Entry> ExifBlock::read(RawFile& file, std::uint64_t base, std::uint64_t at, int depth) {
    std::vector<Entry> entries;
    const Bytes countBytes = file.read(base + at, 2);
    const std::size_t count = countBytes.size() == 2 ? readNumber(countBytes, 0, 2, m_little) : 0;
    const Bytes bytes = file.read(base + at + 2, count * 12);
    if (count == 0 || count > kMaxEntries || bytes.size() != count * 12) {
        return entries;
    }
    for (std::size_t e = 0; e < bytes.size(); e += 12) {
        Entry entry{readNumber(bytes, e, 2, m_little), readNumber(bytes, e + 2, 2, m_little), readNumber(bytes, e + 4, 4, m_little), {}};
        const std::uint32_t value = readNumber(bytes, e + 8, 4, m_little);
        if (entry.tag == ExifIfd || entry.tag == GpsIfd || entry.tag == InteropIfd) {
            if (depth < 2) {
                entries.push_back(link(entry.tag, read(file, base, value, depth + 1)));
            }
            continue;
        }
        const std::uint64_t length = unitOf(entry.type) * entry.count;
        if (entry.tag == MakerNote || length == 0 || length > kMaxValueBytes || m_out.size() > kMaxBlockBytes) {
            continue;
        }
        if (length <= 4) {
            const auto inside = bytes.begin() + static_cast<std::ptrdiff_t>(e + 8);
            entry.value.assign(inside, inside + static_cast<std::ptrdiff_t>(length));
        } else {
            entry.value = file.read(base + value, length);
        }
        if (entry.value.size() == length) {
            entries.push_back(std::move(entry));
        }
    }
    return entries;
}

ExifBlock::Entry ExifBlock::number(std::uint32_t tag, std::uint32_t type, std::uint32_t value) const {
    Entry entry{tag, type, 1, {}};
    put(entry.value, value, static_cast<unsigned>(unitOf(type)), m_little);
    return entry;
}

ExifBlock::Entry ExifBlock::link(std::uint32_t tag, std::vector<Entry> entries) { return number(tag, 4, write(std::move(entries))); }

std::uint32_t ExifBlock::write(std::vector<Entry> entries) {
    std::ranges::stable_sort(entries, {}, &Entry::tag);
    Bytes directory;
    put(directory, static_cast<std::uint32_t>(entries.size()), 2, m_little);
    for (const Entry& entry : entries) {
        put(directory, entry.tag, 2, m_little);
        put(directory, entry.type, 2, m_little);
        put(directory, entry.count, 4, m_little);
        if (entry.value.size() <= 4) {
            directory.insert(directory.end(), entry.value.begin(), entry.value.end());
            directory.resize(directory.size() + 4 - entry.value.size());
        } else {
            put(directory, static_cast<std::uint32_t>(m_out.size()), 4, m_little);
            m_out.insert(m_out.end(), entry.value.begin(), entry.value.end());
            m_out.resize((m_out.size() + 1) / 2 * 2);
        }
    }
    put(directory, 0, 4, m_little);
    const auto at = static_cast<std::uint32_t>(m_out.size());
    m_out.insert(m_out.end(), directory.begin(), directory.end());
    return at;
}

Bytes ExifBlock::finish(std::vector<Entry> entries) {
    const std::uint32_t first = write(std::move(entries));
    return ExifDirectories::pageExif(m_out, first);
}

}  // namespace iv::raw
