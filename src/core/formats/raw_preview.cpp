#include "core/formats/raw_preview.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "core/color/color.h"
#include "core/formats/jpeg_source.h"
#include "core/formats/raw_container.h"
#include "core/formats/tiff_source.h"
#include "core/util/file_groups.h"

namespace iv {

namespace {

using namespace raw;

constexpr std::string_view kRafMagic = "FUJIFILMCCD-RAW ";

// Fujifilm's file starts with a list of its parts, big-endian whatever the camera: the JPEG, which
// has the EXIF, and a directory of the sensor data's own tags, each a number, a length and a value.
RawContents readRaf(RawFile& file) {
    constexpr std::uint64_t kParts = 84;
    constexpr std::uint32_t kCroppedSize = 0x0111;  // height and width
    constexpr std::uint32_t kMaxTags = 256;
    RawContents found;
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
    if (!found.jpegs.empty()) {
        // Sensors with two kinds of photosites, as of the S5 Pro, count the rows of one kind.
        const Size shown = found.jpegs.front().size;
        const double flatter = static_cast<double>(found.fullSize.width) * shown.height /
                               std::max(static_cast<double>(found.fullSize.height) * shown.width, 1.0);
        if (flatter > 1.9 && flatter < 2.1) {
            found.fullSize.height *= 2;
        }
    }
    return found;
}

// The format by the first bytes: kRafMagic.size() of them are enough for any.
enum class Kind { TiffLike, Raf, Cr3, Crw };

std::optional<Kind> kindOf(std::span<const std::uint8_t> header) {
    const auto has = [&](std::size_t at, std::string_view text) {
        return header.size() >= at + text.size() && std::equal(text.begin(), text.end(), header.begin() + static_cast<std::ptrdiff_t>(at));
    };
    if (has(0, kRafMagic)) {
        return Kind::Raf;
    }
    if (has(4, "ftypcrx ")) {
        return Kind::Cr3;
    }
    if (has(0, "II") && has(6, "HEAPCCDR")) {
        return Kind::Crw;
    }
    // TIFF with another number: Panasonic, and Olympus.
    if (has(0, std::string_view("IIU\0", 4)) || has(0, "IIRO") || has(0, "IIRS") || has(0, "MMOR")) {
        return Kind::TiffLike;
    }
    return std::nullopt;
}

RawContents readContents(RawFile& file, const Bytes& header) {
    switch (kindOf(header).value_or(Kind::TiffLike)) {
    case Kind::Raf: return readRaf(file);
    case Kind::Cr3: return readCr3(file);
    case Kind::Crw: return readCrw(file, header);
    case Kind::TiffLike: break;
    }
    return readTiffLike(file, header);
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
    return kindOf(header) || (isTiff(header) && isRawFileName(path.filename().string()));
}

Result<RawPreview> readRawPreview(const std::filesystem::path& path) {
    RawFile file(path);
    if (!file.isOpen()) {
        return std::unexpected("cannot open file");
    }
    const Bytes header = file.read(0, kRafMagic.size());
    if (header.size() != kRafMagic.size()) {
        return std::unexpected("camera RAW file is cut short");
    }
    RawContents found = readContents(file, header);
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
        // The one of full size in newer Panasonics is bare, and so are Sony's and those in a DNG.
        const auto other = std::ranges::find_if(found.jpegs, [](const EmbeddedJpeg& jpeg) { return !jpeg.exif.empty(); });
        preview.exif = other != found.jpegs.end() ? other->exif : std::move(found.exif);
    }
    const std::string extension = path.extension().string();
    for (const char c : extension.empty() ? std::string_view("RAW") : std::string_view(extension).substr(1)) {
        preview.container += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    preview.orientation = found.orientation;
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
    if (!info.exif.hasOrientation && preview.orientation) {
        info.orientation = *preview.orientation;
    }
    info.stored.container = std::move(preview.container);
    info.stored.previewOf = preview.fullSize;
    return std::make_shared<RawPreviewSource>(std::move(*jpeg), std::move(info));
}

}  // namespace iv
