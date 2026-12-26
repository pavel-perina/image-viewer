#include "test_exif.h"

#include <array>
#include <string_view>

namespace iv::test {

namespace {

struct Entry {
    std::uint16_t tag;
    std::uint16_t type;
    std::uint32_t count;
    std::vector<std::uint8_t> value;
};

class Writer {
public:
    explicit Writer(bool little) : m_little(little) {}

    std::vector<std::uint8_t> u16(std::uint32_t v) const {
        return m_little ? std::vector<std::uint8_t>{std::uint8_t(v), std::uint8_t(v >> 8)}
                        : std::vector<std::uint8_t>{std::uint8_t(v >> 8), std::uint8_t(v)};
    }
    std::vector<std::uint8_t> u32(std::uint32_t v) const {
        auto low = u16(v & 0xFFFF);
        auto high = u16(v >> 16);
        auto& first = m_little ? low : high;
        const auto& second = m_little ? high : low;
        first.insert(first.end(), second.begin(), second.end());
        return first;
    }
    std::vector<std::uint8_t> rational(std::uint32_t n, std::uint32_t d) const {
        auto out = u32(n);
        const auto low = u32(d);
        out.insert(out.end(), low.begin(), low.end());
        return out;
    }
    static std::vector<std::uint8_t> text(std::string_view s) {
        std::vector<std::uint8_t> out(s.begin(), s.end());
        out.push_back(0);
        return out;
    }

    // Lays out a directory at the given offset of the TIFF structure, values after it.
    void directory(std::vector<std::uint8_t>& tiff, const std::vector<Entry>& entries) const {
        auto append = [&](const std::vector<std::uint8_t>& bytes) { tiff.insert(tiff.end(), bytes.begin(), bytes.end()); };
        append(u16(static_cast<std::uint32_t>(entries.size())));
        std::size_t valueAt = tiff.size() + entries.size() * 12 + 4;
        std::vector<std::uint8_t> values;
        for (const Entry& entry : entries) {
            append(u16(entry.tag));
            append(u16(entry.type));
            append(u32(entry.count));
            if (entry.value.size() <= 4) {
                auto inlined = entry.value;
                inlined.resize(4, 0);
                append(inlined);
            } else {
                append(u32(static_cast<std::uint32_t>(valueAt + values.size())));
                values.insert(values.end(), entry.value.begin(), entry.value.end());
            }
        }
        append(u32(0));
        append(values);
    }

private:
    bool m_little;
};

}  // namespace

std::vector<std::uint8_t> exampleExifBlock(bool littleEndian) {
    const Writer w(littleEndian);
    const auto make = Writer::text("Canon");
    const auto model = Writer::text("Canon EOS 5D");
    const auto date = Writer::text("2024:05:01 12:30:00");
    const auto lens = Writer::text("EF 50mm f/1.4");
    const auto software = Writer::text("Camera firmware 1.2");

    constexpr std::uint16_t kByte = 1, kAscii = 2, kShort = 3, kLong = 4, kRational = 5, kSRational = 10;
    std::vector<std::uint8_t> exifIfd;
    // The directory is placed at a known offset, so first build it to learn the sizes.
    const auto buildExif = [&](std::size_t at) {
        std::vector<std::uint8_t> out(at, 0);
        w.directory(out, {
                             {0x829A, kRational, 1, w.rational(1, 250)},
                             {0x829D, kRational, 1, w.rational(28, 10)},
                             {0x8827, kShort, 1, w.u16(400)},
                             {0x9003, kAscii, static_cast<std::uint32_t>(date.size()), date},
                             {0x9204, kSRational, 1, w.rational(static_cast<std::uint32_t>(-2), 3)},
                             {0x9207, kShort, 1, w.u16(5)},
                             {0x9208, kShort, 1, w.u16(10)},
                             {0x920A, kRational, 1, w.rational(50, 1)},
                             {0xA403, kShort, 1, w.u16(1)},
                             {0xA405, kShort, 1, w.u16(75)},
                             {0xA434, kAscii, static_cast<std::uint32_t>(lens.size()), lens},
                         });
        return out;
    };

    // 49°11'30.6" N, 16°36'18" E, 234.5 m above sea level.
    const auto degrees = [&](std::uint32_t d, std::uint32_t m, std::uint32_t tenthsOfSeconds) {
        auto out = w.rational(d, 1);
        for (const auto& part : {w.rational(m, 1), w.rational(tenthsOfSeconds, 10)}) {
            out.insert(out.end(), part.begin(), part.end());
        }
        return out;
    };
    const auto buildGps = [&](std::size_t at) {
        std::vector<std::uint8_t> out(at, 0);
        w.directory(out, {
                             {1, kAscii, 2, Writer::text("N")},
                             {2, kRational, 3, degrees(49, 11, 306)},
                             {3, kAscii, 2, Writer::text("E")},
                             {4, kRational, 3, degrees(16, 36, 180)},
                             {5, kByte, 1, {0}},
                             {6, kRational, 1, w.rational(2345, 10)},
                         });
        return out;
    };

    // The main directory comes first, then the EXIF and GPS directories after its values.
    const auto buildMain = [&](std::uint32_t exifOffset, std::uint32_t gpsOffset) {
        std::vector<std::uint8_t> out;
        out.push_back(littleEndian ? 'I' : 'M');
        out.push_back(littleEndian ? 'I' : 'M');
        const auto magic = w.u16(42);
        out.insert(out.end(), magic.begin(), magic.end());
        const auto first = w.u32(8);
        out.insert(out.end(), first.begin(), first.end());
        w.directory(out, {
                             {0x010F, kAscii, static_cast<std::uint32_t>(make.size()), make},
                             {0x0110, kAscii, static_cast<std::uint32_t>(model.size()), model},
                             {0x0112, kShort, 1, w.u16(6)},
                             {0x0131, kAscii, static_cast<std::uint32_t>(software.size()), software},
                             {0x8769, kLong, 1, w.u32(exifOffset)},
                             {0x8825, kLong, 1, w.u32(gpsOffset)},
                         });
        return out;
    };

    const std::size_t exifAt = buildMain(0, 0).size();
    const std::vector<std::uint8_t> withExif = buildExif(exifAt);
    const std::size_t gpsAt = withExif.size();
    std::vector<std::uint8_t> tiff = buildMain(static_cast<std::uint32_t>(exifAt), static_cast<std::uint32_t>(gpsAt));
    tiff.insert(tiff.end(), withExif.begin() + static_cast<std::ptrdiff_t>(exifAt), withExif.end());
    const std::vector<std::uint8_t> withGps = buildGps(gpsAt);
    tiff.insert(tiff.end(), withGps.begin() + static_cast<std::ptrdiff_t>(gpsAt), withGps.end());

    std::vector<std::uint8_t> block{'E', 'x', 'i', 'f', 0, 0};
    block.insert(block.end(), tiff.begin(), tiff.end());
    return block;
}

std::vector<std::uint8_t> panasonicExifBlock(std::string_view lens, PanasonicLook look) {
    const Writer w(true);
    const auto make = Writer::text("Panasonic");
    const auto name = Writer::text(lens);
    std::vector<std::uint8_t> tiff{'I', 'I', 42, 0, 8, 0, 0, 0};
    // Each directory follows the one before, so its place is known once that one is written: the
    // main one is a count, two entries, the next offset and the make.
    const std::size_t exifAt = tiff.size() + 2 + 2 * 12 + 4 + make.size();
    w.directory(tiff, {{0x010F, 2, static_cast<std::uint32_t>(make.size()), make},
                       {0x8769, 4, 1, w.u32(static_cast<std::uint32_t>(exifAt))}});
    // As the G9 II writes names: in fields of one size, zeros after the text.
    const auto padded = [](std::string_view text, std::size_t size) {
        std::vector<std::uint8_t> field(text.begin(), text.end());
        field.resize(size);
        return field;
    };
    // The note's offsets count from the start of the structure, so it is written in its place.
    std::vector<std::uint8_t> note(exifAt + 2 + 12 + 4, 0);
    const std::size_t noteAt = note.size();
    const std::string_view signature{"Panasonic\0\0\0", 12};
    note.insert(note.end(), signature.begin(), signature.end());
    w.directory(note, {{0x0003, 3, 1, w.u16(look.whiteBalance)},
                       {0x0042, 3, 1, w.u16(look.filmMode)},
                       {0x0044, 3, 1, w.u16(look.kelvin)},
                       {0x0051, 2, static_cast<std::uint32_t>(name.size()), name},
                       {0x0089, 3, 1, w.u16(look.photoStyle)},
                       {0x00AC, 3, 1, w.u16(look.filter)},
                       {0x00D5, 7, 64, padded(look.custom, 64)},
                       {0x00F1, 2, 256, padded(look.lut, 256)},
                       {0x00F3, 1, 1, {look.lutOpacity}},
                       {0x8000, 7, 4, padded(look.version, 4)}});
    note.erase(note.begin(), note.begin() + static_cast<std::ptrdiff_t>(noteAt));
    w.directory(tiff, {{0x927C, 7, static_cast<std::uint32_t>(note.size()), note}});
    std::vector<std::uint8_t> block{'E', 'x', 'i', 'f', 0, 0};
    block.insert(block.end(), tiff.begin(), tiff.end());
    return block;
}

std::vector<std::uint8_t> fujiExifBlock(bool littleEndian, int filmMode, int saturation) {
    // The note is little-endian in either block.
    const auto low = [](int value) { return static_cast<std::uint8_t>(value & 0xFF); };
    const auto high = [](int value) { return static_cast<std::uint8_t>(value >> 8); };
    const auto count = static_cast<std::uint8_t>((filmMode >= 0) + (saturation >= 0));
    std::vector<std::uint8_t> note{'F', 'U', 'J', 'I', 'F', 'I', 'L', 'M', 12, 0, 0, 0, count, 0};
    const auto add = [&](int tag, int value) {
        if (value >= 0) {
            note.insert(note.end(), {low(tag), high(tag), 3, 0, 1, 0, 0, 0, low(value), high(value), 0, 0});
        }
    };
    add(0x1003, saturation);
    add(0x1401, filmMode);
    note.insert(note.end(), 4, 0);

    const Writer w(littleEndian);
    std::vector<std::uint8_t> tiff = littleEndian ? std::vector<std::uint8_t>{'I', 'I', 42, 0, 8, 0, 0, 0}
                                                  : std::vector<std::uint8_t>{'M', 'M', 0, 42, 0, 0, 0, 8};
    const std::size_t exifAt = tiff.size() + 2 + 12 + 4;
    w.directory(tiff, {{0x8769, 4, 1, w.u32(static_cast<std::uint32_t>(exifAt))}});
    w.directory(tiff, {{0x927C, 7, static_cast<std::uint32_t>(note.size()), note}});
    std::vector<std::uint8_t> block{'E', 'x', 'i', 'f', 0, 0};
    block.insert(block.end(), tiff.begin(), tiff.end());
    return block;
}

std::vector<std::uint8_t> densityExifBlock(double perUnit, int unit, std::string_view description) {
    const Writer w(true);
    constexpr std::uint16_t kAscii = 2, kShort = 3, kRational = 5;
    std::vector<Entry> entries;
    if (!description.empty()) {
        const auto text = Writer::text(description);
        entries.push_back({0x010E, kAscii, static_cast<std::uint32_t>(text.size()), text});
    }
    if (perUnit > 0) {
        const auto value = w.rational(static_cast<std::uint32_t>(perUnit * 1000 + 0.5), 1000);
        entries.push_back({0x011A, kRational, 1, value});
        entries.push_back({0x011B, kRational, 1, value});
        entries.push_back({0x0128, kShort, 1, w.u16(static_cast<std::uint32_t>(unit))});
    }
    std::vector<std::uint8_t> block{'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0};
    std::vector<std::uint8_t> tiff(block.begin() + 6, block.end());
    w.directory(tiff, entries);
    block.resize(6);
    block.insert(block.end(), tiff.begin(), tiff.end());
    return block;
}

}  // namespace iv::test
