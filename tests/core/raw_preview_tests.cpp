#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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

// Fujifilm's own format, big-endian: a list of parts at byte 84, the JPEG with its EXIF, and tags
// with the photo's height and width, as in a file of an X100V.
Bytes raf(const Bytes& jpeg) {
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
    const std::uint32_t values[2][4] = {{0x100, 4, 4182, 6384}, {0x111, 4, 4160, 6240}};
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
