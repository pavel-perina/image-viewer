#include "core/formats/raw_preview.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <optional>
#include <string_view>
#include <utility>

#include "core/color/color.h"
#include "core/formats/jpeg_source.h"
#include "core/formats/tiff_source.h"
#include "core/metadata/exif_directories.h"
#include "core/util/file_groups.h"

namespace iv {

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kMaxDirectories = 32;
constexpr std::size_t kMaxEntries = 1024;
constexpr std::size_t kMaxSubDirectories = 16;
constexpr std::uint64_t kMaxJpegBytes = 256u << 20;
// The tags and their values stand at the start, before the picture data.
constexpr std::uint64_t kTagBytes = 1u << 20;
constexpr std::uint32_t kRw2Magic = 0x55;
constexpr std::string_view kRafMagic = "FUJIFILMCCD-RAW ";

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
    StripByteCounts = 0x0117,
    SubIfds = 0x014A,
    JpegOffset = 0x0201,
    JpegLength = 0x0202,
    ExifIfd = 0x8769,
    PixelXDimension = 0xA002,
    PixelYDimension = 0xA003,
};

// Reads parts of a file. Everything is checked against its size, as the offsets are the file's word.
class File {
public:
    explicit File(const std::filesystem::path& path) : m_stream(path, std::ios::binary) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        m_size = error ? 0 : size;
    }

    bool isOpen() const { return m_stream.is_open(); }
    std::uint64_t size() const { return m_size; }

    // The bytes, or nothing if not all are there.
    Bytes read(std::uint64_t at, std::uint64_t length) {
        if (at > m_size || length > m_size - at) {
            return {};
        }
        Bytes bytes(static_cast<std::size_t>(length));
        m_stream.clear();
        m_stream.seekg(static_cast<std::streamoff>(at));
        m_stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length));
        return m_stream.gcount() == static_cast<std::streamsize>(length) ? bytes : Bytes();
    }

private:
    std::ifstream m_stream;
    std::uint64_t m_size = 0;
};

std::uint32_t readNumber(const Bytes& bytes, std::size_t at, unsigned width, bool little) {
    std::uint32_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        result |= static_cast<std::uint32_t>(bytes[at + i]) << (8 * (little ? i : width - 1 - i));
    }
    return result;
}

struct EmbeddedJpeg {
    std::uint64_t at = 0;
    std::uint64_t length = 0;
    Size size;
    Bytes exif;  // the TIFF structure
};

// What the JPEG at the place is, from its markers up to the frame. Nothing unless it can be shown:
// a DNG stores the RAW itself as a lossless JPEG, which has frames of other kinds.
std::optional<EmbeddedJpeg> probeJpeg(File& file, std::uint64_t at, std::uint64_t length) {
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

// Walks the directories of a RAW built as a TIFF, collecting the JPEGs in it.
class TiffWalk {
public:
    TiffWalk(File& file, bool little) : m_file(file), m_little(little) {}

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

    // Of the photo: inside the sensor's borders, else as EXIF says, else the largest picture stored.
    Size fullSize() const {
        const auto valid = [](Size size) { return size.width > 0 && size.height > 0; };
        return valid(m_bordered) ? m_bordered : valid(m_photo) ? m_photo : m_largest;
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

    void directory(std::uint64_t at) {
        const Bytes countBytes = m_file.read(at, 2);
        if (countBytes.size() != 2) {
            return;
        }
        const std::size_t count = number(countBytes, 0, 2);
        const Bytes bytes = m_file.read(at + 2, count * 12);
        if (count > kMaxEntries || bytes.size() != count * 12) {
            return;
        }
        std::vector<Entry> entries;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t e = i * 12;
            Entry entry{number(bytes, e, 2), number(bytes, e + 2, 2), number(bytes, e + 4, 4), 0, 0};
            const std::uint64_t unit = entry.type == 3 ? 2 : entry.type == 4 || entry.type == 13 ? 4 : 1;
            entry.value = number(bytes, e + 8, unit == 2 ? 2 : 4);
            entry.at = entry.count * unit <= 4 ? at + 2 + e + 8 : number(bytes, e + 8, 4);
            entries.push_back(entry);
        }
        const auto valueOf = [&](std::uint32_t tag) -> std::uint32_t {
            const auto entry = std::ranges::find(entries, tag, &Entry::tag);
            return entry != entries.end() && entry->count == 1 ? entry->value : 0;
        };
        const auto sizeOf = [&](std::uint32_t width, std::uint32_t height) {
            constexpr std::uint32_t kMaxEdge = 1u << 20;
            return width <= kMaxEdge && height <= kMaxEdge ? Size{static_cast<int>(width), static_cast<int>(height)} : Size{};
        };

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
        if (const Size photo = sizeOf(valueOf(PixelXDimension), valueOf(PixelYDimension)); photo.width > 0 && photo.height > 0) {
            m_photo = photo;
        }
        const Size picture = sizeOf(valueOf(ImageWidth), valueOf(ImageHeight));
        if (static_cast<std::int64_t>(picture.width) * picture.height >
            static_cast<std::int64_t>(m_largest.width) * m_largest.height) {
            m_largest = picture;
        }

        m_pending.push_back(valueOf(ExifIfd));
        if (const auto subs = std::ranges::find(entries, SubIfds, &Entry::tag); subs != entries.end()) {
            const std::size_t subCount = std::min<std::size_t>(subs->count, kMaxSubDirectories);
            const Bytes offsets = m_file.read(subs->at, subCount * 4);
            for (std::size_t i = 0; i + 4 <= offsets.size(); i += 4) {
                m_pending.push_back(number(offsets, i, 4));
            }
        }
        if (const Bytes next = m_file.read(at + 2 + count * 12, 4); next.size() == 4) {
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

    File& m_file;
    bool m_little;
    std::vector<std::uint64_t> m_pending;
    std::vector<std::uint64_t> m_visited;
    Size m_bordered;
    Size m_photo;
    Size m_largest;
};

// What a RAW file holds that matters here.
struct Found {
    std::vector<EmbeddedJpeg> jpegs;
    Size fullSize;
    Bytes exif;  // the RAW's own, when none of the JPEGs has any
};

// Fujifilm's file starts with a list of its parts, big-endian whatever the camera: the JPEG, which
// has the EXIF, and a directory of the sensor data's own tags, each a number, a length and a value.
Found readRaf(File& file) {
    constexpr std::uint64_t kParts = 84;
    constexpr std::uint32_t kCroppedSize = 0x0111;  // height and width
    constexpr std::uint32_t kMaxTags = 256;
    Found found;
    const Bytes parts = file.read(kParts, 16);
    if (parts.size() != 16) {
        return found;
    }
    if (auto jpeg = probeJpeg(file, readNumber(parts, 0, 4, false), readNumber(parts, 4, 4, false))) {
        found.jpegs.push_back(std::move(*jpeg));
    }
    std::uint64_t at = readNumber(parts, 8, 4, false);
    const Bytes count = file.read(at, 4);
    at += 4;
    for (std::uint32_t i = 0; count.size() == 4 && i < std::min(readNumber(count, 0, 4, false), kMaxTags); ++i) {
        const Bytes tag = file.read(at, 8);
        if (tag.size() != 8) {
            break;
        }
        const std::uint32_t length = readNumber(tag, 2, 2, false);
        if (readNumber(tag, 0, 2, false) == kCroppedSize && length == 4) {
            found.fullSize = {static_cast<int>(readNumber(tag, 6, 2, false)), static_cast<int>(readNumber(tag, 4, 2, false))};
            break;
        }
        at += 4 + length;
    }
    return found;
}

// The RAW's own tags as a block of EXIF.
Bytes ownExif(File& file, std::uint32_t firstDirectory, bool little) {
    Bytes tags = file.read(0, std::min(kTagBytes, file.size()));
    if (tags.size() < 8) {
        return {};
    }
    // RW2 has another number here, and is a TIFF otherwise.
    tags[little ? 2 : 3] = 42;
    tags[little ? 3 : 2] = 0;
    return ExifDirectories::pageExif(tags, firstDirectory);
}

Found readTiffLike(File& file, const Bytes& header) {
    const bool little = header[0] == 'I';
    const std::uint32_t first = readNumber(header, 4, 4, little);
    TiffWalk walk(file, little);
    walk.walk(first);
    Found found{std::move(walk.jpegs), walk.fullSize(), {}};
    if (std::ranges::all_of(found.jpegs, [](const EmbeddedJpeg& jpeg) { return jpeg.exif.empty(); })) {
        found.exif = ownExif(file, first, little);
    }
    return found;
}

bool isRaf(std::span<const std::uint8_t> header) {
    return header.size() >= kRafMagic.size() && std::equal(kRafMagic.begin(), kRafMagic.end(), header.begin());
}

// The JPEG as its source reads it, with what the RAW adds to its description.
class RawPreviewSource : public ImageSource {
public:
    RawPreviewSource(std::shared_ptr<ImageSource> jpeg, SubimageInfo info) : m_jpeg(std::move(jpeg)), m_info{std::move(info)} {}

    std::span<const SubimageInfo> subimages() const override { return m_info; }
    Result<ImageBuffer> readTile(const TileCoord& coord, std::stop_token stop) override {
        return m_jpeg->readTile(coord, std::move(stop));
    }
    Result<ImageBuffer> roughLevel(int subimage, Size size, const std::stop_token& stop) override {
        return m_jpeg->roughLevel(subimage, size, stop);
    }

private:
    std::shared_ptr<ImageSource> m_jpeg;
    std::array<SubimageInfo, 1> m_info;
};

}  // namespace

bool hasRawPreview(std::span<const std::uint8_t> header, const std::filesystem::path& path) {
    const bool rw2 = header.size() >= 4 && header[0] == 'I' && header[1] == 'I' && header[2] == kRw2Magic && header[3] == 0;
    return rw2 || isRaf(header) || (isTiff(header) && isRawFileName(path.filename().string()));
}

Result<RawPreview> readRawPreview(const std::filesystem::path& path) {
    File file(path);
    if (!file.isOpen()) {
        return std::unexpected("cannot open file");
    }
    const Bytes header = file.read(0, kRafMagic.size());
    if (header.size() != kRafMagic.size()) {
        return std::unexpected("camera RAW file is cut short");
    }
    Found found = isRaf(header) ? readRaf(file) : readTiffLike(file, header);
    const auto area = [](const EmbeddedJpeg& jpeg) { return static_cast<std::int64_t>(jpeg.size.width) * jpeg.size.height; };
    std::ranges::stable_sort(found.jpegs, std::ranges::greater(), area);
    if (found.jpegs.empty()) {
        return std::unexpected("camera RAW file without a preview");
    }

    RawPreview preview;
    const EmbeddedJpeg& largest = found.jpegs.front();
    preview.jpeg = file.read(largest.at, largest.length);
    if (preview.jpeg.empty()) {
        return std::unexpected("cannot read the preview");
    }
    if (largest.exif.empty()) {
        // The one of full size in newer Panasonics is bare, and so is Sony's.
        const auto other = std::ranges::find_if(found.jpegs, [](const EmbeddedJpeg& jpeg) { return !jpeg.exif.empty(); });
        preview.exif = other != found.jpegs.end() ? other->exif : std::move(found.exif);
    }
    const std::string extension = path.extension().string();
    for (const char c : extension.empty() ? std::string_view("RAW") : std::string_view(extension).substr(1)) {
        preview.container += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    preview.fullSize = found.fullSize;
    return preview;
}

Result<std::shared_ptr<ImageSource>> openRawPreview(RawPreview preview) {
    auto jpeg = openJpegSource(std::move(preview.jpeg));
    if (!jpeg) {
        return jpeg;
    }
    SubimageInfo info = (*jpeg)->subimages().front();
    if (!info.exif.present && !preview.exif.empty()) {
        info.exif = parseExif(preview.exif);
        info.orientation = info.exif.orientation;
        info.rawExif = std::move(preview.exif);
        if (info.iccProfile.empty() && info.exif.adobeRgb) {
            info.iccProfile = adobeRgbProfile();
        }
    }
    info.stored.container = std::move(preview.container);
    info.stored.previewOf = preview.fullSize;
    return std::make_shared<RawPreviewSource>(std::move(*jpeg), std::move(info));
}

}  // namespace iv
