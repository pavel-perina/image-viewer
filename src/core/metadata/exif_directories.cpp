#include "core/metadata/exif_directories.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>
#include <string_view>

namespace iv {

namespace {

constexpr unsigned kExifIfd = 0x8769;
constexpr unsigned kGpsIfd = 0x8825;
constexpr unsigned kDateOriginal = 0x9003;
constexpr unsigned kOffsetOriginal = 0x9011;
constexpr unsigned kXmp = 700;
constexpr unsigned kInteropIfd = 0xa005;
constexpr unsigned kStripOffsets = 273;
constexpr unsigned kStripByteCounts = 279;
constexpr unsigned kThumbnailOffset = 513;
constexpr unsigned kThumbnailLength = 514;

const std::vector<std::uint8_t> kEmptyExif{'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0};

bool descriptiveTag(unsigned tag) {
    switch (tag) {
    case 269:  // DocumentName
    case 270:  // ImageDescription
    case 271:  // Make
    case 272:  // Model
    case 285:  // PageName
    case 305:  // Software
    case 306:  // DateTime
    case 315:  // Artist
    case 316:  // HostComputer
    case 33432:  // Copyright
    case 33723:  // IPTC
    case 34377:  // Photoshop image resources
    case kXmp:
        return true;
    default:
        return false;
    }
}

// What a page's own camera tags are, besides the pointers to its EXIF and GPS directories.
bool cameraTag(unsigned tag) {
    switch (tag) {
    case 270:  // ImageDescription
    case 271:  // Make
    case 272:  // Model
    case 305:  // Software
    case 306:  // DateTime
    case 315:  // Artist
    case 316:  // HostComputer
    case 33432:  // Copyright
        return true;
    default:
        return false;
    }
}

// The density of the pixels, kept with the EXIF so that a resize can scale it and a TIFF saved
// from any format can give it.
bool resolutionTag(unsigned tag) { return tag == 282 || tag == 283 || tag == 296; }
bool pageExifTag(unsigned tag) {
    return cameraTag(tag) || resolutionTag(tag) || tag == 274 || tag == kExifIfd || tag == kGpsIfd;
}
bool notMakerNote(unsigned tag) { return tag != 0x927c; }
// What EXIF in a TIFF holds: not the tags for JPEG alone, which a TIFF's own tags say better.
bool tiffExifTag(unsigned tag) {
    switch (tag) {
    case 0x927c:  // MakerNote
    case 0x9101:  // ComponentsConfiguration
    case 0x9102:  // CompressedBitsPerPixel
    case 0xa002:  // PixelXDimension
    case 0xa003:  // PixelYDimension
    case kInteropIfd:
        return false;
    default:
        return true;
    }
}

void put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t n, bool little) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[at + (little ? i : 3 - i)] = static_cast<std::uint8_t>(n >> (8 * i));
    }
}

bool validDate(std::string_view text) {
    const auto number = [&](std::size_t at, std::size_t digits) {
        unsigned result = 0;
        for (const char c : text.substr(at, digits)) {
            result = 10 * result + static_cast<unsigned>(c - '0');
        }
        return result;
    };
    const std::chrono::year_month_day day{std::chrono::year(static_cast<int>(number(0, 4))),
                                          std::chrono::month(number(5, 2)), std::chrono::day(number(8, 2))};
    return day.ok() && number(11, 2) < 24 && number(14, 2) < 60 && number(17, 2) < 60;
}

}  // namespace

ExifDirectories::ExifDirectories(std::span<const std::uint8_t> bytes) : m_bytes(bytes) {
    if (bytes.size() < 8) {
        return;
    }
    m_little = bytes[0] == 'I' && bytes[1] == 'I';
    if (!m_little && !(bytes[0] == 'M' && bytes[1] == 'M')) {
        return;
    }
    const auto version = number(2, 2);
    m_valid = version == 42;
    if (version == 43 && bytes.size() >= 16 && number(4, 2) == 8 && number(6, 2) == 0) {
        m_valid = true;
        m_pointerSize = 8;
        m_countSize = 8;
        m_entrySize = 20;
    }
}

bool ExifDirectories::fits(std::uint64_t at, std::uint64_t length) const {
    return at <= m_bytes.size() && length <= m_bytes.size() - at;
}

std::uint64_t ExifDirectories::number(std::size_t at, unsigned width) const {
    std::uint64_t n = 0;
    if (fits(at, width)) {
        for (unsigned i = 0; i < width; ++i) {
            n |= std::uint64_t(m_bytes[at + (m_little ? i : width - i - 1)]) << (8 * i);
        }
    }
    return n;
}

void ExifDirectories::put(std::vector<std::uint8_t>& bytes, std::size_t at, unsigned width, std::uint64_t n) const {
    for (unsigned i = 0; i < width; ++i) {
        bytes[at + (m_little ? i : width - i - 1)] = static_cast<std::uint8_t>(n >> (8 * i));
    }
}

Result<ExifDirectories::Directory> ExifDirectories::directory(std::size_t link, bool header) const {
    unsigned width = m_pointerSize;
    if (!header) {
        const auto type = number(link - 2 - m_pointerSize, 2);
        const auto count = number(link - m_pointerSize, m_pointerSize);
        if (count != 1 || (type != 4 && type != 13 && (m_pointerSize != 8 || (type != 16 && type != 18)))) {
            return std::unexpected("invalid TIFF directory pointer");
        }
        width = type == 4 || type == 13 ? 4 : 8;
    }
    const auto offset = number(link, width);
    if (offset == 0 && fits(link, width)) {
        return Directory{link, 0, 0, 0};
    }
    return directoryAt(offset, link);
}

Result<ExifDirectories::Directory> ExifDirectories::directoryAt(std::uint64_t offset, std::size_t link) const {
    const auto count = number(static_cast<std::size_t>(offset), m_countSize);
    if (offset < m_pointerSize * 2 || count > 65535 ||
        !fits(offset, m_countSize + count * m_entrySize + m_pointerSize)) {
        return std::unexpected("invalid TIFF directory");
    }
    const auto at = static_cast<std::size_t>(offset);
    return Directory{link, at, static_cast<std::size_t>(count), at + m_countSize + static_cast<std::size_t>(count) * m_entrySize};
}

Result<ExifDirectories::Directory> ExifDirectories::pageDirectory(int page) const {
    if (!m_valid || page < 0) {
        return std::unexpected("invalid TIFF header or page");
    }
    auto dir = directory(m_pointerSize, true);
    std::set<std::size_t> visited;
    for (int index = 0; dir && dir->offset; ++index) {
        if (!visited.insert(dir->offset).second) {
            return std::unexpected("cyclic TIFF page chain");
        }
        if (index == page) {
            return dir;
        }
        dir = directory(dir->end, true);
    }
    return std::unexpected(dir ? "TIFF page is missing" : dir.error());
}

std::size_t ExifDirectories::find(const Directory& dir, unsigned tag) const {
    for (std::size_t i = 0; i < dir.count; ++i) {
        const auto at = dir.offset + m_countSize + i * m_entrySize;
        if (number(at, 2) == tag) {
            return at;
        }
    }
    return 0;
}

Result<std::span<const std::uint8_t>> ExifDirectories::value(std::size_t entry) const {
    constexpr unsigned widths[]{0,1,1,2,4,8,1,1,2,4,8,4,8,4,0,0,8,8,8};
    const auto type = number(entry + 2, 2);
    const auto count = number(entry + 4, m_pointerSize);
    const auto width = type < std::size(widths) ? widths[type] : 0;
    if (width == 0 || count > m_bytes.size() / width) {
        return std::unexpected("invalid TIFF tag type or size");
    }
    const auto length = count * width;
    const auto slot = entry + 4 + m_pointerSize;
    const auto at = length <= m_pointerSize ? slot : number(slot, m_pointerSize);
    if ((length > m_pointerSize && at < 2 * m_pointerSize) || !fits(at, length)) {
        return std::unexpected("invalid TIFF tag offset");
    }
    return m_bytes.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(length));
}

Result<std::vector<std::uint8_t>> ExifDirectories::copyEntry(std::size_t entry, std::vector<std::uint8_t>& to,
                                                             bool (*keep)(unsigned), int depth) const {
    const auto raw = m_bytes.subspan(entry, m_entrySize);
    std::vector<std::uint8_t> copy(raw.begin(), raw.end());
    const auto tag = number(entry, 2);
    if (tag == kExifIfd || tag == kGpsIfd || tag == kInteropIfd) {
        const auto sub = directory(entry + 8);
        if (!sub) {
            return std::unexpected(sub.error());
        }
        const auto at = copyDirectory(*sub, to, keep, depth + 1);
        if (!at) {
            return std::unexpected(at.error());
        }
        put32(copy, 8, static_cast<std::uint32_t>(*at), m_little);
        return copy;
    }
    const auto value = this->value(entry);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (value->size() > 4) {
        to.resize((to.size() + 1) / 2 * 2, 0);
        if (to.size() + value->size() > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected("TIFF file is too large for EXIF");
        }
        put32(copy, 8, static_cast<std::uint32_t>(to.size()), m_little);
        to.insert(to.end(), value->begin(), value->end());
    }
    return copy;
}

Result<std::size_t> ExifDirectories::copyDirectory(const Directory& dir, std::vector<std::uint8_t>& to,
                                                   bool (*keep)(unsigned), int depth) const {
    if (depth > 4 || m_pointerSize != 4) {
        return std::unexpected("EXIF directories nest too deep or are BigTIFF");
    }
    std::vector<std::vector<std::uint8_t>> entries;
    for (std::size_t i = 0; i < dir.count; ++i) {
        const auto entry = dir.offset + m_countSize + i * m_entrySize;
        // A broken entry is left out rather than losing the rest.
        if (keep(static_cast<unsigned>(number(entry, 2)))) {
            if (auto copy = copyEntry(entry, to, keep == pageExifTag ? notMakerNote : keep, depth)) {
                entries.push_back(std::move(*copy));
            }
        }
    }
    to.resize((to.size() + 1) / 2 * 2, 0);
    const auto start = to.size();
    to.resize(start + 2 + entries.size() * 12 + 4, 0);
    to[start + (m_little ? 0 : 1)] = static_cast<std::uint8_t>(entries.size());
    to[start + (m_little ? 1 : 0)] = static_cast<std::uint8_t>(entries.size() >> 8);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        std::ranges::copy(entries[i], to.begin() + static_cast<std::ptrdiff_t>(start + 2 + 12 * i));
    }
    return start;
}

std::vector<std::uint8_t> ExifDirectories::pageExif(std::span<const std::uint8_t> file, std::uint64_t directory) {
    const ExifDirectories source(file);
    const auto page = source.m_valid ? source.directoryAt(directory, 0) : Result<Directory>(std::unexpected(""));
    if (!page || source.m_pointerSize != 4 ||
        !(source.find(*page, kExifIfd) || source.find(*page, kGpsIfd) || source.find(*page, 271) ||
          source.find(*page, 282))) {
        return {};
    }
    std::vector<std::uint8_t> exif{file[0], file[1], 0, 0, 0, 0, 0, 0};
    exif[source.m_little ? 2 : 3] = 42;
    const auto at = source.copyDirectory(*page, exif, pageExifTag, 0);
    if (!at) {
        return {};
    }
    put32(exif, 4, static_cast<std::uint32_t>(*at), source.m_little);
    return exif;
}

Result<void> ExifDirectories::addToTiff(std::vector<std::uint8_t>& file, std::span<const std::uint8_t> exif) {
    const ExifDirectories from(exif);
    const auto fromPage = from.pageDirectory(0);
    if (!fromPage || from.m_pointerSize != 4) {
        return std::unexpected("EXIF to add is not understood");
    }
    std::vector<std::uint8_t> output = file;
    const ExifDirectories into(file);
    const auto page = into.pageDirectory(0);
    if (!page || into.m_pointerSize != 4 || into.m_little != from.m_little) {
        return std::unexpected("TIFF file to add EXIF to is not understood");
    }
    // The page's own entries first, then what the EXIF adds that the page lacks.
    std::vector<std::pair<unsigned, std::vector<std::uint8_t>>> entries;
    for (std::size_t i = 0; i < page->count; ++i) {
        const auto entry = page->offset + 2 + 12 * i;
        const auto raw = file.begin() + static_cast<std::ptrdiff_t>(entry);
        entries.emplace_back(static_cast<unsigned>(into.number(entry, 2)), std::vector<std::uint8_t>(raw, raw + 12));
    }
    // ImageJ gives the unit of its density in its description, which without the density the
    // source had would pair that unit with the page's default.
    const auto imageJ = [&](std::size_t entry) {
        const auto text = from.value(entry);
        const std::string_view start = text ? std::string_view(reinterpret_cast<const char*>(text->data()), text->size()) : "";
        return !from.find(*fromPage, 282) && start.starts_with("ImageJ=");
    };
    for (std::size_t i = 0; i < fromPage->count; ++i) {
        const auto entry = fromPage->offset + 2 + 12 * i;
        const auto tag = static_cast<unsigned>(from.number(entry, 2));
        const bool added = cameraTag(tag) || tag == kExifIfd || tag == kGpsIfd;
        if (added && !into.find(*page, tag) && !(tag == 270 && imageJ(entry))) {
            if (auto copy = from.copyEntry(entry, output, tiffExifTag, 0)) {
                entries.emplace_back(tag, std::move(*copy));
            }
        }
    }
    std::ranges::sort(entries, {}, &std::pair<unsigned, std::vector<std::uint8_t>>::first);
    output.resize((output.size() + 1) / 2 * 2, 0);
    const auto start = output.size();
    output.resize(start + 2 + entries.size() * 12 + 4, 0);
    into.put(output, start, 2, entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        std::ranges::copy(entries[i].second, output.begin() + static_cast<std::ptrdiff_t>(start + 2 + 12 * i));
    }
    into.put(output, start + 2 + 12 * entries.size(), 4, into.number(page->end, 4));
    if (start > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected("TIFF file is too large for EXIF");
    }
    into.put(output, 4, 4, start);
    file = std::move(output);
    return {};
}

std::optional<std::size_t> ExifDirectories::usedEnd() const {
    if (!m_valid) {
        return std::nullopt;
    }
    std::size_t end = 2 * m_pointerSize;
    std::set<std::size_t> visited;
    const auto number = [&](std::span<const std::uint8_t> value, std::size_t index, std::size_t width) {
        std::uint64_t n = 0;
        for (std::size_t i = 0; i < width; ++i) {
            n |= std::uint64_t(value[index * width + (m_little ? i : width - i - 1)]) << (8 * i);
        }
        return n;
    };
    // The numbers of an entry as offsets or lengths: SHORT, LONG or LONG8 only.
    const auto numbers = [&](std::size_t entry) -> std::optional<std::vector<std::uint64_t>> {
        const auto value = this->value(entry);
        const auto type = this->number(entry + 2, 2);
        const std::size_t width = type == 3 ? 2 : type == 4 || type == 13 ? 4 : type == 16 || type == 18 ? 8 : 0;
        if (!value || width == 0) {
            return std::nullopt;
        }
        std::vector<std::uint64_t> result(value->size() / width);
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = number(*value, i, width);
        }
        return result;
    };
    // Data reached by an offset in one entry and its length in another.
    const auto addData = [&](const Directory& dir, unsigned offsetTag, unsigned lengthTag) {
        const auto offsetEntry = find(dir, offsetTag);
        const auto lengthEntry = find(dir, lengthTag);
        if (!offsetEntry && !lengthEntry) {
            return true;
        }
        const auto offsets = offsetEntry ? numbers(offsetEntry) : std::nullopt;
        const auto lengths = lengthEntry ? numbers(lengthEntry) : std::nullopt;
        if (!offsets || !lengths || offsets->size() != lengths->size()) {
            return false;
        }
        for (std::size_t i = 0; i < offsets->size(); ++i) {
            if (!fits((*offsets)[i], (*lengths)[i])) {
                return false;
            }
            end = std::max<std::size_t>(end, (*offsets)[i] + (*lengths)[i]);
        }
        return true;
    };
    // Given itself to call, as GCC 14, which the AppImage is built with, refuses members of the
    // class in a lambda with an explicit this.
    const auto walk = [&](const auto& self, const Directory& dir) -> bool {
        if (!dir.offset) {
            return true;
        }
        if (!visited.insert(dir.offset).second) {
            return false;
        }
        end = std::max(end, dir.end + m_pointerSize);
        for (std::size_t i = 0; i < dir.count; ++i) {
            const auto entry = dir.offset + m_countSize + i * m_entrySize;
            const auto value = this->value(entry);
            if (!value) {
                return false;
            }
            if (value->size() > m_pointerSize) {
                end = std::max<std::size_t>(end, static_cast<std::size_t>(value->data() - m_bytes.data()) + value->size());
            }
            const auto tag = this->number(entry, 2);
            if (tag == kExifIfd || tag == kGpsIfd || tag == kInteropIfd) {
                const auto sub = directory(entry + 4 + m_pointerSize);
                if (!sub || !self(self, *sub)) {
                    return false;
                }
            }
        }
        return addData(dir, kThumbnailOffset, kThumbnailLength) && addData(dir, kStripOffsets, kStripByteCounts);
    };
    auto dir = directory(m_pointerSize, true);
    while (dir && dir->offset) {
        if (!walk(walk, *dir)) {
            return std::nullopt;
        }
        dir = directory(dir->end, true);
    }
    return dir ? std::optional<std::size_t>(end) : std::nullopt;
}

bool ExifDirectories::located(int page) const {
    const auto root = pageDirectory(page);
    if (!root) {
        return false;
    }
    const auto link = find(*root, kGpsIfd);
    if (!link) {
        return false;
    }
    const auto gps = directory(link + 4 + m_pointerSize);
    return gps && find(*gps, 2) && find(*gps, 4);
}

Result<CaptureTime> ExifDirectories::capture(int page) const {
    if (m_bytes.empty()) {
        return CaptureTime{};  // no EXIF, so no time
    }
    const auto root = pageDirectory(page);
    if (!root) {
        return std::unexpected(root.error());
    }
    const auto link = find(*root, kExifIfd);
    if (!link) {
        return CaptureTime{};
    }
    const auto exif = directory(link + 4 + m_pointerSize);
    if (!exif) {
        return std::unexpected(exif.error());
    }
    const auto text = [&](unsigned tag) -> Result<std::string> {
        const auto entry = find(*exif, tag);
        if (!entry) {
            return std::string{};
        }
        if (number(entry + 2, 2) != 2) {
            return std::unexpected("invalid EXIF text field");
        }
        const auto bytes = value(entry);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        return cleanExifText(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    };
    const auto date = text(kDateOriginal);
    const auto offset = text(kOffsetOriginal);
    if (!date || !offset) {
        return std::unexpected(!date ? date.error() : offset.error());
    }
    return CaptureTime{normalizeExifDate(*date), validCaptureOffset(*offset) ? *offset : std::string{}};
}

Result<bool> ExifDirectories::edit(std::vector<std::uint8_t>& bytes, const MetadataEdit& edit, int page, bool standalone) const {
    const bool adds = edit.operation == MetadataOperation::CaptureTime || edit.operation == MetadataOperation::SetLocation;
    if (m_bytes.empty() && adds) {
        const ExifDirectories blank(kEmptyExif);
        return blank.edit(bytes, edit, 0, false);
    }
    const auto root = pageDirectory(page);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (edit.operation == MetadataOperation::SetLocation) {
        const auto& at = edit.location;
        if (!std::isfinite(at.latitude) || !std::isfinite(at.longitude) || std::abs(at.latitude) > 90 ||
            std::abs(at.longitude) > 180 || (at.altitude && (!std::isfinite(*at.altitude) || std::abs(*at.altitude) > 1e6))) {
            return std::unexpected("invalid position");
        }
        if (find(*root, kGpsIfd)) {
            // Clear the old position first, so that it does not stay behind as unused bytes.
            std::vector<std::uint8_t> cleared;
            const auto removed = this->edit(cleared, {MetadataOperation::RemoveLocation, {}, edit.removeXmpLocation}, page, standalone);
            if (!removed) {
                return std::unexpected(removed.error());
            }
            if (!*removed) {
                cleared.assign(m_bytes.begin(), m_bytes.end());
            }
            const auto added = ExifDirectories(cleared).edit(bytes, edit, page, standalone);
            if (added && !*added) {
                bytes = std::move(cleared);
                return true;
            }
            return added;
        }
    }

    auto output = std::vector<std::uint8_t>(m_bytes.begin(), m_bytes.end());
    if (!standalone) {
        // EXIF in a JPEG has to fit a marker of 64 kB, which padding after the data would fill;
        // nothing points into it, so it goes before anything is appended.
        if (const auto end = usedEnd(); end && *end < output.size()) {
            output.resize(*end);
        }
    }
    const unsigned slot = 4 + m_pointerSize;
    const auto exifLink = find(*root, kExifIfd);
    const auto gpsLink = find(*root, kGpsIfd);
    const auto xmpEntry = find(*root, kXmp);
    using Entry = std::pair<unsigned, std::vector<std::uint8_t>>;
    const auto originalEntries = [&](const Directory& dir) {
        std::vector<Entry> entries;
        for (std::size_t i = 0; i < dir.count; ++i) {
            const auto at = dir.offset + m_countSize + i * m_entrySize;
            const auto raw = m_bytes.subspan(at, m_entrySize);
            entries.emplace_back(static_cast<unsigned>(number(at, 2)), std::vector<std::uint8_t>(raw.begin(), raw.end()));
        }
        return entries;
    };
    const auto align = [&] {
        const unsigned alignment = m_pointerSize == 8 ? 8 : 2;
        output.resize((output.size() + alignment - 1) / alignment * alignment, 0);
    };
    const auto appendDirectory = [&](std::vector<Entry>& entries, std::uint64_t next) -> Result<std::size_t> {
        std::ranges::sort(entries, {}, &Entry::first);
        align();
        const auto start = output.size();
        const auto size = m_countSize + entries.size() * m_entrySize + m_pointerSize;
        if (entries.size() > 65535 || (m_pointerSize == 4 && start + size > std::numeric_limits<std::uint32_t>::max())) {
            return std::unexpected("EXIF directory is too large");
        }
        output.resize(start + size, 0);
        put(output, start, m_countSize, entries.size());
        auto at = start + m_countSize;
        for (const auto& [tag, raw] : entries) {
            std::ranges::copy(raw, output.begin() + static_cast<std::ptrdiff_t>(at));
            at += m_entrySize;
        }
        put(output, at, m_pointerSize, next);
        return start;
    };
    const auto setEntry = [&](std::vector<Entry>& entries, unsigned tag, unsigned type, std::size_t count, std::uint64_t n) {
        std::erase_if(entries, [tag](const Entry& entry) { return entry.first == tag; });
        std::vector<std::uint8_t> raw(m_entrySize);
        put(raw, 0, 2, tag);
        put(raw, 2, 2, type);
        put(raw, 4, m_pointerSize, count);
        put(raw, slot, m_pointerSize, n);
        entries.emplace_back(tag, std::move(raw));
        return &entries.back().second;
    };
    const auto setText = [&](std::vector<Entry>& entries, unsigned tag, const std::string& text) {
        const auto length = text.size() + 1;
        if (length <= m_pointerSize) {
            auto* raw = setEntry(entries, tag, 2, length, 0);
            std::ranges::copy(text, raw->begin() + slot);
        } else {
            align();
            setEntry(entries, tag, 2, length, output.size());
            output.insert(output.end(), text.begin(), text.end());
            output.push_back(0);
        }
    };

    if (edit.operation == MetadataOperation::CaptureTime) {
        const auto old = capture(page);
        if (!old) {
            return std::unexpected(old.error());
        }
        if (*old == edit.capture) {
            return false;
        }
        auto date = edit.capture.dateTime;
        if (date.size() != 19) {
            return std::unexpected("invalid capture date");
        }
        date[4] = date[7] = ':';
        if (normalizeExifDate(date) != edit.capture.dateTime || !validDate(edit.capture.dateTime) ||
            (!edit.capture.offset.empty() && !validCaptureOffset(edit.capture.offset))) {
            return std::unexpected("invalid capture date or offset");
        }

        const auto exif = exifLink ? directory(exifLink + slot) : Result<Directory>(Directory{});
        if (!exif) {
            return std::unexpected(exif.error());
        }
        auto entries = originalEntries(*exif);
        setText(entries, kDateOriginal, date);
        if (!edit.capture.offset.empty()) {
            setText(entries, kOffsetOriginal, edit.capture.offset);
        } else {
            std::erase_if(entries, [](const Entry& entry) { return entry.first == kOffsetOriginal; });
        }
        const auto newExif = appendDirectory(entries, exif->offset ? number(exif->end, m_pointerSize) : 0);
        if (!newExif) {
            return std::unexpected(newExif.error());
        }
        auto rootEntries = originalEntries(*root);
        setEntry(rootEntries, kExifIfd, m_pointerSize == 8 ? 18 : 4, 1, *newExif);
        const auto newRoot = appendDirectory(rootEntries, number(root->end, m_pointerSize));
        if (!newRoot) {
            return std::unexpected(newRoot.error());
        }
        put(output, root->link, m_pointerSize, *newRoot);
    } else if (edit.operation == MetadataOperation::SetLocation) {
        // Degrees, minutes and seconds as rationals, the form every reader takes; seconds to a
        // ten-thousandth, a few millimetres on the ground.
        const auto rationals = [&](std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> values) {
            std::vector<std::uint8_t> data(values.size() * 8);
            std::size_t at = 0;
            for (const auto& [numerator, denominator] : values) {
                put(data, at, 4, numerator);
                put(data, at + 4, 4, denominator);
                at += 8;
            }
            return data;
        };
        const auto angle = [&](double degrees) {
            const auto tenThousandths = static_cast<std::uint64_t>(std::llround(std::abs(degrees) * 3600 * 10000));
            const auto seconds = tenThousandths % (60 * 10000);
            const auto minutes = tenThousandths / (60 * 10000);
            return rationals({{static_cast<std::uint32_t>(minutes / 60), 1}, {static_cast<std::uint32_t>(minutes % 60), 1},
                              {static_cast<std::uint32_t>(seconds), 10000}});
        };
        const auto setData = [&](std::vector<Entry>& entries, unsigned tag, unsigned type, std::size_t count,
                                 const std::vector<std::uint8_t>& data) {
            if (data.size() <= m_pointerSize) {
                auto* raw = setEntry(entries, tag, type, count, 0);
                std::ranges::copy(data, raw->begin() + slot);
            } else {
                align();
                setEntry(entries, tag, type, count, output.size());
                output.insert(output.end(), data.begin(), data.end());
            }
        };
        const auto& at = edit.location;
        std::vector<Entry> gps;
        setData(gps, 0, 1, 4, {2, 3, 0, 0});  // the version, 2.3
        setText(gps, 1, at.latitude < 0 ? "S" : "N");
        setData(gps, 2, 5, 3, angle(at.latitude));
        setText(gps, 3, at.longitude < 0 ? "W" : "E");
        setData(gps, 4, 5, 3, angle(at.longitude));
        if (at.altitude) {
            setData(gps, 5, 1, 1, {static_cast<std::uint8_t>(*at.altitude < 0 ? 1 : 0)});
            setData(gps, 6, 5, 1, rationals({{static_cast<std::uint32_t>(std::llround(std::abs(*at.altitude) * 100)), 100}}));
        }
        const auto newGps = appendDirectory(gps, 0);
        if (!newGps) {
            return std::unexpected(newGps.error());
        }
        auto rootEntries = originalEntries(*root);
        setEntry(rootEntries, kGpsIfd, m_pointerSize == 8 ? 18 : 4, 1, *newGps);
        const auto newRoot = appendDirectory(rootEntries, number(root->end, m_pointerSize));
        if (!newRoot) {
            return std::unexpected(newRoot.error());
        }
        put(output, root->link, m_pointerSize, *newRoot);
    } else if (edit.operation == MetadataOperation::RemoveMetadata && !standalone) {
        const auto decoded = parseExif(m_bytes);
        if (decoded.orientation == Orientation::Normal && !decoded.adobeRgb) {
            bytes.clear();
            return true;
        }
        // Preserve the orientation and Adobe RGB interpretation of the encoded pixels.
        output.assign(kEmptyExif.begin(), kEmptyExif.end());
        output[0] = output[1] = m_little ? 'I' : 'M';
        put(output, 2, 2, 42);
        std::vector<Entry> entries;
        if (decoded.orientation != Orientation::Normal) {
            auto* raw = setEntry(entries, 0x0112, 3, 1, 0);
            put(*raw, slot, 2, static_cast<unsigned>(decoded.orientation));
        }
        if (decoded.adobeRgb) {
            std::vector<Entry> interop;
            setText(interop, 1, "R03");
            const auto interopAt = appendDirectory(interop, 0);
            if (!interopAt) {
                return std::unexpected(interopAt.error());
            }
            std::vector<Entry> exif;
            setEntry(exif, 0xa005, 4, 1, *interopAt);
            const auto exifAt = appendDirectory(exif, 0);
            if (!exifAt) {
                return std::unexpected(exifAt.error());
            }
            setEntry(entries, kExifIfd, 4, 1, *exifAt);
        }
        const auto start = appendDirectory(entries, 0);
        if (!start) {
            return std::unexpected(start.error());
        }
        put(output, 4, 4, *start);
    } else {
        const bool strip = edit.operation == MetadataOperation::RemoveMetadata;
        std::vector<std::pair<std::size_t, std::size_t>> erase;
        const auto eraseSpan = [&](std::span<const std::uint8_t> data) {
            if (!data.empty()) {
                erase.emplace_back(static_cast<std::size_t>(data.data() - m_bytes.data()), data.size());
            }
        };
        std::set<std::size_t> erasedDirectories;
        const auto eraseDirectory = [&](auto&& self, std::size_t entry, bool recurse) -> Result<void> {
            const auto dir = directory(entry + slot);
            if (!dir) {
                return std::unexpected(dir.error());
            }
            if (!dir->offset || !erasedDirectories.insert(dir->offset).second) {
                return {};
            }
            if (dir->offset == root->offset || number(dir->end, m_pointerSize)) {
                return std::unexpected("unexpected linked metadata directory");
            }
            for (std::size_t i = 0; i < dir->count; ++i) {
                const auto at = dir->offset + m_countSize + i * m_entrySize;
                if (recurse && number(at, 2) == 0xa005) {
                    if (const auto nested = self(self, at, false); !nested) {
                        return nested;
                    }
                }
                const auto data = value(at);
                if (!data) {
                    return std::unexpected(data.error());
                }
                eraseSpan(*data);
            }
            erase.emplace_back(dir->offset, dir->end - dir->offset + m_pointerSize);
            return {};
        };
        if (gpsLink) {
            if (const auto status = eraseDirectory(eraseDirectory, gpsLink, false); !status) {
                return std::unexpected(status.error());
            }
        }
        if (strip && exifLink) {
            if (const auto status = eraseDirectory(eraseDirectory, exifLink, true); !status) {
                return std::unexpected(status.error());
            }
        }

        const auto removes = [&](unsigned tag) {
            return tag == kGpsIfd || (strip && (tag == kExifIfd || descriptiveTag(tag)));
        };
        auto entries = originalEntries(*root);
        for (std::size_t i = 0; i < root->count; ++i) {
            const auto at = root->offset + m_countSize + i * m_entrySize;
            if (removes(static_cast<unsigned>(number(at, 2)))) {
                const auto data = value(at);
                if (!data) {
                    return std::unexpected(data.error());
                }
                if (data->size() > m_pointerSize) {
                    eraseSpan(*data);
                }
            }
        }
        std::erase_if(entries, [&](const Entry& entry) { return removes(entry.first); });
        std::vector<std::uint8_t> xmp;
        std::size_t xmpAt = 0;
        if (!strip && xmpEntry) {
            if (!edit.removeXmpLocation) {
                return std::unexpected("XMP location removal requires an XML reader");
            }
            const auto packet = value(xmpEntry);
            if (!packet) {
                return std::unexpected(packet.error());
            }
            const auto updated = edit.removeXmpLocation(*packet);
            if (!updated) {
                return std::unexpected(updated.error());
            }
            if (!std::ranges::equal(*updated, *packet)) {
                eraseSpan(*packet);
                xmp = *updated;
                if (!xmp.empty()) {
                    align();
                    xmpAt = output.size();
                    auto* raw = setEntry(entries, kXmp, 1, xmp.size(), xmp.size() > m_pointerSize ? xmpAt : 0);
                    if (xmp.size() <= m_pointerSize) {
                        std::ranges::copy(xmp, raw->begin() + slot);
                    } else {
                        output.insert(output.end(), xmp.begin(), xmp.end());
                    }
                } else {
                    std::erase_if(entries, [](const Entry& entry) { return entry.first == kXmp; });
                }
            }
        }

        if (entries.size() == root->count && erase.empty() && !gpsLink) {
            return false;
        }

        // Never erase any retained entry data or the image payload. TIFF's format allows tags
        // to share values, while bad offsets can point into strips, tiles, or another IFD.
        const auto intersectsErase = [&](std::size_t start, std::size_t length) {
            return std::ranges::any_of(erase, [&](const auto& range) {
                return length && range.second && start < range.first + range.second && range.first < start + length;
            });
        };
        std::set<std::size_t> protectedDirectories;
        const auto protect = [&](auto&& self, std::size_t offset, bool image, unsigned depth) -> Result<void> {
            if (!offset) {
                return {};
            }
            if (depth > 64 || erasedDirectories.contains(offset)) {
                return std::unexpected("metadata is shared with a retained TIFF directory");
            }
            if (!protectedDirectories.insert(offset).second) {
                return {};
            }
            const auto count = number(offset, m_countSize);
            const auto size = m_countSize + count * m_entrySize + m_pointerSize;
            if (count > 65535 || !fits(offset, size)) {
                return std::unexpected("invalid retained TIFF directory");
            }
            if (offset != root->offset && intersectsErase(offset, size)) {
                return std::unexpected("metadata overlaps a retained TIFF directory");
            }
            Directory dir{0, offset, static_cast<std::size_t>(count), offset + static_cast<std::size_t>(size) - m_pointerSize};
            const auto checkedValue = [&](unsigned tag) -> Result<std::span<const std::uint8_t>> {
                const auto field = find(dir, tag);
                return field ? value(field) : Result<std::span<const std::uint8_t>>(std::span<const std::uint8_t>{});
            };
            if (image) {
                for (const auto& [offsetTag, countTag] : {std::pair{273u, 279u}, {324u, 325u}, {513u, 514u}}) {
                    const auto offsets = checkedValue(offsetTag);
                    const auto lengths = checkedValue(countTag);
                    if (!offsets || !lengths) {
                        return std::unexpected("invalid TIFF image ranges");
                    }
                    if (offsets->empty() && lengths->empty()) {
                        continue;
                    }
                    const auto readArray = [&](std::span<const std::uint8_t> data, unsigned tag) {
                        return data.size() / std::max<std::uint64_t>(1, number(find(dir, tag) + 4, m_pointerSize));
                    };
                    const auto w1 = readArray(*offsets, offsetTag);
                    const auto w2 = readArray(*lengths, countTag);
                    if (!w1 || !w2 || w1 > 8 || w2 > 8 || offsets->size() / w1 != lengths->size() / w2) {
                        return std::unexpected("invalid TIFF strip, tile, or thumbnail size");
                    }
                    for (std::size_t i = 0; i < offsets->size() / w1; ++i) {
                        const auto a = number(static_cast<std::size_t>(offsets->data() - m_bytes.data()) + i * w1, static_cast<unsigned>(w1));
                        const auto n = number(static_cast<std::size_t>(lengths->data() - m_bytes.data()) + i * w2, static_cast<unsigned>(w2));
                        if (!fits(a, n) || intersectsErase(a, n)) {
                            return std::unexpected("metadata overlaps encoded image data");
                        }
                    }
                }
            }
            for (std::size_t i = 0; i < count; ++i) {
                const auto at = offset + m_countSize + i * m_entrySize;
                const auto tag = static_cast<unsigned>(number(at, 2));
                if (offset == root->offset && (removes(tag) || (tag == kXmp && xmpAt))) {
                    continue;
                }
                const auto data = value(at);
                if (!data || (!data->empty() && intersectsErase(static_cast<std::size_t>(data->data() - m_bytes.data()), data->size()))) {
                    return std::unexpected("metadata overlaps retained tag data");
                }
                if (tag == kExifIfd || tag == kGpsIfd || tag == 0xa005 || (image && tag == 330)) {
                    const auto width = data->size() / std::max<std::uint64_t>(1, number(at + 4, m_pointerSize));
                    if (width != 4 && width != 8) {
                        return std::unexpected("invalid TIFF directory pointer");
                    }
                    for (std::size_t index = 0; index < data->size(); index += width) {
                        const auto target = number(static_cast<std::size_t>(data->data() - m_bytes.data()) + index, static_cast<unsigned>(width));
                        if (const auto status = self(self, target, tag == 330, depth + 1); !status) {
                            return status;
                        }
                    }
                }
            }
            return self(self, number(dir.end, m_pointerSize), image, image ? depth : depth + 1);
        };
        if (const auto status = protect(protect, number(m_pointerSize, m_pointerSize), true, 0); !status) {
            return std::unexpected(status.error());
        }
        for (const auto& [start, length] : erase) {
            std::fill_n(output.begin() + static_cast<std::ptrdiff_t>(start), length, 0);
        }
        // Compact this directory in place so other TIFF directories still refer to it.
        const auto next = number(root->end, m_pointerSize);
        std::fill(output.begin() + static_cast<std::ptrdiff_t>(root->offset),
                  output.begin() + static_cast<std::ptrdiff_t>(root->end + m_pointerSize), 0);
        put(output, root->offset, m_countSize, entries.size());
        auto at = root->offset + m_countSize;
        for (const auto& [tag, raw] : entries) {
            std::ranges::copy(raw, output.begin() + static_cast<std::ptrdiff_t>(at));
            at += m_entrySize;
        }
        put(output, at, m_pointerSize, next);
    }

    if (std::ranges::equal(m_bytes, output)) {
        return false;
    }
    bytes = std::move(output);
    return true;
}

}  // namespace iv
