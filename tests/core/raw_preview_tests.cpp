#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/background/thumbnail_cache.h"
#include "core/metadata/image_details.h"
#include "core/model/image_source.h"
#include "test_exif.h"
#include "test_jpeg.h"

// Previews stored in camera RAW files. The files here are made by the tests, with only the parts a
// preview is found by, laid out as real ones were seen to be: an RW2 of a G80 and a G9 II, an ARW of
// an A6000. Each JPEG is of one colour, which tells which was taken.

namespace iv {
namespace {

using Bytes = std::vector<std::uint8_t>;
using test::encodeJpeg;
using test::Rgb;

constexpr std::uint16_t kShort = 3;
constexpr std::uint16_t kLong = 4;
constexpr std::uint16_t kUndefined = 7;

void put(Bytes& bytes, std::size_t at, unsigned width, std::uint32_t value) {
    bytes.resize(std::max(bytes.size(), at + width));
    for (unsigned i = 0; i < width; ++i) {
        bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}

struct Entry {
    std::uint32_t tag;
    std::uint16_t type;
    std::uint32_t count;
    std::uint32_t value;
};

// A little-endian RAW being put together: data is appended and its place returned, then the first
// directory is written at its place at the start, where room for it is kept.
struct RawFile {
    explicit RawFile(std::uint32_t magic) {
        bytes = {'I', 'I'};
        put(bytes, 2, 2, magic);
        put(bytes, 4, 4, 16);
        bytes.resize(512);
    }
    std::uint32_t append(const Bytes& data) {
        const auto at = static_cast<std::uint32_t>(bytes.size());
        bytes.insert(bytes.end(), data.begin(), data.end());
        bytes.resize((bytes.size() + 1) / 2 * 2);
        return at;
    }
    void directory(std::size_t at, const std::vector<Entry>& entries, std::uint32_t next = 0) {
        put(bytes, at, 2, static_cast<std::uint32_t>(entries.size()));
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const std::size_t e = at + 2 + 12 * i;
            put(bytes, e, 2, entries[i].tag);
            put(bytes, e + 2, 2, entries[i].type);
            put(bytes, e + 4, 4, entries[i].count);
            put(bytes, e + 8, 4, entries[i].value);
        }
        put(bytes, at + 2 + 12 * entries.size(), 4, next);
    }
    std::uint32_t appendDirectory(const std::vector<Entry>& entries) {
        const auto at = static_cast<std::uint32_t>(bytes.size());
        directory(at, entries);
        return at;
    }
    Bytes bytes;
};

Bytes jpegOf(int width, int height, Rgb color, int orientation = 0) {
    return encodeJpeg({.width = width, .height = height, .orientation = orientation, .pixel = [=](int, int) { return color; }});
}

constexpr Rgb kRed{200, 30, 30};
constexpr Rgb kBlue{30, 30, 200};

// An RW2: the sensor with borders around a photo of 4592 x 3448, and its JPEGs.
Bytes rw2(const Bytes& jpeg, const Bytes& fullJpeg, std::uint32_t orientation) {
    RawFile file(0x55);
    std::vector<Entry> entries{{2, kShort, 1, 4816}, {3, kShort, 1, 3464}, {4, kShort, 1, 8},
                               {5, kShort, 1, 8},    {6, kShort, 1, 3456}, {7, kShort, 1, 4600}};
    entries.push_back({0x2E, kUndefined, static_cast<std::uint32_t>(jpeg.size()), file.append(jpeg)});
    entries.push_back({0x112, kShort, 1, orientation});
    if (!fullJpeg.empty()) {
        entries.push_back({0x127, kUndefined, static_cast<std::uint32_t>(fullJpeg.size()), file.append(fullJpeg)});
    }
    file.directory(16, entries);
    return file.bytes;
}

struct RawFixture : testing::Test {
    RawFixture() {
        std::filesystem::create_directories(folder);
    }
    ~RawFixture() override { std::filesystem::remove_all(folder); }
    Result<std::shared_ptr<ImageSource>> open(const char* name, const Bytes& bytes) {
        const auto path = folder / name;
        test::writeFile(path, bytes);
        return openImageSource(path);
    }
    static bool isRed(ImageSource& source) {
        const auto tile = source.readTile({}, {});
        return tile && std::to_integer<int>(tile->row(0)[2]) > 150 && std::to_integer<int>(tile->row(0)[0]) < 100;  // BGR
    }
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() /
        ("iv-raw-" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
};

using RawPreviews = RawFixture;

// Why: this is the everyday case, a RAW shown by the JPEG in it. Truth: the JPEG's pixels and EXIF,
// and the size of the photo inside the sensor's borders, 4600 - 8 by 3456 - 8.
TEST_F(RawPreviews, ShowTheJpegOfAnRw2AndTellWhatItIsOf) {
    const auto source = open("p.RW2", rw2(jpegOf(192, 144, kRed, 8), {}, 8));
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{192, 144}));
    EXPECT_EQ(info.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(info.stored.container, "RW2");
    EXPECT_EQ(info.stored.previewOf, (Size{4592, 3448}));
    const auto rows = describeImage(info);
    const auto row = std::ranges::find(rows, "Preview of", &DetailRow::label);
    ASSERT_NE(row, rows.end());
    EXPECT_EQ(row->value, "3448 x 4592") << "upright, as the dimensions above it are";
    EXPECT_TRUE(rows.front().reduced) << rows.front().label;
    EXPECT_FALSE(row->reduced);
    // A JPEG of full size, a few pixels short of the RAW as a Nikon's is, is nothing to point out.
    SubimageInfo full = info;
    full.stored.previewOf = {194, 146};
    EXPECT_FALSE(describeImage(full).front().reduced);
    EXPECT_TRUE(isRed(**source));
}

// Why: newer Panasonics store a second JPEG of full size, without EXIF. Shown alone it would lie on
// its side and have no date. Truth: the larger picture, described by the smaller one's EXIF.
TEST_F(RawPreviews, TakeTheLargestJpegWithTheExifOfTheOther) {
    const Bytes small = encodeJpeg({.width = 96, .height = 64, .exif = test::exampleExifBlock(true), .pixel = [](int, int) { return kBlue; }});
    const auto source = open("p.rw2", rw2(small, jpegOf(192, 144, kRed), 6));
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{192, 144}));
    EXPECT_TRUE(isRed(**source));
    EXPECT_EQ(info.orientation, Orientation::Rotate90CW);
    EXPECT_EQ(info.exif.dateTaken, "2024-05-01 12:30:00");
    EXPECT_FALSE(info.rawExif.empty()) << "kept for a file saved from it";
}

// Why: turned by both, the picture would end up upside down. Truth: the JPEG's own says it alone.
TEST_F(RawPreviews, TurnByTheJpegsOwnOrientationOnly) {
    const auto source = open("p.rw2", rw2(jpegOf(192, 144, kRed, 1), {}, 8));
    ASSERT_TRUE(source) << source.error();
    EXPECT_EQ((*source)->subimages().front().orientation, Orientation::Normal);
}

// An ARW is an ordinary TIFF by its header, so the name tells. Its JPEG has no EXIF at all: the
// orientation and the rest come from the RAW's tags, the size of the photo from its EXIF, not from
// the slightly larger sensor data in a sub-directory.
TEST_F(RawPreviews, OfAnArwAreDescribedByTheRaw) {
    RawFile file(42);
    const Bytes jpeg = jpegOf(160, 106, kRed);
    const Bytes thumbnail = jpegOf(32, 24, kBlue);
    const std::uint32_t jpegAt = file.append(jpeg);
    const std::uint32_t thumbnailAt = file.append(thumbnail);
    const Bytes date{'2', '0', '2', '6', ':', '1', '2', ':', '1', '9', ' ', '1', '4', ':', '3', '7', ':', '4', '8', 0};
    const std::uint32_t exif = file.appendDirectory({{0x9003, 2, 20, file.append(date)}, {0xA002, kLong, 1, 6000}, {0xA003, kLong, 1, 4000}});
    const std::uint32_t raw = file.appendDirectory({{0x100, kShort, 1, 6048}, {0x101, kShort, 1, 4024}, {0x103, kShort, 1, 32767}});
    const std::uint32_t second = file.appendDirectory(
        {{0x201, kLong, 1, thumbnailAt}, {0x202, kLong, 1, static_cast<std::uint32_t>(thumbnail.size())}});
    file.directory(16, {{0x112, kShort, 1, 6}, {0x14A, kLong, 1, raw}, {0x201, kLong, 1, jpegAt},
                        {0x202, kLong, 1, static_cast<std::uint32_t>(jpeg.size())}, {0x8769, kLong, 1, exif}}, second);
    const auto source = open("d.ARW", file.bytes);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{160, 106}));
    EXPECT_EQ(info.orientation, Orientation::Rotate90CW);
    EXPECT_EQ(info.exif.dateTaken, "2026-12-19 14:37:48");
    EXPECT_EQ(info.stored.previewOf, (Size{6000, 4000}));
    EXPECT_TRUE(isRed(**source));
}

// An SRW, laid out as a file of an NX300: an ordinary TIFF, so the name tells, with two sub-directories,
// the JPEG of full size in the first and the sensor data in the second, and a thumbnail in a
// sub-directory of the second directory. Truth: the large JPEG, turned by the RAW's tag, of the size
// the EXIF says.
TEST_F(RawPreviews, OfAnSrwAreTheJpegInItsFirstSubDirectory) {
    RawFile file(42);
    const Bytes jpeg = jpegOf(171, 114, kRed);
    const Bytes thumbnail = jpegOf(32, 24, kBlue);
    const std::uint32_t jpegAt = file.append(jpeg);
    const std::uint32_t thumbnailAt = file.append(thumbnail);
    const std::uint32_t exif = file.appendDirectory({{0xA002, kLong, 1, 5472}, {0xA003, kLong, 1, 3648}});
    const std::uint32_t full = file.appendDirectory(
        {{0x201, kLong, 1, jpegAt}, {0x202, kLong, 1, static_cast<std::uint32_t>(jpeg.size())}});
    const std::uint32_t sensor = file.appendDirectory({{0x100, kShort, 1, 5546}, {0x101, kShort, 1, 3714}, {0x103, kShort, 1, 32770}});
    Bytes places;
    put(places, 0, 4, full);
    put(places, 4, 4, sensor);
    const std::uint32_t subDirectories = file.append(places);
    const std::uint32_t small = file.appendDirectory(
        {{0x201, kLong, 1, thumbnailAt}, {0x202, kLong, 1, static_cast<std::uint32_t>(thumbnail.size())}});
    const std::uint32_t second = file.appendDirectory({{0x14A, kLong, 1, small}});
    file.directory(16, {{0x112, kShort, 1, 6}, {0x14A, kLong, 2, subDirectories}, {0x8769, kLong, 1, exif}}, second);
    const auto source = open("SAM_0001.SRW", file.bytes);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{171, 114}));
    EXPECT_EQ(info.orientation, Orientation::Rotate90CW);
    EXPECT_EQ(info.stored.previewOf, (Size{5472, 3648}));
    EXPECT_TRUE(isRed(**source));
    const auto extensions = supportedExtensions();
    EXPECT_NE(std::ranges::find(extensions, "srw"), extensions.end()) << "offered in folders and dialogs";
}

// Fujifilm's own format, big-endian: a list of parts at byte 84, the JPEG with its EXIF, and tags
// with the photo's height and width, as in a file of an X100V.
Bytes raf(const Bytes& jpeg, std::uint32_t height = 4160, std::uint32_t width = 6240) {
    Bytes bytes(148);
    std::ranges::copy(std::string_view("FUJIFILMCCD-RAW "), bytes.begin());
    const auto number = [&](std::size_t at, unsigned width, std::uint32_t value) {
        for (unsigned i = 0; i < width; ++i) {
            bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * (width - 1 - i)));
        }
    };
    bytes.insert(bytes.end(), jpeg.begin(), jpeg.end());
    const std::size_t tags = bytes.size();
    bytes.resize(tags + 4 + 2 * 8);
    number(84, 4, 148);
    number(88, 4, static_cast<std::uint32_t>(jpeg.size()));
    number(92, 4, static_cast<std::uint32_t>(tags));
    number(96, 4, 20);
    number(tags, 4, 2);
    const std::uint32_t values[2][4] = {{0x100, 4, 4182, 6384}, {0x111, 4, height, width}};
    for (std::size_t i = 0; i < 2; ++i) {
        for (std::size_t k = 0; k < 4; ++k) {
            number(tags + 4 + 8 * i + 2 * k, 2, values[i][k]);
        }
    }
    return bytes;
}

TEST_F(RawPreviews, OfARafAreFoundByItsListOfParts) {
    const Bytes whole = raf(jpegOf(192, 128, kRed, 8));
    const auto source = open("f.RAF", whole);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{192, 128}));
    EXPECT_EQ(info.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(info.stored.container, "RAF");
    EXPECT_EQ(info.stored.previewOf, (Size{6240, 4160}));
    EXPECT_TRUE(isRed(**source));
    // A FinePix S5 Pro says half the rows.
    const auto doubled = open("s.RAF", raf(jpegOf(192, 128, kRed), 1424, 4256));
    ASSERT_TRUE(doubled) << doubled.error();
    EXPECT_EQ((*doubled)->subimages().front().stored.previewOf, (Size{4256, 2848}));
    for (std::size_t length = 0; length < whole.size(); length += 7) {
        (void)open("cut.raf", Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length)));
    }
}

// Why: a DNG of a Ricoh GR IV lay on its side. Its directories are at the end, after the picture data,
// and were looked for at the start only. Truth: orientation, date and the cropped size, with the
// directories 2 MB into the file.
TEST_F(RawPreviews, AreDescribedByTagsAnywhereInTheFile) {
    RawFile file(42);
    const Bytes jpeg = jpegOf(96, 64, kRed);
    const std::uint32_t jpegAt = file.append(jpeg);
    file.append(Bytes(2u << 20));
    const Bytes date{'2', '0', '2', '5', ':', '0', '8', ':', '2', '6', ' ', '1', '7', ':', '2', '5', ':', '1', '9', 0};
    Bytes crop;
    put(crop, 0, 4, 6192);
    put(crop, 4, 4, 4128);
    const std::uint32_t exif = file.appendDirectory({{0x9003, 2, 20, file.append(date)}});
    const std::uint32_t raw = file.appendDirectory({{0x100, kLong, 1, 6304}, {0x101, kLong, 1, 4224}, {0xC620, kLong, 2, file.append(crop)}});
    const std::uint32_t first = file.appendDirectory({{0x111, kLong, 1, jpegAt}, {0x112, kShort, 1, 8},
        {0x117, kLong, 1, static_cast<std::uint32_t>(jpeg.size())}, {0x14A, kLong, 1, raw}, {0x8769, kLong, 1, exif}});
    put(file.bytes, 4, 4, first);
    const auto source = open("r.dng", file.bytes);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(info.exif.dateTaken, "2025-08-26 17:25:19");
    EXPECT_EQ(info.stored.previewOf, (Size{6192, 4128}));
}

// Why: EXIF in the JPEG that says nothing of the orientation is not the same as EXIF saying it is
// upright; then the RAW's own counts.
TEST_F(RawPreviews, TurnByTheRawWhenTheJpegDoesNotSay) {
    const Bytes jpeg = encodeJpeg({.width = 96, .height = 64, .exif = test::panasonicExifBlock("LUMIX")});
    const auto source = open("p.rw2", rw2(jpeg, {}, 8));
    ASSERT_TRUE(source) << source.error();
    EXPECT_EQ((*source)->subimages().front().exif.lens, "LUMIX");
    EXPECT_EQ((*source)->subimages().front().orientation, Orientation::Rotate270CW);
}

// Olympus has its larger JPEG behind the maker note, with offsets from the note's start, as seen in
// files of an OM-5; the JPEG has no EXIF. Truth: it, not the thumbnail, and the crop said there.
TEST_F(RawPreviews, OfAnOrfAreFoundBehindTheMakerNote) {
    RawFile note(42);  // only to put bytes together: the note's offsets are from its start
    const std::string_view signature("OM SYSTEM\0\0\0II\x04\0", 16);
    std::ranges::copy(signature, note.bytes.begin());
    const Bytes jpeg = jpegOf(160, 120, kRed);
    const std::uint32_t settings = note.appendDirectory(
        {{0x100, kLong, 1, 1}, {0x101, kLong, 1, note.append(jpeg)}, {0x102, kLong, 1, static_cast<std::uint32_t>(jpeg.size())}});
    const std::uint32_t processing = note.appendDirectory({{0x614, kLong, 1, 5184}, {0x615, kLong, 1, 3888}});
    note.directory(16, {{0x2020, 13, 1, settings}, {0x2040, 13, 1, processing}});

    RawFile file(0x4F52);  // "RO"
    const std::uint32_t exif = file.appendDirectory(
        {{0x927C, kUndefined, static_cast<std::uint32_t>(note.bytes.size()), file.append(note.bytes)}});
    file.directory(16, {{0x100, kLong, 1, 5240}, {0x101, kLong, 1, 3912}, {0x112, kShort, 1, 8}, {0x8769, kLong, 1, exif}});
    const auto source = open("o.ORF", file.bytes);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{160, 120}));
    EXPECT_EQ(info.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(info.stored.previewOf, (Size{5184, 3888}));
    EXPECT_TRUE(isRed(**source));
    for (std::size_t length = 0; length < file.bytes.size(); length += 11) {
        (void)open("cut.orf", Bytes(file.bytes.begin(), file.bytes.begin() + static_cast<std::ptrdiff_t>(length)));
    }
}

void putBig(Bytes& bytes, unsigned width, std::uint64_t value) {
    for (unsigned i = 0; i < width; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * (width - 1 - i))));
    }
}

Bytes box(std::string_view name, std::initializer_list<Bytes> parts) {
    Bytes inside;
    for (const Bytes& part : parts) {
        inside.insert(inside.end(), part.begin(), part.end());
    }
    Bytes bytes;
    putBig(bytes, 4, inside.size() + 8);
    bytes.insert(bytes.end(), name.begin(), name.end());
    bytes.insert(bytes.end(), inside.begin(), inside.end());
    return bytes;
}

// CR3, as seen in files of an R1: the tags in TIFF structures of their own inside a box of Canon's,
// and the JPEG as the only sample of a track, beside a track of RAW data, which is no JPEG.
TEST_F(RawPreviews, OfACr3AreATrackWithTagsInBoxes) {
    const Bytes jpeg = jpegOf(120, 80, kRed);
    const Bytes raw(5000, 0x55);
    RawFile first(42);
    first.directory(16, {{0x100, kShort, 1, 6000}, {0x101, kShort, 1, 4000}, {0x112, kShort, 1, 8}});
    RawFile photo(42);
    const Bytes date{'2', '0', '2', '4', ':', '0', '6', ':', '2', '7', ' ', '2', '2', ':', '4', '0', ':', '5', '4', 0};
    photo.directory(16, {{0x9003, 2, 20, photo.append(date)}, {0x8827, kShort, 1, 640}});

    const auto track = [](std::uint64_t at, std::uint64_t size) {
        Bytes sizes;
        putBig(sizes, 4, 0);
        putBig(sizes, 4, 0);
        putBig(sizes, 4, 1);
        putBig(sizes, 4, size);
        Bytes offsets;
        putBig(offsets, 4, 0);
        putBig(offsets, 4, 1);
        putBig(offsets, 8, at);
        return box("trak", {box("mdia", {box("minf", {box("stbl", {box("stsz", {sizes}), box("co64", {offsets})})})})});
    };
    const Bytes uuid{0x85, 0xc0, 0xb6, 0x87, 0x82, 0x0f, 0x11, 0xe0, 0x81, 0x11, 0xf4, 0xce, 0x46, 0x2b, 0x6a, 0x48};
    const auto head = [&](std::uint64_t at) {
        Bytes bytes = box("ftyp", {Bytes{'c', 'r', 'x', ' ', 0, 0, 0, 1}});
        const Bytes moov = box("moov", {box("uuid", {uuid, box("CMT1", {first.bytes}), box("CMT2", {photo.bytes})}),
                                        track(at, raw.size()), track(at + raw.size(), jpeg.size())});
        bytes.insert(bytes.end(), moov.begin(), moov.end());
        return bytes;
    };
    Bytes file = head(head(0).size() + 8);
    const Bytes data = box("mdat", {raw, jpeg});
    file.insert(file.end(), data.begin(), data.end());

    const auto source = open("c.CR3", file);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& info = (*source)->subimages().front();
    EXPECT_EQ(info.levels.front().size, (Size{120, 80}));
    EXPECT_EQ(info.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(info.exif.dateTaken, "2024-06-27 22:40:54");
    EXPECT_EQ(info.exif.iso, 640);
    EXPECT_EQ(info.stored.previewOf, (Size{6000, 4000}));
    EXPECT_TRUE(isRed(**source));
    for (std::size_t length = 0; length < file.size(); length += 17) {
        (void)open("cut.cr3", Bytes(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length)));
    }
}

// A heap of a CRW: the data, then a directory of tag, length and place, then where that starts.
Bytes heap(const std::vector<std::pair<std::uint32_t, Bytes>>& items) {
    Bytes bytes;
    std::vector<std::uint32_t> places;
    for (const auto& [tag, data] : items) {
        places.push_back(static_cast<std::uint32_t>(bytes.size()));
        bytes.insert(bytes.end(), data.begin(), data.end());
    }
    const auto directory = static_cast<std::uint32_t>(bytes.size());
    put(bytes, bytes.size(), 2, static_cast<std::uint32_t>(items.size()));
    for (std::size_t i = 0; i < items.size(); ++i) {
        put(bytes, bytes.size(), 2, items[i].first);
        put(bytes, bytes.size(), 4, static_cast<std::uint32_t>(items[i].second.size()));
        put(bytes, bytes.size(), 4, places[i]);
    }
    put(bytes, bytes.size(), 4, directory);
    return bytes;
}

// CRW, of a PowerShot G6: nothing in it is EXIF, so camera, time and turn come from Canon's tags.
TEST_F(RawPreviews, OfACrwAreInItsHeapWithCameraAndTime) {
    Bytes info;
    put(info, 0, 4, 3072);
    put(info, 4, 4, 2304);
    put(info, 12, 4, 270);
    Bytes time;
    put(time, 0, 4, 1200238602);  // 2008-01-13 15:36:42, by the camera's clock
    const std::string_view names("Canon\0Canon PowerShot G6\0", 26);
    const Bytes tags = heap({{0x080A, Bytes(names.begin(), names.end())}, {0x1810, info}, {0x180E, time}});
    const Bytes body = heap({{0x2007, jpegOf(96, 72, kRed)}, {0x300A, tags}});
    Bytes file{'I', 'I', 26, 0, 0, 0, 'H', 'E', 'A', 'P', 'C', 'C', 'D', 'R'};
    file.resize(26);
    file.insert(file.end(), body.begin(), body.end());

    const auto source = open("c.crw", file);
    ASSERT_TRUE(source) << source.error();
    const SubimageInfo& found = (*source)->subimages().front();
    EXPECT_EQ(found.levels.front().size, (Size{96, 72}));
    EXPECT_EQ(found.orientation, Orientation::Rotate270CW);
    EXPECT_EQ(found.exif.model, "Canon PowerShot G6");
    EXPECT_EQ(found.exif.dateTaken, "2008-01-13 15:36:42");
    EXPECT_EQ(found.stored.previewOf, (Size{3072, 2304}));
    for (std::size_t length = 0; length < file.size(); length += 7) {
        (void)open("cut.crw", Bytes(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length)));
    }
}

// Why: the EXIF of a Sony R1 gives the size of the preview, which would pass for the photo's. Truth: the
// RAW data's size, as nothing better is told.
TEST_F(RawPreviews, AreNotOfThemselves) {
    RawFile file(42);
    const Bytes jpeg = jpegOf(96, 64, kRed);
    const std::uint32_t jpegAt = file.append(jpeg);
    const std::uint32_t exif = file.appendDirectory({{0xA002, kLong, 1, 96}, {0xA003, kLong, 1, 64}});
    const std::uint32_t raw = file.appendDirectory({{0x100, kLong, 1, 3984}, {0x101, kLong, 1, 2608}});
    file.directory(16, {{0x14A, kLong, 1, raw}, {0x201, kLong, 1, jpegAt}, {0x202, kLong, 1, static_cast<std::uint32_t>(jpeg.size())},
                        {0x8769, kLong, 1, exif}});
    const auto source = open("r.sr2", file.bytes);
    ASSERT_TRUE(source) << source.error();
    EXPECT_EQ((*source)->subimages().front().stored.previewOf, (Size{3984, 2608}));
}

// A frame of a cinema camera: 12-bit sensor data as a DNG and nothing else. Truth: the reason is that
// there is no preview, not what libtiff thinks of 12 bits.
TEST_F(RawPreviews, MissingFromADngAreSaidToBe) {
    RawFile file(42);
    const std::uint32_t data = file.append(Bytes(96));
    file.directory(16, {{0x100, kLong, 1, 8}, {0x101, kLong, 1, 8}, {0x102, kShort, 1, 12}, {0x103, kShort, 1, 1},
                        {0x106, kShort, 1, 32803}, {0x111, kLong, 1, data}, {0x115, kShort, 1, 1}, {0x116, kShort, 1, 8},
                        {0x117, kLong, 1, 96}});
    const auto source = open("b.dng", file.bytes);
    ASSERT_FALSE(source);
    EXPECT_EQ(source.error(), "camera RAW file without a preview");
}

// A DNG keeps the RAW itself as a lossless JPEG, the largest in the file and not a picture. Input: a
// frame of that kind (SOF3) beside a small preview.
TEST_F(RawPreviews, AreNotTheRawDataItself) {
    RawFile file(42);
    const Bytes lossless{0xFF, 0xD8, 0xFF, 0xC3, 0, 11, 14, 0x10, 0, 0x18, 0, 1, 1, 0x11, 0, 0xFF, 0xD9, 0};
    const Bytes preview = jpegOf(64, 48, kRed);
    const std::uint32_t sub = file.appendDirectory(
        {{0x111, kLong, 1, file.append(lossless)}, {0x117, kLong, 1, static_cast<std::uint32_t>(lossless.size())}});
    const std::uint32_t previewAt = file.append(preview);
    file.directory(16, {{0x111, kLong, 1, previewAt}, {0x117, kLong, 1, static_cast<std::uint32_t>(preview.size())},
                        {0x14A, kLong, 1, sub}});
    const auto source = open("d.dng", file.bytes);
    ASSERT_TRUE(source) << source.error();
    EXPECT_EQ((*source)->subimages().front().levels.front().size, (Size{64, 48}));
}

// Why: sorting by Date Taken remembers each file's time, and a format read only by a later version
// must not be remembered as having none. Input: an RW2 and a file nothing reads.
TEST_F(RawPreviews, GiveTheTimeTakenAndForgetWhatCannotBeRead) {
    const auto cache = ThumbnailCache::open(folder / "cache.db", 1 << 20);
    ASSERT_NE(cache, nullptr);
    const auto known = [&](const std::filesystem::path& path) {
        return cache->captureTime(thumbnailCachePath(path), thumbnailCacheTime(std::filesystem::last_write_time(path)),
                                  std::filesystem::file_size(path));
    };
    const Bytes dated = encodeJpeg({.width = 96, .height = 64, .exif = test::exampleExifBlock(true)});
    test::writeFile(folder / "p.rw2", rw2(dated, {}, 1));
    test::writeFile(folder / "q.x3f", Bytes(64, 1));
    EXPECT_EQ(cachedCaptureTime(cache.get(), folder / "p.rw2", {}), "2024-05-01 12:30:00");
    EXPECT_EQ(known(folder / "p.rw2"), "2024-05-01 12:30:00");
    EXPECT_EQ(cachedCaptureTime(cache.get(), folder / "q.x3f", {}), "");
    EXPECT_EQ(known(folder / "q.x3f"), std::nullopt);
}

// Why: a photo at ISO 102400 was said to be at 65535, the most the old tag holds. Truth: the tag
// added for larger ones, and the old one when nothing larger is given.
TEST(Exif, GivesAnIsoTooLargeForItsTag) {
    const auto isoOf = [](std::uint32_t iso, std::uint32_t index) {
        RawFile file(42);
        const std::uint32_t exif = file.appendDirectory({{0x8827, kShort, 1, iso}, {0x8832, kLong, 1, index}});
        file.directory(16, {{0x8769, kLong, 1, exif}});
        return parseExif(file.bytes).iso;
    };
    EXPECT_EQ(isoOf(65535, 102400), 102400);
    EXPECT_EQ(isoOf(65535, 0), 65535);
    EXPECT_EQ(isoOf(400, 102400), 400);
}

// Files are untrusted: cut short anywhere, pointing outside themselves or in circles, they give an
// error and nothing is read past the end, which the sanitizers would tell.
TEST_F(RawPreviews, SurviveDamagedFiles) {
    const Bytes whole = rw2(jpegOf(64, 48, kBlue, 8), jpegOf(96, 64, kRed), 8);
    for (std::size_t length = 0; length < whole.size(); length += length < 700 ? 13 : 97) {
        (void)open("cut.rw2", Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length)));
    }
    EXPECT_FALSE(open("short.rw2", Bytes(whole.begin(), whole.begin() + 100)));

    RawFile outside(0x55);
    outside.directory(16, {{0x2E, kUndefined, 0xFFFFFFF0, 0xFFFFFFF0}, {0x127, kUndefined, 100, 4096}, {0x14A, kLong, 0xFFFFFFFF, 16},
                           {0x8769, kLong, 1, 16}}, 16);
    EXPECT_FALSE(open("outside.rw2", outside.bytes));
}

}  // namespace
}  // namespace iv
