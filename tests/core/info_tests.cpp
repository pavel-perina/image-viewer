#include <gtest/gtest.h>

#include <tiffio.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <numeric>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "core/metadata/exif.h"
#include "core/color/histogram.h"
#include "core/metadata/image_details.h"
#include "core/model/image_source.h"
#include "test_exif.h"
#include "test_jpeg.h"
#include "test_tiff.h"

using namespace iv;
using test::Rgb;
using test::TiffImage;
using test::writeTiff;

namespace {

std::filesystem::path tempFile(const std::string& name) {
    return std::filesystem::temp_directory_path() / ("iv_info_" + name);
}

std::uint64_t total(const std::vector<std::uint64_t>& counts) {
    return std::accumulate(counts.begin(), counts.end(), std::uint64_t{0});
}

std::string valueOf(const std::vector<DetailRow>& rows, const std::string& label) {
    const auto it = std::ranges::find(rows, label, &DetailRow::label);
    return it == rows.end() ? std::string() : it->value;
}

}  // namespace

TEST(Histogram, EightBitRgbCountsEachChannelInTheRightOrder) {
    const ImageBuffer image = ImageBuffer::create({2, 1}, PixelFormat::Bgrx8);
    const std::array<std::uint8_t, 8> pixels{10, 20, 30, 255, 40, 50, 60, 255};  // BGRX
    std::memcpy(image.row(0), pixels.data(), pixels.size());
    const std::array tiles{image};
    const Histogram histogram = histogramOf(tiles);
    EXPECT_FALSE(histogram.gray);
    EXPECT_EQ(histogram.binCount(), 256);
    EXPECT_EQ(histogram.channels[0][30], 1u);  // red
    EXPECT_EQ(histogram.channels[1][20], 1u);  // green
    EXPECT_EQ(histogram.channels[2][10], 1u);  // blue
    EXPECT_EQ(histogram.channels[0][60], 1u);
    EXPECT_EQ(total(histogram.channels[0]), 2u);
}

TEST(Histogram, EqualChannelsAreGray) {
    const ImageBuffer image = ImageBuffer::create({4, 4}, PixelFormat::Bgrx8);
    std::memset(image.data(), 77, image.stride() * 4);
    const std::array tiles{image};
    const Histogram histogram = histogramOf(tiles);
    EXPECT_TRUE(histogram.gray);
    EXPECT_EQ(histogram.channels[0][77], 16u);
    EXPECT_TRUE(histogram.channels[1].empty());
}

TEST(Histogram, SixteenBitUsesAllBins) {
    const ImageBuffer gray = ImageBuffer::create({3, 1}, PixelFormat::Gray16);
    const std::array<std::uint16_t, 3> values{0, 40000, 65535};
    std::memcpy(gray.row(0), values.data(), sizeof(values));
    const std::array tiles{gray};
    const Histogram histogram = histogramOf(tiles);
    EXPECT_TRUE(histogram.gray);
    EXPECT_EQ(histogram.bitsPerBin, 16);
    EXPECT_EQ(histogram.binCount(), 65536);
    EXPECT_EQ(histogram.high, 65535);
    EXPECT_EQ(histogram.channels[0][40000], 1u);
    EXPECT_EQ(histogram.channels[0][65535], 1u);

    const ImageBuffer rgb = ImageBuffer::create({1, 1}, PixelFormat::Rgba16);
    const std::array<std::uint16_t, 4> pixel{1000, 2000, 3000, 65535};
    std::memcpy(rgb.row(0), pixel.data(), sizeof(pixel));
    const std::array rgbTiles{rgb};
    const Histogram color = histogramOf(rgbTiles);
    EXPECT_FALSE(color.gray);
    EXPECT_EQ(color.channels[2][3000], 1u);
    EXPECT_EQ(color.channels[0][65535], 0u);  // alpha is not counted
}

TEST(Histogram, FloatRangeComesFromTheDataAndSkipsNonFinite) {
    const ImageBuffer image = ImageBuffer::create({5, 1}, PixelFormat::Gray32F);
    const std::array<float, 5> values{-2.0F, 2.0F, 2.0F, std::numeric_limits<float>::quiet_NaN(),
                                      std::numeric_limits<float>::infinity()};
    std::memcpy(image.row(0), values.data(), sizeof(values));
    const std::array tiles{image};
    const Histogram histogram = histogramOf(tiles);
    EXPECT_EQ(histogram.bitsPerBin, 0);
    EXPECT_EQ(histogram.low, -2.0);
    EXPECT_EQ(histogram.high, 2.0);
    EXPECT_EQ(total(histogram.channels[0]), 3u);
    EXPECT_EQ(histogram.channels[0].front(), 1u);
    EXPECT_EQ(histogram.channels[0].back(), 2u);
}

TEST(Histogram, ChoosesAReasonableLevel) {
    const auto levels = [](std::initializer_list<int> widths) {
        std::vector<LevelInfo> out;
        for (const int width : widths) {
            out.push_back({{width, width}, {256, 256}});
        }
        return out;
    };
    // The smallest level with a megapixel, not the full 144 MP and not the tiny one.
    EXPECT_EQ(histogramLevel(levels({12000, 6000, 3000, 1500, 750, 375})), 3);
    // A small image is measured in full.
    EXPECT_EQ(histogramLevel(levels({800})), 0);
    EXPECT_EQ(histogramLevel(levels({800, 400, 200})), 0);
    // Rather a small level than reading a huge one.
    EXPECT_EQ(histogramLevel(levels({12000, 300})), 1);
    // A single huge level has no alternative.
    EXPECT_EQ(histogramLevel(levels({12000})), 0);
}

TEST(Histogram, CountsOnlyRealPixelsAcrossTilesAndUsesAReducedLevel) {
    const auto path = tempFile("hist.tif");
    TiffImage full;
    full.width = 3000;
    full.height = 3000;
    full.tileSize = 256;
    full.pixel = [](int, int) { return Rgb{200, 200, 200}; };
    TiffImage reduced = full;
    reduced.width = 1100;
    reduced.height = 1050;  // partial tiles on both edges
    reduced.reduced = true;
    reduced.pixel = [](int, int) { return Rgb{100, 100, 100}; };
    writeTiff(path, {full, reduced});

    auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    const auto histogram = computeHistogram(**source, 0, {});
    ASSERT_TRUE(histogram.has_value()) << histogram.error();
    EXPECT_EQ(histogram->measuredSize, (Size{1100, 1050}));
    EXPECT_EQ(histogram->channels[0][100], 1100u * 1050u);
    EXPECT_EQ(total(histogram->channels[0]), 1100u * 1050u);
    source->reset();  // Windows cannot delete a file that is open
    std::filesystem::remove(path);
}

// Why: Levels show what their handles act on, the picture after white balance and exposure.
// Input: a gray TIFF at 60 of 255 and an edit of +2 EV. The truth: the counts sit where the edit
// puts 60, four times the light, as applyColor gives it for one pixel.
TEST(Histogram, WithAnEditCountsThePictureAsTheEditLeavesIt) {
    const auto path = tempFile("edited.tif");
    TiffImage image;
    image.pixel = [](int, int) { return Rgb{60, 60, 60}; };
    writeTiff(path, {image});
    auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    ColorEdit edit;
    edit.exposure = 2;
    const auto histogram = computeHistogram(**source, 0, {}, &edit);
    ASSERT_TRUE(histogram.has_value()) << histogram.error();

    const ImageBuffer pixel = ImageBuffer::create({1, 1}, PixelFormat::Bgrx8);
    std::memset(pixel.row(0), 60, 4);
    const int expected = std::to_integer<int>(*applyColor(pixel, edit).row(0));
    EXPECT_GT(expected, 100);
    EXPECT_EQ(histogram->channels[0][static_cast<std::size_t>(expected)], total(histogram->channels[0]));
    EXPECT_EQ(histogram->channels[0][60], 0u);
    source->reset();
    std::filesystem::remove(path);
}

TEST(Histogram, CancelsAndRejectsMissingPages) {
    const auto path = tempFile("cancel.tif");
    writeTiff(path, {TiffImage{}});
    auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value());
    std::stop_source stop;
    stop.request_stop();
    const auto cancelled = computeHistogram(**source, 0, stop.get_token());
    ASSERT_FALSE(cancelled.has_value());
    EXPECT_EQ(cancelled.error(), "cancelled");
    EXPECT_FALSE(computeHistogram(**source, 7, {}).has_value());
    source->reset();
    std::filesystem::remove(path);
}

class ExifEndian : public testing::TestWithParam<bool> {};

TEST_P(ExifEndian, ReadsEveryField) {
    const ExifData exif = parseExif(test::exampleExifBlock(GetParam()));
    EXPECT_TRUE(exif.present);
    EXPECT_EQ(exif.orientation, Orientation::Rotate90CW);
    EXPECT_EQ(exif.make, "Canon");
    EXPECT_EQ(exif.model, "Canon EOS 5D");
    EXPECT_EQ(exif.lens, "EF 50mm f/1.4");
    EXPECT_EQ(exif.software, "Camera firmware 1.2");
    EXPECT_EQ(exif.lightSource, 10);
    EXPECT_EQ(exif.dateTaken, "2024-05-01 12:30:00");
    EXPECT_DOUBLE_EQ(*exif.exposureSeconds, 1.0 / 250);
    EXPECT_DOUBLE_EQ(*exif.fNumber, 2.8);
    EXPECT_DOUBLE_EQ(*exif.focalLength, 50);
    EXPECT_DOUBLE_EQ(*exif.focalLength35mm, 75);
    EXPECT_DOUBLE_EQ(*exif.exposureBias, -2.0 / 3);
    EXPECT_EQ(*exif.iso, 400);
    EXPECT_EQ(*exif.meteringMode, 5);
    EXPECT_EQ(*exif.whiteBalance, 1);
    EXPECT_NEAR(*exif.latitude, 49 + 11 / 60.0 + 30.6 / 3600, 1e-9);
    EXPECT_NEAR(*exif.longitude, 16 + 36 / 60.0 + 18 / 3600.0, 1e-9);
    EXPECT_DOUBLE_EQ(*exif.altitude, 234.5);
}

INSTANTIATE_TEST_SUITE_P(Both, ExifEndian, testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) { return info.param ? "Little" : "Big"; });

TEST(Exif, SurvivesCorruptionAtEveryByte) {
    const std::vector<std::uint8_t> block = test::exampleExifBlock(true);
    for (std::size_t at = 0; at < block.size(); ++at) {
        for (const std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0xFF}, std::uint8_t{0x7F}}) {
            std::vector<std::uint8_t> copy = block;
            copy[at] = value;
            (void)parseExif(copy);
        }
        (void)parseExif(std::span(block).first(at));  // truncated here
    }
}

// Why: a G9 II photo showed no lens: Panasonic writes it in its maker note only. Input: a made-up
// block with such a note; the same with the name turned to bytes that are no text, as when a
// program moved the note; and every byte of it damaged, and cut short. The truth: the name; no
// lens rather than noise; and no crash.
TEST(Exif, ReadsTheLensFromAPanasonicMakerNote) {
    const std::vector<std::uint8_t> block = test::panasonicExifBlock("LUMIX G VARIO 12-60/F3.5-5.6");
    EXPECT_EQ(parseExif(block).lens, "LUMIX G VARIO 12-60/F3.5-5.6");
    std::vector<std::uint8_t> moved = block;
    const std::string_view name = "LUMIX";
    const auto at = std::search(moved.begin(), moved.end(), name.begin(), name.end());
    ASSERT_NE(at, moved.end());
    *at = 0x03;
    EXPECT_EQ(parseExif(moved).lens, "");
    for (std::size_t i = 0; i < block.size(); ++i) {
        for (const std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0xFF}, std::uint8_t{0x7F}}) {
            std::vector<std::uint8_t> copy = block;
            copy[i] = value;
            (void)parseExif(copy);
        }
        (void)parseExif(std::span(block).first(i));
    }
}

// Why: the look of a Panasonic's JPEG is in its maker note alone, in one tag up to about 2011 and in
// another since. Input: made-up notes with the numbers of files from a GF1, a G5 and a G9 II, a filter
// beside a colour and a black and white look, and an unknown number. Truth: the camera's names, none for
// the standard look, and no name rather than a wrong one.
TEST(Exif, ReadsThePhotoStyleOfAPanasonic) {
    const auto style = [](test::PanasonicLook look) { return parseExif(test::panasonicExifBlock("LUMIX", look)).photoStyle; };
    EXPECT_EQ(style({.filmMode = 6}), "Dynamic B&W");
    EXPECT_EQ(style({.filmMode = 2}), "Dynamic");
    EXPECT_EQ(style({.filmMode = 1}), "");
    EXPECT_EQ(style({.photoStyle = 1}), "");
    EXPECT_EQ(style({.photoStyle = 15}), "L. Monochrome D");
    EXPECT_EQ(style({.photoStyle = 15, .filter = 3}), "L. Monochrome D, red filter");
    EXPECT_EQ(style({.photoStyle = 3, .filter = 3}), "Natural");
    EXPECT_EQ(style({.photoStyle = 15, .filter = 99}), "L. Monochrome D");
    EXPECT_EQ(style({.photoStyle = 16}), "Flat");
    EXPECT_EQ(style({.photoStyle = 19}), "Cinelike V2");
    EXPECT_EQ(style({.photoStyle = 20}), "L. Monochrome S");
    EXPECT_EQ(style({.photoStyle = 21}), "L. ClassicNeo");
    EXPECT_EQ(style({.photoStyle = 22, .filter = 3}), "LEICA Monochrome, red filter");
    EXPECT_EQ(style({.photoStyle = 99}), "");
    EXPECT_EQ(style({.photoStyle = 17, .lutOpacity = 100}), "V-Log");
    EXPECT_EQ(style({.photoStyle = 2, .lut = "Warm", .lutOpacity = 100}), "Vivid, LUT Warm");
    // REAL TIME LUT is V-Log with a table, and a style of the user's own keeps its name.
    EXPECT_EQ(style({.photoStyle = 17, .lut = "Vlog_709", .lutOpacity = 100}), "Real Time LUT Vlog_709");
    EXPECT_EQ(style({.photoStyle = 17, .lut = "Vlog_709", .lutOpacity = 60}), "Real Time LUT Vlog_709 at 60 %");
    EXPECT_EQ(style({.photoStyle = 1, .custom = "MY PHOTO STYLE 1"}), "MY PHOTO STYLE 1");
    EXPECT_EQ(style({.photoStyle = 2, .custom = "MY PHOTO STYLE 2"}), "MY PHOTO STYLE 2, Vivid");
    EXPECT_EQ(style({.photoStyle = 2, .custom = "\x01\xF0"}), "Vivid") << "not text";
    EXPECT_EQ(style({.filmMode = 99}), "");
    EXPECT_EQ(style({}), "");
    SubimageInfo info;
    info.exif = parseExif(test::panasonicExifBlock("LUMIX", {.photoStyle = 11}));
    EXPECT_EQ(valueOf(describeImage(info), "Photo style"), "L. Monochrome");
}

// Why: a Fujifilm camera tells the look of its JPEG in its maker note alone, the black and white ones in
// another tag than the rest. Input: made-up notes in blocks of both byte orders, with numbers seen in
// files of an X-T5 and an X-T30 III; a saturation that is no look; a number unknown; and a note damaged
// and cut short. Truth: the camera's own names, no name rather than a wrong one, and no crash.
TEST(Exif, ReadsTheFilmSimulationOfAFujifilm) {
    for (const bool little : {true, false}) {
        EXPECT_EQ(parseExif(test::fujiExifBlock(little, -1, 0x501)).filmSimulation, "Acros, red filter");
        EXPECT_EQ(parseExif(test::fujiExifBlock(little, 0xA00, 0)).filmSimulation, "Nostalgic Neg.");
        EXPECT_EQ(parseExif(test::fujiExifBlock(little, 0, 0x180)).filmSimulation, "") << "the standard one";
        EXPECT_EQ(parseExif(test::fujiExifBlock(little, 0xFFF, 0)).filmSimulation, "");
        EXPECT_EQ(parseExif(test::fujiExifBlock(little, -1, 0)).filmSimulation, "");
    }
    EXPECT_EQ(parseExif(test::exampleExifBlock(true)).filmSimulation, "");
    SubimageInfo info;
    info.exif = parseExif(test::fujiExifBlock(true, 0x600, 0));
    EXPECT_EQ(valueOf(describeImage(info), "Film simulation"), "Classic Chrome");

    const std::vector<std::uint8_t> block = test::fujiExifBlock(true, 0x600, 0);
    for (std::size_t i = 0; i < block.size(); ++i) {
        for (const std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0xFF}, std::uint8_t{0x7F}}) {
            std::vector<std::uint8_t> copy = block;
            copy[i] = value;
            (void)parseExif(copy);
        }
        (void)parseExif(std::span(block).first(i));
    }
}

TEST(Exif, RemovesTheLocationLeavingTheRest) {
    for (const bool little : {true, false}) {
        std::vector<std::uint8_t> block = test::exampleExifBlock(little);
        const std::span<std::uint8_t> tiff = std::span(block).subspan(6);
        removeExifLocation(tiff);
        const ExifData exif = parseExif(block);
        EXPECT_FALSE(exif.latitude);
        EXPECT_FALSE(exif.altitude);
        EXPECT_EQ(exif.model, "Canon EOS 5D");
        EXPECT_EQ(*exif.iso, 400);
    }
}

TEST(Exif, RemovingTheLocationSurvivesCorruption) {
    const std::vector<std::uint8_t> block = test::exampleExifBlock(true);
    for (std::size_t at = 6; at < block.size(); ++at) {
        std::vector<std::uint8_t> copy = block;
        copy[at] = 0xFF;
        removeExifLocation(std::span(copy).subspan(6));
    }
}

TEST(Exif, CleansTextAndDates) {
    EXPECT_EQ(cleanExifText(std::string_view("  Canon \0garbage", 15)), "Canon");
    EXPECT_EQ(cleanExifText("a\x01" "b"), "ab");
    EXPECT_EQ(normalizeExifDate("2024:05:01 12:30:00"), "2024-05-01 12:30:00");
    EXPECT_EQ(normalizeExifDate("    :  :     :  :  "), "");
    EXPECT_EQ(normalizeExifDate("0000:00:00 00:00:00"), "");
    EXPECT_EQ(normalizeExifDate("yesterday"), "");
}

// Why: libjpeg cannot decode a lossless JPEG at a reduced size, which previews ask it for. Input: a
// gradient stored without loss. Truth: the pixels written, the name of the compression, and a rough
// level of the size asked for.
TEST(Details, ALosslessJpegIsExactAndSaidToBe) {
    const auto path = tempFile("lossless.jpg");
    test::JpegOptions options;
    options.width = 640;
    options.height = 400;
    options.lossless = true;
    options.pixel = [](int x, int y) { return test::Rgb{static_cast<std::uint8_t>(x / 3), static_cast<std::uint8_t>(y / 2), 77}; };
    test::writeFile(path, test::encodeJpeg(options));

    const auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    EXPECT_EQ(valueOf(describeImage((*source)->subimages()[0]), "Compression"), "JPEG, lossless");
    const auto tile = (*source)->readTile({}, {});
    ASSERT_TRUE(tile) << tile.error();
    const auto* pixel = reinterpret_cast<const std::uint8_t*>(tile->row(200)) + 150 * 4;  // BGRX
    EXPECT_EQ(pixel[0], 77);
    EXPECT_EQ(pixel[1], 100);
    EXPECT_EQ(pixel[2], 50);

    const auto rough = (*source)->roughLevel(0, {80, 50}, {});
    ASSERT_TRUE(rough) << rough.error();
    EXPECT_EQ(rough->size(), (Size{80, 50}));
    const auto* small = reinterpret_cast<const std::uint8_t*>(rough->row(25)) + 40 * 4;
    EXPECT_NEAR(small[2], 324 / 3, 2);
    EXPECT_NEAR(small[1], 204 / 2, 2);
}

TEST(Details, DescribesAJpegWithSubsamplingAndCamera) {
    const auto path = tempFile("details.jpg");
    test::JpegOptions options;
    options.width = 64;
    options.height = 32;
    options.exif = test::exampleExifBlock(true);
    test::writeFile(path, test::encodeJpeg(options));

    const auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    const auto rows = describeImage((*source)->subimages()[0]);
    // Orientation 6 swaps the sides as displayed.
    EXPECT_EQ(valueOf(rows, "Dimensions"), "32 x 64");
    EXPECT_EQ(valueOf(rows, "Megapixels"), "0.00 MP");
    EXPECT_EQ(valueOf(rows, "Format"), "JPEG");
    EXPECT_EQ(valueOf(rows, "Bit depth"), "8-bit");
    EXPECT_EQ(valueOf(rows, "Compression"), "JPEG, lossy");
    EXPECT_EQ(valueOf(rows, "Chroma"), "4:2:0");
    EXPECT_EQ(valueOf(rows, "Camera"), "Canon EOS 5D");  // the make is not repeated
    EXPECT_EQ(valueOf(rows, "Lens"), "EF 50mm f/1.4");
    EXPECT_EQ(valueOf(rows, "Focal length"), "50 mm (75 mm in 35mm)");
    EXPECT_EQ(valueOf(rows, "Exposure"), "1/250 s");
    EXPECT_EQ(valueOf(rows, "Aperture"), "f/2.8");
    EXPECT_EQ(valueOf(rows, "ISO"), "400");
    EXPECT_EQ(valueOf(rows, "Metering"), "Pattern");
    EXPECT_EQ(valueOf(rows, "White balance"), "Cloudy");
    EXPECT_EQ(valueOf(rows, "Software"), "Camera firmware 1.2");
    EXPECT_EQ(valueOf(rows, "Exposure bias"), "-0.7 EV");
    EXPECT_EQ(valueOf(rows, "Taken"), "2024-05-01 12:30:00");
    EXPECT_EQ(valueOf(rows, "Coordinates"), "49.19183\xC2\xB0 N, 16.60500\xC2\xB0 E");
    EXPECT_EQ(valueOf(rows, "Altitude"), "235 m");
    const auto coordinates = std::ranges::find(rows, std::string("Coordinates"), &DetailRow::label);
    ASSERT_NE(coordinates, rows.end());
    EXPECT_EQ(coordinates->section, "Location");
    EXPECT_EQ(coordinates->link, "https://geohack.toolforge.org/geohack.php?params=49.191833_N_16.605000_E");
    std::filesystem::remove(path);
}

TEST(Details, LinksTheLocationToAMap) {
    EXPECT_EQ(mapLink(49.1918333, 16.605), "https://geohack.toolforge.org/geohack.php?params=49.191833_N_16.605000_E");
    EXPECT_EQ(mapLink(-33.8568, -70.25), "https://geohack.toolforge.org/geohack.php?params=33.856800_S_70.250000_W");
}

TEST(Details, ShowsTheSouthAndWestAndBelowSeaLevel) {
    SubimageInfo info;
    info.exif.latitude = -33.85681;
    info.exif.longitude = -151.21514;
    info.exif.altitude = -12.4;
    const auto rows = describeImage(info);
    EXPECT_EQ(valueOf(rows, "Coordinates"), "33.85681\xC2\xB0 S, 151.21514\xC2\xB0 W");
    EXPECT_EQ(valueOf(rows, "Altitude"), "-12 m");
    info.exif.longitude.reset();
    EXPECT_EQ(valueOf(describeImage(info), "Coordinates"), "");
}

TEST(Details, NamesChromaSubsampling) {
    EXPECT_EQ(chromaSubsamplingName(1, 1, 1, 1), "4:4:4");
    EXPECT_EQ(chromaSubsamplingName(2, 1, 1, 1), "4:2:2");
    EXPECT_EQ(chromaSubsamplingName(2, 2, 1, 1), "4:2:0");
    EXPECT_EQ(chromaSubsamplingName(1, 2, 1, 1), "4:4:0");
    EXPECT_EQ(chromaSubsamplingName(4, 1, 1, 1), "4:1:1");
    EXPECT_EQ(chromaSubsamplingName(2, 2, 0, 0), "");
}

TEST(Details, DescribesTiffPagesSeparately) {
    if (!TIFFIsCODECConfigured(COMPRESSION_ZSTD)) {
        GTEST_SKIP() << "this libtiff is built without Zstandard";
    }
    const auto path = tempFile("pages.tif");
    TiffImage first;
    first.width = 2000;
    first.height = 1500;
    first.bits = 16;
    first.compression = COMPRESSION_LZW;
    first.tileSize = 256;
    TiffImage reduced = first;
    reduced.width = 1000;
    reduced.height = 750;
    reduced.reduced = true;
    TiffImage second;
    second.samples = 1;
    second.bits = 32;
    second.sampleFormat = SAMPLEFORMAT_IEEEFP;
    second.compression = COMPRESSION_ZSTD;
    writeTiff(path, {first, reduced, second});

    auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    const auto page1 =describeImage((*source)->subimages()[0]);
    EXPECT_EQ(valueOf(page1, "Dimensions"), "2000 x 1500");
    EXPECT_EQ(valueOf(page1, "Megapixels"), "3.0 MP");
    EXPECT_EQ(valueOf(page1, "Format"), "TIFF");
    EXPECT_EQ(valueOf(page1, "Bit depth"), "16-bit");
    EXPECT_EQ(valueOf(page1, "Color"), "RGB");
    EXPECT_EQ(valueOf(page1, "Compression"), "LZW, lossless");
    EXPECT_EQ(valueOf(page1, "Pyramid"), "2 levels");

    const auto page2 = describeImage((*source)->subimages()[1]);
    EXPECT_EQ(valueOf(page2, "Bit depth"), "32-bit float");
    EXPECT_EQ(valueOf(page2, "Color"), "Grayscale");
    EXPECT_EQ(valueOf(page2, "Compression"), "Zstandard, lossless");
    EXPECT_EQ(valueOf(page2, "Pyramid"), "");
    source->reset();
    std::filesystem::remove(path);
}

// EXIF LightSource is a named illuminant; WhiteBalance only says auto/manual.
// Prefer the illuminant, with the mode as fallback for absent or unrecognised sources.
TEST(Details, NamesTheLightSourceAndFallsBackToTheWhiteBalanceMode) {
    SubimageInfo info;
    info.exif.whiteBalance = 1;
    for (const auto& [source, name] : std::array<std::pair<int, const char*>, 20>{{
             std::pair{1, "Daylight"}, {2, "Fluorescent"}, {3, "Tungsten"}, {4, "Flash"},
             {9, "Fine weather"}, {10, "Cloudy"}, {11, "Shade"}, {12, "Daylight fluorescent"},
             {13, "Day white fluorescent"}, {14, "Cool white fluorescent"}, {15, "White fluorescent"},
             {16, "Warm white fluorescent"}, {17, "Standard light A"}, {18, "Standard light B"},
             {19, "Standard light C"}, {20, "D55"}, {21, "D65"}, {22, "D75"}, {23, "D50"},
             {24, "ISO studio tungsten"}}}) {
        info.exif.lightSource = source;
        EXPECT_EQ(valueOf(describeImage(info), "White balance"), name) << source;
    }
    for (const int source : {0, 255, 65535}) {
        info.exif.lightSource = source;
        EXPECT_EQ(valueOf(describeImage(info), "White balance"), "Manual");
    }
    info.exif.lightSource.reset();
    EXPECT_EQ(valueOf(describeImage(info), "White balance"), "Manual");
    info.exif.whiteBalance = 0;
    EXPECT_EQ(valueOf(describeImage(info), "White balance"), "Auto");
    info.exif.lightSource = 10;
    EXPECT_EQ(valueOf(describeImage(info), "White balance"), "Cloudy");
    info.exif.whiteBalance.reset();
    EXPECT_EQ(valueOf(describeImage(info), "White balance"), "Cloudy");
    info.exif.lightSource.reset();
    EXPECT_EQ(valueOf(describeImage(info), "White balance"), "");
}

// Why: EXIF says only auto or manual, while a Panasonic's maker note tells its cool and warm auto apart and
// gives the temperature. Input: made-up notes with the numbers of three shots of one scene on a G9 II, one in each
// auto mode, a number not known, and a temperature that cannot be; and those of a G6, whose temperature
// stays the same in any light, beside a GX7, the first where it follows it, told by the note's version. The truth: the names in the camera's menu; for the
// unknown ones, what EXIF has; and no temperature from the G6 unless it was set for the photo.
TEST(Details, NamesTheWhiteBalanceOfAPanasonic) {
    const auto balance = [](std::uint16_t mode, std::uint16_t kelvin, std::string_view version = "0162") {
        SubimageInfo info;
        info.exif = parseExif(test::panasonicExifBlock("LUMIX", {.whiteBalance = mode, .kelvin = kelvin, .version = version}));
        info.exif.whiteBalance = 0;
        return valueOf(describeImage(info), "White balance");
    };
    EXPECT_EQ(balance(19, 2400), "Auto (cool), 2400 K");
    EXPECT_EQ(balance(1, 2600), "Auto, 2600 K");
    EXPECT_EQ(balance(20, 3100), "Auto (warm), 3100 K");
    EXPECT_EQ(balance(2, 0), "Daylight");
    EXPECT_EQ(balance(99, 5000), "Auto, 5000 K");
    EXPECT_EQ(balance(99, 0xFFFF), "Auto");
    EXPECT_EQ(balance(1, 2500, "0144"), "Auto");
    EXPECT_EQ(balance(1, 2500, ""), "Auto");
    EXPECT_EQ(balance(1, 5100, "0145"), "Auto, 5100 K");
    EXPECT_EQ(balance(13, 2500, "0144"), "Kelvin, 2500 K");
}

// Software describes the generating application or firmware, so it belongs to Image.
TEST(Details, ShowsSoftwareUnderImageOnlyWhenPresent) {
    SubimageInfo info;
    EXPECT_EQ(valueOf(describeImage(info), "Software"), "");
    info.exif.software = "Example editor 2.0";
    const auto rows = describeImage(info);
    const auto software = std::ranges::find(rows, std::string("Software"), &DetailRow::label);
    ASSERT_NE(software, rows.end());
    EXPECT_EQ(software->section, "Image");
    EXPECT_EQ(software->value, "Example editor 2.0");
}

TEST(Details, LeavesOutMeteringAndWhiteBalanceItCannotName) {
    SubimageInfo info;
    info.exif.meteringMode = 0;  // "unknown"
    info.exif.whiteBalance = 7;
    const auto rows = describeImage(info);
    EXPECT_EQ(valueOf(rows, "Metering"), "");
    EXPECT_EQ(valueOf(rows, "White balance"), "");
}

TEST(Summary, DescribesAnImageInALine) {
    SubimageInfo info;
    info.levels.push_back({Size{400, 300}, Size{400, 300}, false});
    info.stored.container = "PNG";
    info.stored.colorModel = "RGB";
    EXPECT_EQ(imageSummary(info), "400x300 · 0.12MP · 24bit PNG");

    info.levels.front().size = {6000, 4000};
    info.orientation = Orientation::Rotate90CW;
    info.stored.colorModel = "Grayscale";
    info.stored.bitsPerSample = 16;
    EXPECT_EQ(imageSummary(info), "4000x6000 · 24.0MP · 16bit PNG");

    info.stored.colorModel = "RGB + alpha";
    info.stored.bitsPerSample = 8;
    EXPECT_EQ(imageSummary(info), "4000x6000 · 24.0MP · 32bit PNG");
}

// Why: a palette PNG with transparency was summed up as 16bit, its tRNS counted as an alpha
// sample beside the 8-bit index. Input: palette colour models with and without alpha. The
// truth: the index alone is the depth of a palette, as in the file.
TEST(Summary, GivesAPaletteTheDepthOfItsIndex) {
    SubimageInfo info;
    info.levels.push_back({Size{300, 300}, Size{300, 300}, false});
    info.stored.container = "PNG";
    info.stored.bitsPerSample = 8;
    info.stored.colorModel = "Palette + alpha";
    EXPECT_EQ(imageSummary(info), "300x300 · 0.09MP · 8bit PNG");

    info.stored.container = "GIF";
    info.stored.colorModel = "Grayscale palette";
    info.stored.bitsPerSample = 4;
    EXPECT_EQ(imageSummary(info), "300x300 · 0.09MP · 4bit GIF");
}

TEST(Summary, DescribesTheExposureInALine) {
    ExifData exif;
    EXPECT_EQ(cameraSummary(exif), "");
    exif.exposureSeconds = 1.0 / 60;
    exif.fNumber = 4;
    exif.iso = 500;
    exif.exposureBias = -1.0 / 3;
    EXPECT_EQ(cameraSummary(exif), "1/60s · f/4 · ISO-500 · EV -0.33");
    exif.focalLength = 23.0;
    EXPECT_EQ(cameraSummary(exif), "23mm · 1/60s · f/4 · ISO-500 · EV -0.33");
    exif.exposureBias = 0;
    exif.fNumber.reset();
    exif.focalLength = 18.46;
    EXPECT_EQ(cameraSummary(exif), "18.5mm · 1/60s · ISO-500");
}

TEST(Summary, GivesSizesInDecimalUnits) {
    EXPECT_EQ(shortDataSize(0), "0 B");
    EXPECT_EQ(shortDataSize(999), "999 B");
    EXPECT_EQ(shortDataSize(1000), "1 kB");
    EXPECT_EQ(shortDataSize(780'000), "780 kB");
    EXPECT_EQ(shortDataSize(999'499), "999 kB");
    EXPECT_EQ(shortDataSize(999'500), "1.0 MB");
    EXPECT_EQ(shortDataSize(500'000'000), "500.0 MB");
    EXPECT_EQ(shortDataSize(2'500'000'000), "2.5 GB");
}

TEST(Details, ReadsCameraTagsAndExifDirectoryFromTiff) {
    const auto path = tempFile("exif.tif");
    {
        TIFF* tiff = TIFFOpen(path.string().c_str(), "w");
        ASSERT_NE(tiff, nullptr);
        ASSERT_EQ(TIFFCreateEXIFDirectory(tiff), 0);
        TIFFSetField(tiff, EXIFTAG_EXPOSURETIME, 0.004);
        TIFFSetField(tiff, EXIFTAG_FNUMBER, 2.8);
        TIFFSetField(tiff, EXIFTAG_FOCALLENGTH, 50.0);
        const std::uint16_t iso = 400;
        TIFFSetField(tiff, EXIFTAG_ISOSPEEDRATINGS, std::uint16_t{1}, &iso);
        TIFFSetField(tiff, EXIFTAG_LENSMODEL, "EF 50mm");
        TIFFSetField(tiff, EXIFTAG_WHITEBALANCE, std::uint16_t{1});
        TIFFSetField(tiff, EXIFTAG_LIGHTSOURCE, std::uint16_t{10});
        TIFFSetField(tiff, EXIFTAG_DATETIMEORIGINAL, "2024:05:01 12:30:00");
        std::uint64_t exifOffset = 0;
        ASSERT_TRUE(TIFFWriteCustomDirectory(tiff, &exifOffset));
        TIFFFreeDirectory(tiff);
        TIFFCreateDirectory(tiff);

        TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 8u);
        TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 8u);
        TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, std::uint16_t{8});
        TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, std::uint16_t{1});
        TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, std::uint16_t{PHOTOMETRIC_MINISBLACK});
        TIFFSetField(tiff, TIFFTAG_ROWSPERSTRIP, 8u);
        TIFFSetField(tiff, TIFFTAG_MAKE, "Nikon Corporation");
        TIFFSetField(tiff, TIFFTAG_MODEL, "D850");
        TIFFSetField(tiff, TIFFTAG_SOFTWARE, "Camera firmware 1.2");
        TIFFSetField(tiff, TIFFTAG_EXIFIFD, exifOffset);
        std::array<std::uint8_t, 64> pixels{};
        pixels.fill(90);
        TIFFWriteEncodedStrip(tiff, 0, pixels.data(), 64);
        ASSERT_TRUE(TIFFWriteDirectory(tiff));
        TIFFClose(tiff);
    }

    auto source = openImageSource(path);
    ASSERT_TRUE(source.has_value()) << source.error();
    const auto rows = describeImage((*source)->subimages()[0]);
    EXPECT_EQ(valueOf(rows, "Camera"), "Nikon Corporation D850");
    EXPECT_EQ(valueOf(rows, "Software"), "Camera firmware 1.2");
    EXPECT_EQ(valueOf(rows, "White balance"), "Cloudy");
    EXPECT_EQ((*source)->subimages()[0].exif.whiteBalance, 1);
    EXPECT_EQ(valueOf(rows, "Lens"), "EF 50mm");
    EXPECT_EQ(valueOf(rows, "Exposure"), "1/250 s");
    EXPECT_EQ(valueOf(rows, "Aperture"), "f/2.8");
    EXPECT_EQ(valueOf(rows, "Focal length"), "50 mm");
    EXPECT_EQ(valueOf(rows, "ISO"), "400");
    EXPECT_EQ(valueOf(rows, "Taken"), "2024-05-01 12:30:00");
    // Reading the EXIF directory must not break reading the pixels afterwards.
    const auto tile = (*source)->readTile({0, 0, 0, 0}, {});
    ASSERT_TRUE(tile.has_value()) << tile.error();
    EXPECT_EQ(*reinterpret_cast<const std::uint8_t*>(tile->row(0)), 90);
    source->reset();
    std::filesystem::remove(path);
}
