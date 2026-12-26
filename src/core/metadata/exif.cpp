#include "core/metadata/exif.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <vector>

namespace iv {

namespace {

constexpr std::size_t kEntrySize = 12;
constexpr std::size_t kMaxTextLength = 256;

enum Type : std::uint32_t { Byte = 1, Ascii = 2, Short = 3, Long = 4, Rational = 5, Undefined = 7, SRational = 10 };

enum Tag : std::uint32_t {
    InteropIndex = 0x0001,
    Make = 0x010F,
    Model = 0x0110,
    OrientationTag = 0x0112,
    Software = 0x0131,
    DateTime = 0x0132,
    ExposureTime = 0x829A,
    FNumber = 0x829D,
    ExifIfd = 0x8769,
    GpsIfd = 0x8825,
    Iso = 0x8827,
    StandardOutputSensitivity = 0x8831,
    RecommendedExposureIndex = 0x8832,
    DateTimeOriginal = 0x9003,
    OffsetTimeOriginal = 0x9011,
    ExposureBias = 0x9204,
    MeteringMode = 0x9207,
    LightSource = 0x9208,
    FocalLength = 0x920A,
    MakerNote = 0x927C,
    ColorSpaceTag = 0xA001,
    InteropIfd = 0xA005,
    WhiteBalance = 0xA403,
    FocalLength35mm = 0xA405,
    LensMake = 0xA433,
    LensModel = 0xA434,
};

// Tags of the GPS directory, which reuses small numbers.
enum GpsTag : std::uint32_t {
    GpsLatitudeRef = 1,
    GpsLatitude = 2,
    GpsLongitudeRef = 3,
    GpsLongitude = 4,
    GpsAltitudeRef = 5,
    GpsAltitude = 6,
};

class TiffReader {
public:
    TiffReader(std::span<const std::uint8_t> data, bool littleEndian) : m_data(data), m_littleEndian(littleEndian) {}

    std::uint32_t read16(std::size_t at) const {
        if (at > m_data.size() || m_data.size() - at < 2) {
            return 0;
        }
        return m_littleEndian ? m_data[at] | m_data[at + 1] << 8 : m_data[at] << 8 | m_data[at + 1];
    }

    std::uint32_t read32(std::size_t at) const {
        if (at > m_data.size() || m_data.size() - at < 4) {
            return 0;
        }
        return m_littleEndian ? read16(at) | read16(at + 2) << 16 : read16(at) << 16 | read16(at + 2);
    }

    std::size_t size() const { return m_data.size(); }

    // The bytes of an entry's value, or nothing if they lie outside the data.
    std::span<const std::uint8_t> value(std::size_t entry) const {
        static constexpr auto typeSize = [](std::uint32_t type) -> std::uint64_t {
            switch (type) {
            case Byte:
            case Ascii:
            case Undefined: return 1;
            case Short:     return 2;
            case Long:      return 4;
            case Rational:
            case SRational: return 8;
            default:        return 0;
            }
        };
        const std::uint64_t bytes = typeSize(read16(entry + 2)) * read32(entry + 4);
        if (bytes == 0) {
            return {};
        }
        const std::uint64_t at = bytes <= 4 ? entry + 8 : read32(entry + 8);
        if (at > m_data.size() || bytes > m_data.size() - at) {
            return {};
        }
        return m_data.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(bytes));
    }

    std::string text(std::size_t entry) const {
        if (read16(entry + 2) != Ascii) {
            return {};
        }
        const auto bytes = value(entry);
        return cleanExifText({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    }

    // The index-th value of a rational entry.
    std::optional<double> rational(std::size_t entry, std::size_t index = 0) const {
        const std::uint32_t type = read16(entry + 2);
        if ((type != Rational && type != SRational) || value(entry).size() < (index + 1) * 8) {
            return std::nullopt;
        }
        const std::size_t at = static_cast<std::size_t>(value(entry).data() - m_data.data()) + index * 8;
        const std::uint32_t numerator = read32(at);
        const std::uint32_t denominator = read32(at + 4);
        if (denominator == 0) {
            return std::nullopt;  // "unknown" in EXIF
        }
        if (type == SRational) {
            return static_cast<double>(static_cast<std::int32_t>(numerator)) / static_cast<std::int32_t>(denominator);
        }
        return static_cast<double>(numerator) / denominator;
    }

    std::optional<std::uint32_t> integer(std::size_t entry) const {
        const std::uint32_t type = read16(entry + 2);
        if ((type != Byte && type != Short && type != Long) || value(entry).empty()) {
            return std::nullopt;
        }
        const std::size_t at = static_cast<std::size_t>(value(entry).data() - m_data.data());
        return type == Byte ? m_data[at] : type == Short ? read16(at) : read32(at);
    }

    // Degrees, minutes and seconds as three rationals, in degrees.
    std::optional<double> degrees(std::size_t entry) const {
        const auto d = rational(entry, 0);
        const auto m = rational(entry, 1);
        const auto s = rational(entry, 2);
        if (!d || !m || !s) {
            return std::nullopt;
        }
        return *d + *m / 60 + *s / 3600;
    }

    // Calls visit with the position of each entry of the directory at the given offset.
    template <typename Visit>
    void forEachEntry(std::size_t ifd, Visit visit) const {
        if (ifd > m_data.size() || m_data.size() - ifd < 2) {
            return;
        }
        const std::size_t count = read16(ifd);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t entry = ifd + 2 + i * kEntrySize;
            if (entry + kEntrySize > m_data.size()) {
                break;
            }
            visit(entry);
        }
    }

private:
    std::span<const std::uint8_t> m_data;
    bool m_littleEndian;
};

// The name of the look of a Panasonic, or nothing for the standard one, which is not worth a line, and
// for a number not known here. Cameras up to about
// 2011 have a film mode, the later ones a photo style and leave the film mode at zero or out.
std::string photoStyleName(std::uint32_t style, std::uint32_t filmMode, std::uint32_t filter) {
    const char* name = "";
    bool gray = false;
    switch (style) {
    case 2:  name = "Vivid"; break;
    case 3:  name = "Natural"; break;
    case 4:  name = "Monochrome"; gray = true; break;
    case 5:  name = "Scenery"; break;
    case 6:  name = "Portrait"; break;
    case 8:  name = "Cinelike D"; break;
    case 9:  name = "Cinelike V"; break;
    case 11: name = "L. Monochrome"; gray = true; break;
    case 12: name = "Like709"; break;
    case 15: name = "L. Monochrome D"; gray = true; break;
    case 16: name = "Flat"; break;
    case 17: name = "V-Log"; break;
    case 18: name = "Cinelike D2"; break;
    case 19: name = "Cinelike V2"; break;
    case 20: name = "L. Monochrome S"; gray = true; break;
    case 21: name = "L. ClassicNeo"; break;
    case 22: name = "LEICA Monochrome"; gray = true; break;
    default: break;
    }
    if (gray) {
        static constexpr std::array kFilters{"", ", yellow filter", ", orange filter", ", red filter", ", green filter"};
        return std::string(name) + (filter < kFilters.size() ? kFilters[filter] : "");
    }
    if (style != 0) {
        return name;
    }
    static constexpr std::array kFilmModes{"", "", "Dynamic", "Nature", "Smooth", "Standard B&W", "Dynamic B&W", "Smooth B&W"};
    return filmMode < kFilmModes.size() ? kFilmModes[filmMode] : filmMode == 10 ? "Nostalgic" : filmMode == 11 ? "Vibrant" : "";
}

// What Panasonic cameras tell in their maker note alone: the lens, from the G5 of 2012 to the G9 II,
// and the look. The note is a directory after a signature, with offsets from the start of the TIFF
// structure, so a program that moved the note without mending them leaves them pointing at other
// data: what is not plain text is not taken for a name.
// The white balance as Panasonic numbers it. 19 and 20 are AWBc and AWBw in the camera's menu, 20
// found on a G9 II.
std::string_view panasonicWhiteBalance(std::uint32_t mode) {
    switch (mode) {
    case 1: return "Auto";
    case 2: return "Daylight";
    case 3: return "Cloudy";
    case 4: return "Incandescent";
    case 5: return "Manual";
    case 8: return "Flash";
    case 11: return "Manual 2";
    case 12: return "Shade";
    case 13: return "Kelvin";
    case 14: return "Manual 3";
    case 15: return "Manual 4";
    case 19: return "Auto (cool)";
    case 20: return "Auto (warm)";
    default: return {};
    }
}

void readPanasonicNote(const TiffReader& reader, std::size_t makerNoteEntry, ExifData& exif) {
    static constexpr std::string_view kSignature{"Panasonic\0\0\0", 12};
    const auto note = reader.value(makerNoteEntry);
    if (note.size() < kSignature.size() || !std::equal(kSignature.begin(), kSignature.end(), note.begin())) {
        return;
    }
    std::uint32_t style = 0;
    std::uint32_t filmMode = 0;
    std::uint32_t filter = 0;
    std::uint32_t balance = 0;
    std::string version;
    std::string custom;
    std::array<std::string, 2> luts;
    std::array<std::uint32_t, 2> opacities{100, 100};
    const auto plainText = [&](std::size_t entry) -> std::string {
        const auto bytes = reader.value(entry);
        const auto end = std::ranges::find(bytes, std::uint8_t{0});
        const bool plain = std::all_of(bytes.begin(), end, [](std::uint8_t c) { return c >= 0x20 && c < 0x7F; });
        return plain ? cleanExifText({reinterpret_cast<const char*>(bytes.data()), static_cast<std::size_t>(end - bytes.begin())})
                     : std::string();
    };
    reader.forEachEntry(reader.read32(makerNoteEntry + 8) + kSignature.size(), [&](std::size_t entry) {
        switch (reader.read16(entry)) {
        case 0x0003:
            balance = reader.integer(entry).value_or(0);
            exif.whiteBalanceMode = panasonicWhiteBalance(balance);
            break;
        case 0x0044:
            if (const auto kelvin = reader.integer(entry); kelvin && *kelvin >= 1000 && *kelvin <= 40000) {
                exif.colorTemperature = static_cast<int>(*kelvin);
            }
            break;
        case 0x0042: filmMode = reader.integer(entry).value_or(0); break;
        case 0x0089: style = reader.integer(entry).value_or(0); break;
        case 0x00AC: filter = reader.integer(entry).value_or(0); break;
        case 0x0051:
            if (exif.lens.empty() && reader.read16(entry + 2) == Ascii) {
                exif.lens = plainText(entry);
            }
            break;
        case 0x00D5: custom = plainText(entry); break;
        case 0x00F1: luts[0] = plainText(entry); break;
        case 0x00F3: opacities[0] = reader.integer(entry).value_or(100); break;
        case 0x00F4: luts[1] = plainText(entry); break;
        case 0x00F5: opacities[1] = reader.integer(entry).value_or(100); break;
        case 0x8000: version = plainText(entry); break;
        default: break;
        }
    });
    // Cameras up to about 2013 keep one temperature here whatever the light, 2500 K in full sun. It follows the
    // light from version 0145 of the note on, a GX7; a G6 has 0144. The version is four digits.
    constexpr std::string_view kFirstMeasured = "0145";
    constexpr std::uint32_t kKelvinSet = 13;
    const bool measured = version.size() == kFirstMeasured.size() && version >= kFirstMeasured;
    if (!measured && balance != kKelvinSet) {
        exif.colorTemperature.reset();
    }
    // One of the user's own comes first, by the name it has in the camera, then the look it is made
    // from and the colour tables put on it. V-Log with a table is what the camera's menu calls REAL
    // TIME LUT, and the picture no longer looks like V-Log.
    exif.photoStyle = custom;
    const auto add = [&](const std::string& part) {
        if (!part.empty()) {
            exif.photoStyle += (exif.photoStyle.empty() ? "" : ", ") + part;
        }
    };
    const bool realTimeLut = style == 17 && !(luts[0].empty() && luts[1].empty());
    if (!realTimeLut) {
        add(photoStyleName(style, filmMode, filter));
    }
    for (std::size_t i = 0; i < luts.size(); ++i) {
        if (!luts[i].empty()) {
            add((realTimeLut ? "Real Time LUT " : "LUT ") + luts[i] + (opacities[i] < 100 ? " at " + std::to_string(opacities[i]) + " %" : ""));
        }
    }
}

// The name of the look of a Fujifilm camera, or nothing for the standard one, Provia, and for a number
// not known here. Black and
// white looks are told by the tag for saturation, and the other tag is then missing.
const char* filmSimulationName(std::optional<std::uint32_t> mode, std::optional<std::uint32_t> saturation) {
    switch (saturation.value_or(0)) {
    case 0x300: return "Monochrome";
    case 0x301: return "Monochrome, red filter";
    case 0x302: return "Monochrome, yellow filter";
    case 0x303: return "Monochrome, green filter";
    case 0x310: return "Sepia";
    case 0x500: return "Acros";
    case 0x501: return "Acros, red filter";
    case 0x502: return "Acros, yellow filter";
    case 0x503: return "Acros, green filter";
    default:    break;
    }
    if (!mode) {
        return "";
    }
    switch (*mode) {
    case 0x100: return "Portrait";
    case 0x110: return "Portrait, more saturated";
    case 0x120: return "Astia (soft)";
    case 0x130: return "Portrait, sharper";
    case 0x200:
    case 0x400: return "Velvia (vivid)";
    case 0x300: return "Portrait Ex";
    case 0x500: return "Pro Neg. Std";
    case 0x501: return "Pro Neg. Hi";
    case 0x600: return "Classic Chrome";
    case 0x700: return "Eterna (cinema)";
    case 0x800: return "Classic Neg.";
    case 0x900: return "Eterna Bleach Bypass";
    case 0xA00: return "Nostalgic Neg.";
    case 0xB00: return "Reala Ace";
    default:    return "";
    }
}

// Fujifilm's maker note is little-endian whatever the file is, and its offsets count from its own
// start, so it survives being moved.
std::string fujiFilmSimulation(std::span<const std::uint8_t> note) {
    static constexpr std::string_view kSignature{"FUJIFILM"};
    if (note.size() < kSignature.size() + 4 || !std::equal(kSignature.begin(), kSignature.end(), note.begin())) {
        return {};
    }
    const TiffReader reader(note, true);
    std::optional<std::uint32_t> mode;
    std::optional<std::uint32_t> saturation;
    reader.forEachEntry(reader.read32(kSignature.size()), [&](std::size_t entry) {
        switch (reader.read16(entry)) {
        case 0x1003: saturation = reader.integer(entry); break;
        case 0x1401: mode = reader.integer(entry); break;
        default:     break;
        }
    });
    return filmSimulationName(mode, saturation);
}

// Reads the position, leaving it out unless latitude and longitude are both whole and in range.
void readGps(const TiffReader& reader, std::size_t ifd, ExifData& exif) {
    std::string latitudeRef;
    std::string longitudeRef;
    std::optional<double> latitude;
    std::optional<double> longitude;
    std::optional<double> altitude;
    std::uint32_t altitudeRef = 0;
    reader.forEachEntry(ifd, [&](std::size_t entry) {
        switch (reader.read16(entry)) {
        case GpsLatitudeRef:  latitudeRef = reader.text(entry); break;
        case GpsLatitude:     latitude = reader.degrees(entry); break;
        case GpsLongitudeRef: longitudeRef = reader.text(entry); break;
        case GpsLongitude:    longitude = reader.degrees(entry); break;
        case GpsAltitudeRef:  altitudeRef = reader.integer(entry).value_or(0); break;
        case GpsAltitude:     altitude = reader.rational(entry); break;
        default: break;
        }
    });
    if (!latitude || !longitude || *latitude > 90 || *longitude > 180 ||
        (latitudeRef != "N" && latitudeRef != "S") || (longitudeRef != "E" && longitudeRef != "W")) {
        return;
    }
    exif.latitude = latitudeRef == "S" ? -*latitude : *latitude;
    exif.longitude = longitudeRef == "W" ? -*longitude : *longitude;
    if (altitude) {
        exif.altitude = altitudeRef == 1 ? -*altitude : *altitude;
    }
}

}  // namespace

std::string cleanExifText(std::string_view text) {
    text = text.substr(0, std::min(text.find('\0'), kMaxTextLength));
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) {
            out.push_back(c);
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    const auto first = out.find_first_not_of(' ');
    return first == std::string::npos ? std::string() : out.substr(first);
}

std::string normalizeExifDate(std::string_view date) {
    static constexpr std::string_view kPattern = "dddd:dd:dd dd:dd:dd";
    if (date.size() < kPattern.size()) {
        return {};
    }
    std::string out(date.substr(0, kPattern.size()));
    for (std::size_t i = 0; i < kPattern.size(); ++i) {
        const bool digit = std::isdigit(static_cast<unsigned char>(out[i])) != 0;
        if (kPattern[i] == 'd' ? !digit : out[i] != kPattern[i]) {
            return {};
        }
    }
    if (out.starts_with("0000")) {
        return {};
    }
    out[4] = '-';
    out[7] = '-';
    return out;
}

bool validCaptureOffset(std::string_view offset) {
    const auto digit = [&](std::size_t i) { return offset[i] >= '0' && offset[i] <= '9'; };
    return offset.size() == 6 && (offset[0] == '+' || offset[0] == '-') && offset[3] == ':' &&
           digit(1) && digit(2) && digit(4) && digit(5) &&
           (offset[1] - '0') * 10 + offset[2] - '0' < 24 && offset[4] < '6';
}

std::span<const std::uint8_t> exifTiffStructure(std::span<const std::uint8_t> block) {
    if (block.size() >= 6 && std::equal(block.begin(), block.begin() + 6, "Exif\0\0")) {
        block = block.subspan(6);
    }
    if (block.size() < 8 || !((block[0] == 'I' && block[1] == 'I') || (block[0] == 'M' && block[1] == 'M'))) {
        return {};
    }
    return block;
}

ExifData parseExif(std::span<const std::uint8_t> app1) {
    ExifData exif;
    static constexpr std::array<std::uint8_t, 6> kSignature{'E', 'x', 'i', 'f', 0, 0};
    const bool signed_ = app1.size() >= kSignature.size() && std::equal(kSignature.begin(), kSignature.end(), app1.begin());
    const auto tiff = signed_ ? app1.subspan(kSignature.size()) : app1;
    if (tiff.size() < 8) {
        return exif;
    }
    if (!(tiff[0] == 'I' && tiff[1] == 'I') && !(tiff[0] == 'M' && tiff[1] == 'M')) {
        return exif;
    }
    const TiffReader reader(tiff, tiff[0] == 'I');
    if (reader.read16(2) != 42) {
        return exif;
    }
    exif.present = true;

    std::string dateTime;
    std::size_t exifIfd = 0;
    std::size_t gpsIfd = 0;
    reader.forEachEntry(reader.read32(4), [&](std::size_t entry) {
        switch (reader.read16(entry)) {
        case Make:     exif.make = reader.text(entry); break;
        case Model:    exif.model = reader.text(entry); break;
        case Software: exif.software = reader.text(entry); break;
        case DateTime: dateTime = reader.text(entry); break;
        case ExifIfd:  exifIfd = reader.integer(entry).value_or(0); break;
        case GpsIfd:   gpsIfd = reader.integer(entry).value_or(0); break;
        case OrientationTag:
            if (const auto value = reader.integer(entry); value && *value >= 1 && *value <= 8) {
                exif.orientation = static_cast<Orientation>(*value);
                exif.hasOrientation = true;
            }
            break;
        default: break;
        }
    });

    std::string lensMake;
    std::size_t makerNote = 0;
    std::string dateOriginal;
    std::string offsetOriginal;
    std::uint64_t colorSpace = 0;
    // The ISO tag holds no more than 65535, which then means "see one of these".
    constexpr int kIsoLimit = 65535;
    std::uint32_t outputSensitivity = 0;
    std::uint32_t exposureIndex = 0;
    std::size_t interopIfd = 0;
    if (exifIfd != 0) {
        reader.forEachEntry(exifIfd, [&](std::size_t entry) {
            switch (reader.read16(entry)) {
            case ExposureTime:     exif.exposureSeconds = reader.rational(entry); break;
            case FNumber:          exif.fNumber = reader.rational(entry); break;
            case ExposureBias:     exif.exposureBias = reader.rational(entry); break;
            case FocalLength:      exif.focalLength = reader.rational(entry); break;
            case DateTimeOriginal: dateOriginal = reader.text(entry); break;
            case OffsetTimeOriginal: offsetOriginal = reader.text(entry); break;
            case LensMake:         lensMake = reader.text(entry); break;
            case LensModel:        exif.lens = reader.text(entry); break;
            case MakerNote:        makerNote = entry; break;
            case ColorSpaceTag:    colorSpace = reader.integer(entry).value_or(0); break;
            case InteropIfd:       interopIfd = reader.integer(entry).value_or(0); break;
            case MeteringMode:
                if (const auto value = reader.integer(entry)) {
                    exif.meteringMode = static_cast<int>(*value);
                }
                break;
            case LightSource:
                if (const auto value = reader.integer(entry)) {
                    exif.lightSource = static_cast<int>(*value);
                }
                break;
            case WhiteBalance:
                if (const auto value = reader.integer(entry)) {
                    exif.whiteBalance = static_cast<int>(*value);
                }
                break;
            case Iso:
                if (const auto value = reader.integer(entry); value && *value > 0) {
                    exif.iso = static_cast<int>(*value);
                }
                break;
            case StandardOutputSensitivity: outputSensitivity = reader.integer(entry).value_or(0); break;
            case RecommendedExposureIndex:  exposureIndex = reader.integer(entry).value_or(0); break;
            case FocalLength35mm:
                if (const auto value = reader.integer(entry); value && *value > 0) {
                    exif.focalLength35mm = static_cast<double>(*value);
                }
                break;
            default: break;
            }
        });
    }
    if (const std::uint32_t real = exposureIndex ? exposureIndex : outputSensitivity;
        exif.iso == kIsoLimit && real > kIsoLimit && real <= 1u << 30) {
        exif.iso = static_cast<int>(real);
    }
    // Design rule for cameras: "R03" marks Adobe RGB, and 1 would mean sRGB.
    if (interopIfd != 0 && colorSpace != 1) {
        reader.forEachEntry(interopIfd, [&](std::size_t entry) {
            if (reader.read16(entry) == InteropIndex && reader.text(entry) == "R03") {
                exif.adobeRgb = true;
            }
        });
    }
    if (gpsIfd != 0) {
        readGps(reader, gpsIfd, exif);
    }
    exif.dateTaken = normalizeExifDate(dateOriginal);
    if (exif.dateTaken.empty()) {
        exif.dateTaken = normalizeExifDate(dateTime);
    } else if (validCaptureOffset(offsetOriginal)) {
        exif.captureOffset = std::move(offsetOriginal);
    }
    if (makerNote != 0) {
        exif.filmSimulation = fujiFilmSimulation(reader.value(makerNote));
        readPanasonicNote(reader, makerNote, exif);
    }
    if (exif.lens.empty()) {
        exif.lens = lensMake;
    }
    return exif;
}

namespace {

// Changes a TIFF structure holding EXIF in place, so that it stays valid byte for byte.
class ExifPatcher {
public:
    explicit ExifPatcher(std::span<std::uint8_t> tiff) : m_data(tiff) {}

    // Sets the orientation to 1, unlinks the thumbnail and sets the stored pixel dimensions to
    // those of the result. Whatever is malformed is left alone.
    void apply(int width, int height) {
        if (!valid()) {
            return;
        }
        const std::size_t ifd0 = read32(4);
        std::size_t exifIfd = 0;
        const std::size_t end = forEachEntry(ifd0, [&](std::size_t entry) {
            const std::uint16_t tag = read16(entry);
            if (tag == 0x0112) {
                setInteger(entry, 1);
            } else if (tag == 0x8769) {
                exifIfd = integer(entry).value_or(0);
            }
        });
        // The offset of the next directory, IFD1, which holds the thumbnail.
        if (end != 0 && end + 4 <= m_data.size()) {
            write32(end, 0);
        }
        if (exifIfd != 0) {
            forEachEntry(exifIfd, [&](std::size_t entry) {
                const std::uint16_t tag = read16(entry);
                if (tag == 0xA002) {
                    setInteger(entry, static_cast<std::uint32_t>(width));
                } else if (tag == 0xA003) {
                    setInteger(entry, static_cast<std::uint32_t>(height));
                }
            });
        }
    }

    std::optional<PixelDensity> resolution() {
        if (!valid()) {
            return std::nullopt;
        }
        std::optional<double> x;
        std::optional<double> y;
        PixelDensity density;
        forEachEntry(read32(4), [&](std::size_t entry) {
            const std::uint16_t tag = read16(entry);
            if (tag == 0x011A) {
                x = rational(entry);
            } else if (tag == 0x011B) {
                y = rational(entry);
            } else if (tag == 0x0128) {
                density.unit = static_cast<int>(integer(entry).value_or(2));
            }
        });
        if (!x || !y || density.unit < 1 || density.unit > 3) {
            return std::nullopt;
        }
        density.x = *x;
        density.y = *y;
        return density;
    }

    void scaleResolution(double scale) {
        if (!valid() || !(scale > 0)) {
            return;
        }
        // Both may point at one value, which is to be scaled once.
        std::size_t scaled = 0;
        forEachEntry(read32(4), [&](std::size_t entry) {
            const std::uint16_t tag = read16(entry);
            if ((tag == 0x011A || tag == 0x011B) && read32(entry + 8) != scaled) {
                scaled = read32(entry + 8);
                if (const auto value = rational(entry)) {
                    setRational(entry, *value * scale);
                }
            }
        });
    }

    void markSrgb() {
        if (!valid()) {
            return;
        }
        std::size_t exifIfd = 0;
        forEachEntry(read32(4), [&](std::size_t entry) {
            if (read16(entry) == ExifIfd) {
                exifIfd = integer(entry).value_or(0);
            }
        });
        if (exifIfd == 0) {
            return;
        }
        std::size_t interopIfd = 0;
        forEachEntry(exifIfd, [&](std::size_t entry) {
            if (read16(entry) == ColorSpaceTag) {
                setInteger(entry, 1);
            } else if (read16(entry) == InteropIfd) {
                interopIfd = integer(entry).value_or(0);
            }
        });
        if (interopIfd == 0) {
            return;
        }
        forEachEntry(interopIfd, [&](std::size_t entry) {
            // Four characters with the zero at the end, so they stand in the entry itself.
            constexpr std::array<std::uint8_t, 4> kSrgbIndex{'R', '9', '8', 0};
            if (read16(entry) == InteropIndex && read16(entry + 2) == 2 && read32(entry + 4) == kSrgbIndex.size()) {
                std::ranges::copy(kSrgbIndex, m_data.begin() + static_cast<std::ptrdiff_t>(entry + 8));
            }
        });
    }

    // Empties the GPS directory, zeroing its entries and the values they point to, so that
    // the position is not left behind in the bytes either.
    void removeLocation() {
        if (!valid()) {
            return;
        }
        std::size_t gpsIfd = 0;
        forEachEntry(read32(4), [&](std::size_t entry) {
            if (read16(entry) == 0x8825) {
                gpsIfd = integer(entry).value_or(0);
            }
        });
        if (gpsIfd == 0) {
            return;
        }
        const std::size_t end = forEachEntry(gpsIfd, [&](std::size_t entry) {
            const std::uint64_t bytes = typeSize(read16(entry + 2)) * read32(entry + 4);
            const std::uint64_t at = read32(entry + 8);
            if (bytes > 4 && at >= 8 && at <= m_data.size() && bytes <= m_data.size() - at) {
                std::fill_n(m_data.begin() + static_cast<std::ptrdiff_t>(at), static_cast<std::ptrdiff_t>(bytes), 0);
            }
        });
        if (end != 0) {
            // No entries, and the zeros after the count read as the end of the chain.
            std::fill(m_data.begin() + static_cast<std::ptrdiff_t>(gpsIfd), m_data.begin() + static_cast<std::ptrdiff_t>(end), 0);
        }
    }

private:
    static constexpr std::size_t kEntrySize = 12;

    bool valid() {
        if (m_data.size() < 8) {
            return false;
        }
        if (m_data[0] == 'I' && m_data[1] == 'I') {
            m_little = true;
        } else if (m_data[0] != 'M' || m_data[1] != 'M') {
            return false;
        }
        return read16(2) == 42;
    }

    static std::uint64_t typeSize(std::uint16_t type) {
        switch (type) {
        case 1: case 2: case 6: case 7: return 1;  // BYTE, ASCII, SBYTE, UNDEFINED
        case 3: case 8:                 return 2;  // SHORT, SSHORT
        case 4: case 9: case 11:        return 4;  // LONG, SLONG, FLOAT
        case 5: case 10: case 12:       return 8;  // RATIONAL, SRATIONAL, DOUBLE
        default:                        return 0;
        }
    }

    // Reads and writes outside the data give 0 and change nothing. The callers already keep
    // within directories they checked; this keeps a later caller that forgets from overrunning.
    bool fits(std::size_t at, std::size_t count) const { return at <= m_data.size() && m_data.size() - at >= count; }
    std::uint16_t read16(std::size_t at) const {
        if (!fits(at, 2)) {
            return 0;
        }
        return m_little ? static_cast<std::uint16_t>(m_data[at] | m_data[at + 1] << 8)
                        : static_cast<std::uint16_t>(m_data[at] << 8 | m_data[at + 1]);
    }
    std::uint32_t read32(std::size_t at) const {
        const std::uint32_t high = read16(at);
        const std::uint32_t low = read16(at + 2);
        return m_little ? (low << 16 | high) : (high << 16 | low);
    }
    void write16(std::size_t at, std::uint16_t value) {
        if (!fits(at, 2)) {
            return;
        }
        m_data[at + (m_little ? 0 : 1)] = static_cast<std::uint8_t>(value);
        m_data[at + (m_little ? 1 : 0)] = static_cast<std::uint8_t>(value >> 8);
    }
    void write32(std::size_t at, std::uint32_t value) {
        write16(at + (m_little ? 0 : 2), static_cast<std::uint16_t>(value));
        write16(at + (m_little ? 2 : 0), static_cast<std::uint16_t>(value >> 16));
    }

    // A SHORT or LONG with a single value, which then sits in the entry itself.
    std::optional<std::uint32_t> integer(std::size_t entry) const {
        if (read32(entry + 4) != 1) {
            return std::nullopt;
        }
        switch (read16(entry + 2)) {
        case 3:  return read16(entry + 8);
        case 4:  return read32(entry + 8);
        default: return std::nullopt;
        }
    }
    void setInteger(std::size_t entry, std::uint32_t value) {
        if (!integer(entry) || (read16(entry + 2) == 3 && value > 0xFFFF)) {
            return;
        }
        if (read16(entry + 2) == 3) {
            write16(entry + 8, static_cast<std::uint16_t>(value));
        } else {
            write32(entry + 8, value);
        }
    }

    // A single positive RATIONAL, whose value is stored after the directory.
    std::optional<double> rational(std::size_t entry) const {
        const std::size_t at = read32(entry + 8);
        if (read16(entry + 2) != 5 || read32(entry + 4) != 1 || at < 8 || !fits(at, 8)) {
            return std::nullopt;
        }
        const std::uint32_t denominator = read32(at + 4);
        if (denominator == 0 || read32(at) == 0) {
            return std::nullopt;
        }
        return static_cast<double>(read32(at)) / denominator;
    }
    // In ten thousandths where the numerator holds them, else in whole numbers.
    void setRational(std::size_t entry, double value) {
        const std::size_t at = read32(entry + 8);
        const std::uint32_t denominator = value * 10000 < 4e9 ? 10000 : 1;
        const double numerator = std::round(value * denominator);
        if (numerator < 1 || numerator > 4e9) {
            return;
        }
        write32(at, static_cast<std::uint32_t>(numerator));
        write32(at + 4, denominator);
    }

    // Visits each entry of the directory and returns where its next-directory offset is, or 0
    // if the directory is not all there.
    template <typename Visit>
    std::size_t forEachEntry(std::size_t ifd, Visit visit) {
        if (ifd < 8 || ifd > m_data.size() || m_data.size() - ifd < 2) {
            return 0;
        }
        const std::size_t count = read16(ifd);
        const std::size_t end = ifd + 2 + count * kEntrySize;
        if (end > m_data.size()) {
            return 0;
        }
        for (std::size_t i = 0; i < count; ++i) {
            visit(ifd + 2 + i * kEntrySize);
        }
        return end;
    }

    std::span<std::uint8_t> m_data;
    bool m_little = false;
};

}  // namespace

void resetExifForPixels(std::span<std::uint8_t> tiff, int width, int height) { ExifPatcher(tiff).apply(width, height); }

void removeExifLocation(std::span<std::uint8_t> tiff) { ExifPatcher(tiff).removeLocation(); }

std::optional<PixelDensity> exifResolution(std::span<const std::uint8_t> tiff) {
    // The patcher only reads here.
    return ExifPatcher({const_cast<std::uint8_t*>(tiff.data()), tiff.size()}).resolution();
}

void markExifSrgb(std::span<std::uint8_t> tiff) { ExifPatcher(tiff).markSrgb(); }

void scaleExifResolution(std::span<std::uint8_t> tiff, double scale) { ExifPatcher(tiff).scaleResolution(scale); }

}  // namespace iv
