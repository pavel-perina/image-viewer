#include "core/metadata/metadata_edit.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <map>

#include <zlib.h>
#ifdef IV_HAVE_WEBP
#include <webp/decode.h>
#endif

#include "core/formats/legacy/byte_reader.h"
#ifdef IV_HAVE_JXL
#include "core/formats/jxl_source.h"
#endif
#include "core/metadata/exif_directories.h"
#include "core/metadata/xmp.h"

namespace iv {

namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

enum class Format { Jpeg, Png, WebP, Jxl, Tiff };
// Trailer: data after a JPEG's end that nothing points into and that cannot be read. It is
// kept with the time, and dropped when location or all metadata is removed.
// XmpExtension: one piece of a JPEG's extended XMP, the rest of a packet over 64 KB. Its link
// to the main packet is a digest of its own content, so editing the main packet keeps it.
enum class Kind { Keep, Exif, Xmp, OtherMetadata, CompressedExif, CompressedXmp, Trailer, XmpExtension };

constexpr std::string_view kExifId{"Exif\0\0", 6};
constexpr std::string_view kXmpExtended{"http://ns.adobe.com/xmp/extension/\0", 35};
constexpr std::string_view kPngXmp{"XML:com.adobe.xmp\0", 18};
constexpr std::array<std::uint8_t, 8> kPngSignature{137,80,78,71,13,10,26,10};
constexpr std::array<std::uint8_t, 12> kJxlSignature{0,0,0,12,'J','X','L',' ',13,10,135,10};
constexpr std::array<std::uint8_t, 20> kJxlFileType{0,0,0,20,'f','t','y','p','j','x','l',' ',0,0,0,0,'j','x','l',' '};

std::string_view string(View bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

bool starts(View bytes, std::string_view prefix) { return string(bytes).starts_with(prefix); }

// Some camera JPEGs append a settings record after EOI. Its known scalar fields hold no
// location, so it may stay when location is removed, unlike a trailer that cannot be read.
bool isCameraSettingsTrailer(View bytes) {
    auto text = string(bytes);
    constexpr std::string_view open = "<camera>";
    constexpr std::string_view close = "</camera>";
    if (text.size() <= open.size() + close.size() || !text.starts_with(open) || !text.ends_with(close)) {
        return false;
    }
    text.remove_prefix(open.size());
    text.remove_suffix(close.size());
    constexpr std::string_view fields[]{"appversion", "cameraid", "modeid", "flashoption", "sdId",
                                        "algorithm", "frame count", "luma", "aemode"};
    constexpr std::string_view valueChars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto setting = text.substr(0, comma);
        const auto equals = setting.find('=');
        if (equals == std::string_view::npos ||
            std::ranges::find(fields, setting.substr(0, equals)) == std::end(fields)) {
            return false;
        }
        const auto value = setting.substr(equals + 1);
        if (value.empty() || value.find_first_not_of(valueChars) != std::string_view::npos) {
            return false;
        }
        if (comma == std::string_view::npos) {
            return true;
        }
        text.remove_prefix(comma + 1);
    }
    return true;
}

void append(Bytes& out, View bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }
void append(Bytes& out, std::string_view value) { out.insert(out.end(), value.begin(), value.end()); }
void appendNumber(Bytes& out, std::uint64_t value, unsigned width, bool little = false) {
    for (unsigned i = 0; i < width; ++i) {
        const auto shift = 8 * (little ? i : width - 1 - i);
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

struct Part {
    Kind kind;
    View whole;
    View payload;
};

struct ImageParts {
    Format format;
    View prefix;
    std::vector<Part> parts;
    bool bareJxl = false;
    // Data whose positions or lengths an edit could break: JPEG XL reconstruction data, MPF,
    // or images and videos attached to a JPEG. Such a file is not edited.
    bool protectedData = false;
};

// XMP that describes items appended to the JPEG: a container (motion photos, depth), a
// motion photo's video counted from the end, or an HDR gain map. Dropping or moving what
// follows the image would break them.
bool describesAttachments(View xmp) {
    const auto text = string(xmp);
    for (const std::string_view mark : {"http://ns.google.com/photos/1.0/container/", "http://ns.adobe.com/hdr-gain-map/",
                                        "MicroVideo", "MotionPhoto"}) {
        if (text.find(mark) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

// An attached JPEG or an MP4 video, recognised by its signature anywhere in the trailer.
bool holdsAttachment(View tail) {
    const auto text = string(tail);
    return text.find("\xff\xd8\xff") != std::string_view::npos || text.find("ftyp") != std::string_view::npos;
}


std::string protectedProblem(Format format) {
    return format == Format::Jpeg ? "this JPEG has an attached image, video, or MPF index"
                                  : "this file contains JPEG reconstruction data";
}

Result<ImageParts> scan(View bytes) {
    if (bytes.size() >= 4 && (starts(bytes, "II") || starts(bytes, "MM"))) {
        return ImageParts{Format::Tiff, {}, {}};
    }
    if (bytes.size() >= 2 && bytes[0] == 0xff && bytes[1] == 0x0a) {
        return ImageParts{Format::Jxl, {}, {{Kind::Keep, bytes, bytes}}, true};
    }
    if (bytes.size() >= 2 && bytes[0] == 0xff && bytes[1] == 0xd8) {
        ImageParts image{Format::Jpeg, bytes.first(2), {}};
        std::size_t pos = 2;
        bool entropy = false;
        while (pos < bytes.size()) {
            const auto begin = pos;
            if (entropy) {
                // Copy the scan byte-for-byte, including stuffed FF and restart markers.
                while (pos < bytes.size()) {
                    if (bytes[pos++] != 0xff) {
                        continue;
                    }
                    std::size_t end = pos;
                    while (end < bytes.size() && bytes[end] == 0xff) {
                        ++end;
                    }
                    if (end == bytes.size()) {
                        return std::unexpected("incomplete JPEG scan");
                    }
                    if (bytes[end] != 0 && (bytes[end] < 0xd0 || bytes[end] > 0xd7)) {
                        --pos;
                        break;
                    }
                    pos = end + 1;
                }
                image.parts.push_back({Kind::Keep, bytes.subspan(begin, pos - begin), {}});
                entropy = false;
                continue;
            }
            if (bytes[pos++] != 0xff) {
                return std::unexpected("invalid JPEG marker");
            }
            while (pos < bytes.size() && bytes[pos] == 0xff) {
                ++pos;
            }
            if (pos == bytes.size()) {
                break;
            }
            const auto code = bytes[pos++];
            if (code == 0xd9) {
                image.parts.push_back({Kind::Keep, bytes.subspan(begin, pos - begin), {}});
                if (pos < bytes.size()) {
                    // Keep what MPF or XMP points into, or what holds an image or a video. Data
                    // nothing refers to may go with the metadata; only padding is plainly kept.
                    const auto tail = bytes.subspan(pos);
                    const bool padding = std::ranges::all_of(tail, [](auto byte) { return byte == 0 || byte == 0xff; });
                    image.protectedData |= !padding && holdsAttachment(tail);
                    const Kind kind = padding || image.protectedData ? Kind::Keep
                                      : isCameraSettingsTrailer(tail) ? Kind::OtherMetadata : Kind::Trailer;
                    image.parts.push_back({kind, tail, {}});
                }
                return image;
            }
            if (code == 0x01) {
                image.parts.push_back({Kind::Keep, bytes.subspan(begin, pos - begin), {}});
                continue;
            }
            ByteReader reader(bytes, pos);
            const auto length = reader.be16();
            if (length < 2 || length > bytes.size() - pos || code == 0 || (code >= 0xd0 && code <= 0xd8)) {
                return std::unexpected("invalid JPEG segment");
            }
            auto data = bytes.subspan(pos + 2, length - 2);
            pos += length;
            Kind kind = Kind::Keep;
            if (code == 0xe1 && starts(data, kExifId)) {
                kind = Kind::Exif;
                data = data.subspan(kExifId.size());
            } else if (code == 0xe1 && starts(data, kXmpJpegPrefix)) {
                kind = Kind::Xmp;
                data = data.subspan(kXmpJpegPrefix.size());
            } else if (code == 0xe1 && starts(data, kXmpExtended)) {
                kind = Kind::XmpExtension;
                data = data.subspan(kXmpExtended.size());
            } else if (code == 0xed || code == 0xfe) {
                kind = Kind::OtherMetadata;
            }
            if (code == 0xe2 && starts(data, std::string_view("MPF\0", 4))) {
                image.protectedData = true;  // its offsets refer to appended images
            }
            if (kind == Kind::Xmp || kind == Kind::XmpExtension) {
                image.protectedData |= describesAttachments(data);
            }
            image.parts.push_back({kind, bytes.subspan(begin, pos - begin), data});
            entropy = code == 0xda;
        }
        return std::unexpected("JPEG end marker is missing");
    }

    ImageParts image{Format::Png, {}, {}};
    unsigned header = 0;
    if (bytes.size() >= kPngSignature.size() && std::ranges::equal(bytes.first(kPngSignature.size()), kPngSignature)) {
        image.prefix = bytes.first(kPngSignature.size());
        header = 12;
    } else if (bytes.size() >= 12 && starts(bytes, "RIFF") && starts(bytes.subspan(8), "WEBP")) {
        ByteReader reader(bytes, 4);
        if (reader.le32() != bytes.size() - 8) {
            return std::unexpected("invalid WebP length");
        }
        image.format = Format::WebP;
        image.prefix = bytes.first(12);
        header = 8;
    } else if (bytes.size() >= kJxlSignature.size() && std::ranges::equal(bytes.first(kJxlSignature.size()), kJxlSignature)) {
        image.format = Format::Jxl;
        image.prefix = bytes.first(kJxlSignature.size());
        header = 8;
    } else {
        return std::unexpected("this image format does not support metadata editing");
    }

    for (std::size_t pos = image.prefix.size(); pos < bytes.size();) {
        if (bytes.size() - pos < header) {
            return std::unexpected("incomplete metadata container");
        }
        ByteReader reader(bytes, pos);
        auto name = image.format == Format::WebP ? string(reader.bytes(4)) : std::string_view{};
        std::uint64_t length = image.format == Format::WebP ? reader.le32() : reader.be32();
        if (image.format != Format::WebP) {
            name = string(reader.bytes(4));
        }
        unsigned dataAt = 8;
        if (image.format == Format::Jxl) {
            if (length == 1) {
                length = std::uint64_t(reader.be32()) << 32;
                length |= reader.be32();
                dataAt = 16;
            } else if (length == 0) {
                length = bytes.size() - pos;
            }
            if (reader.failed() || length < dataAt) {
                return std::unexpected("invalid JPEG XL box");
            }
            length -= dataAt;
        }
        const auto padding = image.format == Format::WebP ? length % 2 : image.format == Format::Png ? 4 : 0;
        if (length > bytes.size() - pos - dataAt || padding > bytes.size() - pos - dataAt - length) {
            return std::unexpected("invalid chunk length");
        }
        const auto size = static_cast<std::size_t>(dataAt + length + padding);
        auto data = bytes.subspan(pos + dataAt, static_cast<std::size_t>(length));
        Kind kind = Kind::Keep;
        if (name == "eXIf" || name == "EXIF") {
            kind = Kind::Exif;
            if (name == "EXIF" && starts(data, kExifId)) {
                data = data.subspan(kExifId.size());
            }
        } else if (name == "Exif") {
            ByteReader box(data);
            const auto at = box.be32();
            box.skip(at);
            if (box.failed()) {
                return std::unexpected("invalid JPEG XL EXIF box");
            }
            data = box.bytes(box.remaining());
            kind = Kind::Exif;
        } else if (name == "XMP " || name == "xml ") {
            kind = Kind::Xmp;
        } else if (name == "iTXt" && starts(data, kPngXmp)) {
            data = data.subspan(kPngXmp.size());
            if (data.size() < 4 || data[0] > 1 || data[1] != 0) {
                return std::unexpected("invalid PNG XMP text");
            }
            kind = data[0] ? Kind::CompressedXmp : Kind::Xmp;
            auto text = string(data).substr(2);
            for (int n = 0; n < 2; ++n) {
                const auto end = text.find('\0');
                if (end == std::string_view::npos) {
                    return std::unexpected("invalid PNG XMP text");
                }
                text.remove_prefix(end + 1);
            }
            data = data.last(text.size());
        } else if (name == "iTXt" || name == "tEXt" || name == "zTXt" || name == "tIME") {
            kind = Kind::OtherMetadata;
        } else if (name == "brob" && (starts(data, "Exif") || starts(data, "xml "))) {
            kind = starts(data, "Exif") ? Kind::CompressedExif : Kind::CompressedXmp;
        } else if (name == "jbrd") {
            image.protectedData = true;
        }
        image.parts.push_back({kind, bytes.subspan(pos, size), data});
        pos += size;
    }
    if (image.format == Format::Png &&
        (image.parts.empty() || !starts(image.parts.front().whole.subspan(4), "IHDR") ||
         !starts(image.parts.back().whole.subspan(4), "IEND"))) {
        return std::unexpected("invalid PNG chunk sequence");
    }
    return image;
}

Result<Bytes> inflateXmp(View compressed) {
    constexpr std::size_t kMaxPacket = 16 * 1024 * 1024;
    for (std::size_t size = 8192; size <= kMaxPacket; size *= 2) {
        Bytes output(size);
        auto length = static_cast<uLongf>(size);
        const int status = uncompress(output.data(), &length, compressed.data(), static_cast<uLong>(compressed.size()));
        if (status == Z_OK) {
            output.resize(length);
            return output;
        }
        if (status != Z_BUF_ERROR) {
            break;
        }
    }
    return std::unexpected("cannot read compressed PNG XMP");
}

// Puts a JPEG's extended XMP back together, one packet per digest. Each piece carries the
// digest, the packet's length and where the piece goes.
Result<std::vector<Bytes>> extendedXmp(const ImageParts& image) {
    struct Piece {
        std::uint32_t offset;
        View bytes;
    };
    struct Packet {
        std::uint32_t length;
        std::vector<Piece> pieces;
    };
    std::map<std::string_view, Packet> packets;
    for (const auto& part : image.parts) {
        if (part.kind != Kind::XmpExtension) {
            continue;
        }
        ByteReader reader(part.payload);
        const auto digest = string(reader.bytes(32));
        const auto length = reader.be32();
        const auto offset = reader.be32();
        const auto piece = reader.bytes(reader.remaining());
        if (reader.failed() || offset > length || piece.size() > length - offset) {
            return std::unexpected("invalid extended XMP");
        }
        auto& packet = packets.try_emplace(digest, Packet{length, {}}).first->second;
        if (packet.length != length) {
            return std::unexpected("invalid extended XMP");
        }
        packet.pieces.push_back({offset, piece});
    }
    std::vector<Bytes> result;
    for (auto& [digest, packet] : packets) {
        // Check the actual coverage before allocating space for the declared packet length.
        std::ranges::sort(packet.pieces, {}, &Piece::offset);
        std::size_t end = 0;
        for (const auto& piece : packet.pieces) {
            if (piece.offset != end) {
                return std::unexpected("invalid extended XMP piece offsets");
            }
            end += piece.bytes.size();
        }
        if (end != packet.length) {
            return std::unexpected("incomplete extended XMP");
        }
        auto& bytes = result.emplace_back();
        bytes.reserve(end);
        for (const auto& piece : packet.pieces) {
            append(bytes, piece.bytes);
        }
    }
    return result;
}

struct UnpackedMetadata {
    Bytes exif;
    Bytes xmp;
};

Result<UnpackedMetadata> unpackMetadata(ImageParts& image, [[maybe_unused]] View bytes, bool withXmp) {
    UnpackedMetadata unpacked;
    const auto count = [&](Kind kind) {
        return std::ranges::count(image.parts, kind, &Part::kind);
    };
    if (count(Kind::Exif) + count(Kind::CompressedExif) > 1 ||
        (withXmp && count(Kind::Xmp) + count(Kind::CompressedXmp) > 1)) {
        return std::unexpected("multiple EXIF or XMP blocks");
    }
    if (image.format == Format::Png && withXmp && count(Kind::CompressedXmp)) {
        auto decoded = inflateXmp(std::ranges::find(image.parts, Kind::CompressedXmp, &Part::kind)->payload);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        unpacked.xmp = std::move(*decoded);
    }
    if (image.format == Format::Jxl && (count(Kind::CompressedExif) || (withXmp && count(Kind::CompressedXmp)))) {
#ifdef IV_HAVE_JXL
        auto decoded = readJxlMetadataBoxes(bytes);
        if (!decoded || (count(Kind::CompressedExif) && decoded->exif.empty()) ||
            (withXmp && count(Kind::CompressedXmp) && decoded->xmp.empty())) {
            return std::unexpected("cannot read compressed JPEG XL metadata");
        }
        unpacked = {std::move(decoded->exif), std::move(decoded->xmp)};
#else
        return std::unexpected("JPEG XL support is unavailable");
#endif
    }
    // The caller owns these bytes until it has finished using the views into them.
    for (auto& part : image.parts) {
        if (part.kind == Kind::CompressedExif && !unpacked.exif.empty()) {
            part.kind = Kind::Exif;
            part.payload = unpacked.exif;
        } else if (part.kind == Kind::CompressedXmp && withXmp && !unpacked.xmp.empty()) {
            part.kind = Kind::Xmp;
            part.payload = unpacked.xmp;
        }
    }
    return unpacked;
}

Result<void> writePart(Bytes& out, Format format, Kind kind, View data) {
    const bool exif = kind == Kind::Exif;
    if (format == Format::Jpeg) {
        const auto prefix = exif ? kExifId : kXmpJpegPrefix;
        if (data.size() > 65533 - prefix.size()) {
            return std::unexpected("metadata exceeds the JPEG segment size limit");
        }
        appendNumber(out, 0xffe1, 2);
        appendNumber(out, data.size() + prefix.size() + 2, 2);
        append(out, prefix);
        append(out, data);
    } else if (format == Format::Png) {
        const auto textHeader = exif ? std::string_view{} : std::string_view{"XML:com.adobe.xmp\0\0\0\0\0", 22};
        if (data.size() > 0x7fff'ffffu - textHeader.size()) {
            return std::unexpected("metadata exceeds the PNG chunk size limit");
        }
        appendNumber(out, data.size() + textHeader.size(), 4);
        const auto start = out.size();
        append(out, exif ? "eXIf" : "iTXt");
        append(out, textHeader);
        append(out, data);
        const auto span = View(out).subspan(start);
        appendNumber(out, crc32(0, span.data(), static_cast<uInt>(span.size())), 4);
    } else if (format == Format::WebP) {
        if (data.size() > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected("metadata exceeds the WebP chunk size limit");
        }
        append(out, exif ? "EXIF" : "XMP ");
        appendNumber(out, data.size(), 4, true);
        append(out, data);
        if (data.size() % 2) {
            out.push_back(0);
        }
    } else {
        const auto size = std::uint64_t(data.size()) + 8 + (exif ? 4 : 0);
        const bool large = size > std::numeric_limits<std::uint32_t>::max();
        appendNumber(out, large ? 1 : size, 4);
        append(out, exif ? "Exif" : "xml ");
        if (large) {
            appendNumber(out, size + 8, 8);
        }
        if (exif) {
            appendNumber(out, 0, 4);
        }
        append(out, data);
    }
    return {};
}

#ifdef IV_HAVE_WEBP
// Ask libwebp for canvas dimensions when promoting a simple file to the extended container.
Result<void> addWebpHeader(Bytes& out, View image, bool exif) {
    WebPBitstreamFeatures features{};
    if (WebPGetFeatures(image.data(), image.size(), &features) != VP8_STATUS_OK ||
        features.width < 1 || features.height < 1) {
        return std::unexpected("cannot determine WebP canvas size");
    }
    append(out, "VP8X");
    appendNumber(out, 10, 4, true);
    appendNumber(out, (exif ? 8 : 0) | (features.has_alpha ? 16 : 0), 4, true);
    appendNumber(out, features.width - 1, 3, true);
    appendNumber(out, features.height - 1, 3, true);
    return {};
}
#endif

}  // namespace

bool supportsMetadataEditing(const std::filesystem::path& path) {
    auto extension = path.extension().u8string();
    for (auto& c : extension) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char8_t>(c + 'a' - 'A');
        }
    }
    return extension == u8".jpg" || extension == u8".jpeg" || extension == u8".jpe" ||
           extension == u8".png" || extension == u8".tif" || extension == u8".tiff" ||
#ifdef IV_HAVE_WEBP
           extension == u8".webp" ||
#endif
#ifdef IV_HAVE_JXL
           extension == u8".jxl" ||
#endif
           false;
}

namespace {

// The marker segments before a JPEG's first scan, as code and payload, to the end of what is
// given. Returns where the scan begins, or 0 when the bytes end first.
Result<std::size_t> jpegSegments(View bytes, const std::function<void(std::uint8_t, View)>& segment) {
    if (bytes.size() < 2 || bytes[0] != 0xff || bytes[1] != 0xd8) {
        return std::unexpected("not a JPEG");
    }
    std::size_t pos = 2;
    while (pos + 4 <= bytes.size()) {
        if (bytes[pos] != 0xff) {
            return std::unexpected("invalid JPEG marker");
        }
        const auto code = bytes[pos + 1];
        if (code == 0xff) {
            ++pos;
            continue;
        }
        if (code == 0xda) {
            return pos;
        }
        if (code == 0x01 || (code >= 0xd0 && code <= 0xd9)) {
            return std::unexpected("invalid JPEG segment");
        }
        const std::size_t length = std::size_t(bytes[pos + 2]) << 8 | bytes[pos + 3];
        if (length < 2) {
            return std::unexpected("invalid JPEG segment");
        }
        if (pos + 2 + length > bytes.size()) {
            return 0;
        }
        segment(code, bytes.subspan(pos + 4, length - 2));
        pos += 2 + length;
    }
    return 0;
}

}  // namespace

Result<std::size_t> jpegMetadataLength(View head) {
    return jpegSegments(head, [](std::uint8_t, View) {});
}

namespace {

// Reads the EXIF of a page, from only the start of a JPEG; a file without EXIF gives what
// read() gives for an empty one.
template <typename Read>
auto readExif(View image, int page, Read read) -> decltype(read(ExifDirectories(View{}), 0)) {
    if (image.size() >= 2 && image[0] == 0xff && image[1] == 0xd8) {
        std::vector<View> exif;
        const auto end = jpegSegments(image, [&](std::uint8_t code, View data) {
            if (code == 0xe1 && starts(data, kExifId)) {
                exif.push_back(data.subspan(kExifId.size()));
            }
        });
        if (!end) {
            return std::unexpected(end.error());
        }
        if (*end == 0) {
            return std::unexpected("incomplete JPEG metadata");
        }
        if (exif.size() > 1) {
            return std::unexpected("multiple EXIF or XMP blocks");
        }
        return read(ExifDirectories(exif.empty() ? View{} : exif.front()), 0);
    }
    auto parts = scan(image);
    if (!parts) {
        return std::unexpected(parts.error());
    }
    if (parts->format == Format::Tiff) {
        return read(ExifDirectories(image), page);
    }
    const auto unpacked = unpackMetadata(*parts, image, false);
    if (!unpacked) {
        return std::unexpected(unpacked.error());
    }
    for (const auto& part : parts->parts) {
        if (part.kind == Kind::Exif) {
            return read(ExifDirectories(part.payload), 0);
        }
    }
    return read(ExifDirectories(View{}), 0);
}

}  // namespace

Result<CaptureTime> readCaptureTime(View image, int page) {
    return readExif(image, page, [](const ExifDirectories& exif, int at) { return exif.capture(at); });
}

Result<bool> readLocated(View image, int page) {
    return readExif(image, page, [](const ExifDirectories& exif, int at) -> Result<bool> { return exif.located(at); });
}

Result<std::optional<Bytes>> readJpegHead(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::unexpected("cannot open " + path.filename().string());
    }
    Bytes head;
    for (std::size_t want = 64 * 1024;; want *= 2) {
        const std::size_t had = head.size();
        head.resize(want);
        file.read(reinterpret_cast<char*>(head.data() + had), static_cast<std::streamsize>(want - had));
        head.resize(had + static_cast<std::size_t>(file.gcount()));
        const auto length = jpegMetadataLength(head);
        if (!length) {
            return std::nullopt;
        }
        if (*length > 0 || head.size() < want) {
            return head;
        }
    }
}

Result<bool> editMetadata(Bytes& bytes, const MetadataEdit& edit, int page) {
    auto parts = scan(bytes);
    if (!parts) {
        return std::unexpected(parts.error());
    }
    if (parts->format == Format::Tiff) {
        if (edit.operation == MetadataOperation::CaptureTime || edit.operation == MetadataOperation::SetLocation || page >= 0) {
            return ExifDirectories(bytes).edit(bytes, edit, page, true);
        }
        // The removal commands act on the whole file, including all top-level TIFF pages.
        Bytes output = bytes;
        bool changed = false;
        for (int i = 0; ; ++i) {
            auto status = ExifDirectories(output).edit(output, edit, i, true);
            if (!status) {
                if (i > 0 && status.error() == "TIFF page is missing") {
                    break;
                }
                return std::unexpected(status.error());
            }
            changed |= *status;
        }
        if (changed) {
            bytes = std::move(output);
        }
        return changed;
    }

    const bool strip = edit.operation == MetadataOperation::RemoveMetadata;
    const bool update = edit.operation == MetadataOperation::CaptureTime;
    // What adds to EXIF, inserting a block when the file has none.
    const bool adds = update || edit.operation == MetadataOperation::SetLocation;
    const auto unpacked = unpackMetadata(*parts, bytes, !strip && !update);
    if (!unpacked) {
        return std::unexpected(unpacked.error());
    }
    if (edit.operation == MetadataOperation::RemoveLocation || edit.operation == MetadataOperation::SetLocation) {
        // Extended XMP stays as it is, so it must not hold location of its own.
        const auto extended = extendedXmp(*parts);
        if (!extended) {
            return std::unexpected(extended.error());
        }
        for (const auto& packet : *extended) {
            if (!edit.removeXmpLocation) {
                return std::unexpected("XMP location removal requires an XML reader");
            }
            const auto cleaned = edit.removeXmpLocation(packet);
            if (!cleaned) {
                return std::unexpected(cleaned.error());
            }
            if (!std::ranges::equal(*cleaned, packet)) {
                return std::unexpected("location in extended XMP cannot be removed");
            }
        }
    }
    Bytes output;
    output.reserve(bytes.size());
    append(output, parts->prefix);
    bool exifPresent = false;
    bool changed = false;
    const bool mustInsert = adds && std::ranges::none_of(parts->parts, [](const Part& part) {
        return part.kind == Kind::Exif || part.kind == Kind::CompressedExif;
    });
    Bytes newExif;
    if (mustInsert) {
        const auto status = ExifDirectories({}).edit(newExif, edit, 0, false);
        if (!status || !*status) {
            return std::unexpected(status ? "nothing to add to EXIF" : status.error());
        }
        changed = true;
    }
    if (parts->bareJxl && mustInsert) {
        append(output, kJxlSignature);
        append(output, kJxlFileType);
        if (const auto status = writePart(output, Format::Jxl, Kind::Exif, newExif); !status) {
            return std::unexpected(status.error());
        }
        const auto size = std::uint64_t(bytes.size()) + 8;
        const bool large = size > std::numeric_limits<std::uint32_t>::max();
        appendNumber(output, large ? 1 : size, 4);
        append(output, "jxlc");
        if (large) {
            appendNumber(output, size + 8, 8);
        }
        append(output, bytes);
        bytes = std::move(output);
        return true;
    }

    const bool webpExtended = parts->format == Format::WebP && !parts->parts.empty() && starts(parts->parts.front().whole, "VP8X");
    if (mustInsert && parts->format == Format::WebP && !webpExtended) {
#ifdef IV_HAVE_WEBP
        if (const auto status = addWebpHeader(output, bytes, true); !status) {
            return std::unexpected(status.error());
        }
#else
        return std::unexpected("WebP support is unavailable");
#endif
    }
    bool xmpPresent = false;
    for (const auto& part : parts->parts) {
        if (mustInsert && !newExif.empty() &&
            ((parts->format == Format::Jpeg && !(part.whole.size() >= 2 && part.whole[1] == 0xe0)) ||
             (parts->format == Format::Png && (starts(part.whole.subspan(4), "IDAT") || starts(part.whole.subspan(4), "IEND"))) ||
             (parts->format == Format::Jxl && part.whole.size() >= 8 && starts(part.whole.subspan(4), "ftyp")))) {
            if (parts->format == Format::Jxl) {
                append(output, part.whole);  // ftyp must remain the first box after the signature
            }
            if (const auto status = writePart(output, parts->format, Kind::Exif, newExif); !status) {
                return std::unexpected(status.error());
            }
            exifPresent = true;
            newExif.clear();
            if (parts->format == Format::Jxl) {
                continue;
            }
        }

        if (part.kind == Kind::Exif) {
            if (exifPresent && adds) {
                return std::unexpected("multiple EXIF blocks");
            }
            Bytes exif;
            const auto status = ExifDirectories(part.payload).edit(exif, edit, 0, false);
            if (!status) {
                return std::unexpected(status.error());
            }
            changed |= *status;
            exifPresent |= !*status || !exif.empty();
            if (!*status) {
                append(output, part.whole);
            } else if (!exif.empty()) {
                if (const auto written = writePart(output, parts->format, Kind::Exif, exif); !written) {
                    return std::unexpected(written.error());
                }
            }
        } else if (strip && part.kind != Kind::Keep) {
            if (part.kind == Kind::CompressedExif) {
                return std::unexpected("compressed EXIF must be read to preserve orientation");
            }
            changed = true;
        } else if (part.kind == Kind::Trailer && edit.operation == MetadataOperation::RemoveLocation) {
            // Unreadable data may hold anything, so it does not stay when location is removed;
            // but it is not location by itself, so a file without any is left alone.
        } else if (!update && part.kind == Kind::CompressedXmp) {
            return std::unexpected("compressed or extended XMP location data cannot be edited");
        } else if (!strip && part.kind == Kind::CompressedExif) {
            return std::unexpected("compressed JPEG XL EXIF cannot be edited");
        } else if (!update && part.kind == Kind::Xmp) {
            if (!edit.removeXmpLocation) {
                return std::unexpected("XMP location removal requires an XML reader");
            }
            const auto packet = edit.removeXmpLocation(part.payload);
            if (!packet) {
                return std::unexpected(packet.error());
            }
            if (std::ranges::equal(*packet, part.payload)) {
                append(output, part.whole);
            } else if (!packet->empty()) {
                if (const auto status = writePart(output, parts->format, Kind::Xmp, *packet); !status) {
                    return std::unexpected(status.error());
                }
            }
            changed |= !std::ranges::equal(*packet, part.payload);
            xmpPresent |= !packet->empty();
        } else {
            xmpPresent |= part.kind == Kind::Xmp || part.kind == Kind::CompressedXmp;
            append(output, part.whole);
        }
    }
    if (!newExif.empty()) {
        if (parts->format != Format::WebP) {
            return std::unexpected("no valid place to add the EXIF block");
        }
        if (const auto status = writePart(output, parts->format, Kind::Exif, newExif); !status) {
            return std::unexpected(status.error());
        }
        exifPresent = true;
    }
    if (!changed) {
        return false;
    }
    if (parts->protectedData) {
        return std::unexpected(protectedProblem(parts->format));
    }
    if (parts->format == Format::WebP) {
        if (output.size() - 8 > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected("updated WebP is too large");
        }
        const auto length = output.size() - 8;
        for (unsigned i = 0; i < 4; ++i) {
            output[4 + i] = static_cast<std::uint8_t>(length >> (i * 8));
        }
        if (webpExtended) {
            if (parts->parts.front().payload.size() != 10) {
                return std::unexpected("invalid WebP extended header");
            }
            output[20] = static_cast<std::uint8_t>((output[20] & ~0x0cu) | (exifPresent ? 8 : 0) | (xmpPresent ? 4 : 0));
        }
    }
    bytes = std::move(output);
    return true;
}

}  // namespace iv
