#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <stop_token>
#include <fstream>
#include <chrono>

#include <gtest/gtest.h>
#include <lcms2.h>

#include "core/model/image_source.h"
#include "core/formats/tiff_source.h"
#include "core/metadata/exif.h"
#include "core/save/image_writer.h"
#include "core/metadata/metadata_edit.h"
#include "core/save/file_io.h"
#include "core/save/save_image.h"
#include "test_exif.h"
#include "test_jpeg.h"
#include "test_process.h"
#include "test_tiff.h"

namespace iv {
namespace {

namespace fs = std::filesystem;

ImageBuffer makeImage(Size size, PixelFormat format, const std::function<double(int x, int y, int c)>& value) {
    ImageBuffer image = ImageBuffer::create(size, format);
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            for (int c = 0; c < 4; ++c) {
                const double v = c == 3 ? 1.0 : value(x, y, c);  // c: 0 red, 1 green, 2 blue
                switch (format) {
                case PixelFormat::Bgrx8:
                    reinterpret_cast<std::uint8_t*>(image.row(y))[x * 4 + (c == 3 ? 3 : 2 - c)] =
                        static_cast<std::uint8_t>(std::lround(v * 255));
                    break;
                case PixelFormat::Rgba16:
                    reinterpret_cast<std::uint16_t*>(image.row(y))[x * 4 + c] = static_cast<std::uint16_t>(std::lround(v * 65535));
                    break;
                case PixelFormat::Rgba32F:
                    reinterpret_cast<float*>(image.row(y))[x * 4 + c] = static_cast<float>(v);
                    break;
                case PixelFormat::Gray8:
                    if (c == 0) {
                        reinterpret_cast<std::uint8_t*>(image.row(y))[x] = static_cast<std::uint8_t>(std::lround(v * 255));
                    }
                    break;
                case PixelFormat::Gray16:
                    if (c == 0) {
                        reinterpret_cast<std::uint16_t*>(image.row(y))[x] = static_cast<std::uint16_t>(std::lround(v * 65535));
                    }
                    break;
                case PixelFormat::Gray32F:
                    if (c == 0) {
                        reinterpret_cast<float*>(image.row(y))[x] = static_cast<float>(v);
                    }
                    break;
                }
            }
        }
    }
    return image;
}

// Smooth, so that lossy formats stay close, and different along each axis and channel.
double smooth(int x, int y, int c) {
    switch (c) {
    case 0:  return x / 63.0;
    case 1:  return y / 47.0;
    default: return 0.25 + 0.5 * (x + y) / 109.0;
    }
}

// Differences in 8-bit steps, whatever the formats.
double sampleAt(const ImageBuffer& image, int x, int y, int c) {
    switch (image.format()) {
    case PixelFormat::Bgrx8:   return reinterpret_cast<const std::uint8_t*>(image.row(y))[x * 4 + 2 - c];
    case PixelFormat::Gray8:   return reinterpret_cast<const std::uint8_t*>(image.row(y))[x];
    case PixelFormat::Rgba16:  return reinterpret_cast<const std::uint16_t*>(image.row(y))[x * 4 + c] / 257.0;
    case PixelFormat::Rgba32F: return reinterpret_cast<const float*>(image.row(y))[x * 4 + c] * 255.0;
    case PixelFormat::Gray16:  return reinterpret_cast<const std::uint16_t*>(image.row(y))[x] / 257.0;
    case PixelFormat::Gray32F: return reinterpret_cast<const float*>(image.row(y))[x] * 255.0;
    }
    return 0;
}

struct Difference {
    double largest = 0;
    double mean = 0;
};

Difference difference(const ImageBuffer& a, const ImageBuffer& b, int channels = 3) {
    Difference d;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            for (int c = 0; c < channels; ++c) {
                const double delta = std::abs(sampleAt(a, x, y, c) - sampleAt(b, x, y, c));
                d.largest = std::max(d.largest, delta);
                d.mean += delta;
            }
        }
    }
    d.mean /= static_cast<double>(a.width()) * a.height() * channels;
    return d;
}

std::vector<std::uint8_t> rgbProfile() {
    // Adobe RGB primaries, so that it differs from what a reader assumes without one.
    const cmsCIExyY white{0.3127, 0.3290, 1.0};
    const cmsCIExyYTRIPLE primaries{{0.64, 0.33, 1.0}, {0.21, 0.71, 1.0}, {0.15, 0.06, 1.0}};
    cmsToneCurve* curve = cmsBuildGamma(nullptr, 2.2);
    cmsToneCurve* curves[3] = {curve, curve, curve};
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    cmsUInt32Number size = 0;
    cmsSaveProfileToMem(profile, nullptr, &size);
    std::vector<std::uint8_t> bytes(size);
    cmsSaveProfileToMem(profile, bytes.data(), &size);
    cmsCloseProfile(profile);
    return bytes;
}

// Whether two RGB profiles take colours to the same place, within an 8-bit step.
bool convertTheSame(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    cmsHPROFILE first = cmsOpenProfileFromMem(a.data(), static_cast<cmsUInt32Number>(a.size()));
    cmsHPROFILE second = cmsOpenProfileFromMem(b.data(), static_cast<cmsUInt32Number>(b.size()));
    cmsHPROFILE srgb = cmsCreate_sRGBProfile();
    bool same = first && second;
    if (same) {
        cmsHTRANSFORM one = cmsCreateTransform(first, TYPE_RGB_8, srgb, TYPE_RGB_8, INTENT_RELATIVE_COLORIMETRIC, 0);
        cmsHTRANSFORM two = cmsCreateTransform(second, TYPE_RGB_8, srgb, TYPE_RGB_8, INTENT_RELATIVE_COLORIMETRIC, 0);
        for (int v = 0; v < 256 && same; v += 15) {
            const std::uint8_t in[] = {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(255 - v), 128};
            std::uint8_t x[3];
            std::uint8_t y[3];
            cmsDoTransform(one, in, x, 1);
            cmsDoTransform(two, in, y, 1);
            for (int c = 0; c < 3; ++c) {
                same = same && std::abs(x[c] - y[c]) <= 1;
            }
        }
        cmsDeleteTransform(one);
        cmsDeleteTransform(two);
    }
    for (cmsHPROFILE profile : {first, second, srgb}) {
        if (profile) {
            cmsCloseProfile(profile);
        }
    }
    return same;
}

// Whether a gray profile shows each gray as an RGB profile shows equal R, G and B, in sRGB
// within an 8-bit step.
bool showsGraysAlike(const std::vector<std::uint8_t>& gray, const std::vector<std::uint8_t>& rgb) {
    cmsHPROFILE first = cmsOpenProfileFromMem(gray.data(), static_cast<cmsUInt32Number>(gray.size()));
    cmsHPROFILE second = cmsOpenProfileFromMem(rgb.data(), static_cast<cmsUInt32Number>(rgb.size()));
    cmsHPROFILE srgb = cmsCreate_sRGBProfile();
    bool same = first && second && cmsGetColorSpace(first) == cmsSigGrayData;
    if (same) {
        cmsHTRANSFORM one = cmsCreateTransform(first, TYPE_GRAY_8, srgb, TYPE_RGB_8, INTENT_RELATIVE_COLORIMETRIC, 0);
        cmsHTRANSFORM two = cmsCreateTransform(second, TYPE_RGB_8, srgb, TYPE_RGB_8, INTENT_RELATIVE_COLORIMETRIC, 0);
        for (int v = 0; v < 256 && same; v += 5) {
            const auto value = static_cast<std::uint8_t>(v);
            const std::uint8_t in[] = {value, value, value};
            std::uint8_t x[3];
            std::uint8_t y[3];
            cmsDoTransform(one, in, x, 1);
            cmsDoTransform(two, in, y, 1);
            for (int c = 0; c < 3; ++c) {
                same = same && std::abs(x[c] - y[c]) <= 1;
            }
        }
        cmsDeleteTransform(one);
        cmsDeleteTransform(two);
    }
    for (cmsHPROFILE profile : {first, second, srgb}) {
        if (profile) {
            cmsCloseProfile(profile);
        }
    }
    return same;
}

class Writer : public ::testing::Test {
protected:
    void SetUp() override {
        m_folder = fs::temp_directory_path() / ("iv_writer_" + std::to_string(test::processId()) + "_" +
                                                ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
    }
    void TearDown() override { fs::remove_all(m_folder); }

    struct ReadBack {
        SubimageInfo info;
        ImageBuffer pixels;
        std::uintmax_t fileSize = 0;
    };

    // Writes, opens with the viewer's own readers and decodes the whole image.
    ReadBack roundTrip(const ImageBuffer& image, const WriteOptions& options, const WriteMetadata& metadata = {}) {
        const fs::path path = m_folder / ("image." + std::string(extensionFor(options)));
        ReadBack out;
        const auto written = writeImage(path, image, metadata, options, true);
        EXPECT_TRUE(written) << written.error();
        if (!written) {
            return out;
        }
        out.fileSize = fs::file_size(path);
        auto source = openImageSource(path);
        EXPECT_TRUE(source) << source.error();
        if (!source) {
            return out;
        }
        out.info = (*source)->subimages().front();
        auto tile = (*source)->readTile({0, 0, 0, 0}, {});
        EXPECT_TRUE(tile) << tile.error();
        if (tile) {
            out.pixels = *tile;
        }
        return out;
    }

    fs::path m_folder;
};

struct Case {
    const char* name;
    WriteOptions options;
    double largest;  // in 8-bit steps; 0 for lossless
    double mean;
};

// The encoding is the oracle: after adding a capture time and stripping it again the original
// non-TIFF bytes must agree, including ICC, orientation and compressed scans or codestreams.
TEST_F(Writer, MetadataTimestampRoundTripsAcrossContainersWithoutReencoding) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    const CaptureTime stamp{"2026-11-27 16:00:00", "+01:00"};
    const WriteOptions formats[]{JpegWriteOptions{}, PngWriteOptions{}, TiffWriteOptions{},
                                 WebpWriteOptions{.lossless = true}, JxlWriteOptions{.lossless = true}};
    for (const auto& format : formats) {
        if (!canWrite(format)) {
            continue;
        }
        SCOPED_TRACE(extensionFor(format));
        auto bytes = encodeImage(image, {rgbProfile(), {}, {}}, format);
        ASSERT_TRUE(bytes) << bytes.error();
        const auto original = *bytes;
        ASSERT_EQ(readCaptureTime(original), CaptureTime{});
        ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::CaptureTime, stamp, {}}), true);
        EXPECT_EQ(readCaptureTime(*bytes), stamp);
        EXPECT_EQ(editMetadata(*bytes, {MetadataOperation::CaptureTime, stamp, {}}), false);

        const auto path = m_folder / ("timestamp." + std::string(extensionFor(format)));
        ASSERT_TRUE(writeFileSafely(path, *bytes, true));
        {
            const auto source = openImageSource(path);
            ASSERT_TRUE(source) << source.error();
            EXPECT_EQ((*source)->subimages().front().exif.dateTaken, stamp.dateTime);
            EXPECT_EQ((*source)->subimages().front().exif.captureOffset, stamp.offset);
        }
        ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::RemoveMetadata, {}, {}}, -1), true);
        EXPECT_EQ(readCaptureTime(*bytes), CaptureTime{});
        if (std::holds_alternative<TiffWriteOptions>(format)) {
            // TIFF appends directories. The original tiles/strips stay byte-identical.
            EXPECT_TRUE(std::equal(original.begin() + 8, original.end(), bytes->begin() + 8));
            ASSERT_TRUE(writeFileSafely(path, *bytes, true));
            const auto source = openImageSource(path);
            ASSERT_TRUE(source) << source.error();
            const auto tile = (*source)->readTile({0, 0, 0, 0}, {});
            ASSERT_TRUE(tile) << tile.error();
            EXPECT_EQ(difference(image, *tile).largest, 0);
        } else if (std::holds_alternative<JxlWriteOptions>(format) && original[0] == 0xff) {
            EXPECT_TRUE(std::ranges::equal(std::span(*bytes).last(original.size()), original));
        } else {
            EXPECT_EQ(*bytes, original);
        }
    }
}

// A TIFF keeps the EXIF of what it was made from, and gives it on again when saved anew or as
// another format, as saving with metadata kept promises. Input: the example camera EXIF, with
// a position, in both byte orders. Truth: its fields as parseExif reads them from the block.
TEST_F(Writer, TiffKeepsTheExifThroughSavingAgain) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    for (const bool little : {true, false}) {
        SCOPED_TRACE(little ? "little-endian" : "big-endian");
        const std::vector<std::uint8_t> block = test::exampleExifBlock(little);
        const ExifData camera = parseExif(block);
        ASSERT_TRUE(camera.latitude && camera.exposureSeconds);
        const auto expectCamera = [&](const ExifData& exif) {
            EXPECT_EQ(exif.make, camera.make);
            EXPECT_EQ(exif.model, camera.model);
            EXPECT_EQ(exif.dateTaken, camera.dateTaken);
            EXPECT_EQ(exif.exposureSeconds, camera.exposureSeconds);
            EXPECT_EQ(exif.fNumber, camera.fNumber);
            EXPECT_EQ(exif.focalLength, camera.focalLength);
            EXPECT_EQ(exif.iso, camera.iso);
            EXPECT_EQ(exif.latitude, camera.latitude);
            EXPECT_EQ(exif.longitude, camera.longitude);
            EXPECT_EQ(exif.orientation, Orientation::Normal) << "the pixels are written upright";
        };
        const ReadBack tiff = roundTrip(image, TiffWriteOptions{}, {{}, block, {}});
        expectCamera(tiff.info.exif);
        ASSERT_FALSE(tiff.info.rawExif.empty());
        EXPECT_EQ(tiff.info.rawExif[0], little ? 'I' : 'M');

        const ReadBack again = roundTrip(image, TiffWriteOptions{.compression = TiffCompression::None}, {{}, tiff.info.rawExif, {}});
        expectCamera(again.info.exif);
        const ReadBack jpeg = roundTrip(image, JpegWriteOptions{}, {{}, tiff.info.rawExif, {}});
        expectCamera(jpeg.info.exif);
    }
}

// Baseline TIFF wants a density, and a scan's says what a pixel spans, so a saved TIFF gives the
// density it was made from, through saving again and into a JPEG, and 72 pixels per inch when
// there was none. Input: no EXIF, and EXIF with 600 per inch. Truth: the densities written.
TEST_F(Writer, TiffGivesTheDensityOfItsSourceOr72PerInch) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    const auto densityOf = [](const ReadBack& read) {
        return exifResolution(exifTiffStructure(read.info.rawExif)).value_or(PixelDensity{0, 0, 0});
    };
    const auto expectDensity = [&](const ReadBack& read, double perUnit, int unit) {
        const PixelDensity density = densityOf(read);
        EXPECT_DOUBLE_EQ(density.x, perUnit);
        EXPECT_DOUBLE_EQ(density.y, perUnit);
        EXPECT_EQ(density.unit, unit);
    };
    expectDensity(roundTrip(image, TiffWriteOptions{}), 72, 2);
    const ReadBack scan = roundTrip(image, TiffWriteOptions{}, {{}, test::densityExifBlock(600, 2, ""), {}});
    expectDensity(scan, 600, 2);
    expectDensity(roundTrip(image, TiffWriteOptions{.compression = TiffCompression::None}, {{}, scan.info.rawExif, {}}), 600, 2);
    expectDensity(roundTrip(image, JpegWriteOptions{}, {{}, scan.info.rawExif, {}}), 600, 2);
}

// ImageJ gives the unit of its density in its description, so the description goes into a TIFF
// only with the density it came with; paired with the default 72 per inch it would measure
// wrong. Input: an ImageJ description in microns with 2.5 pixels per unit, and without a
// density. Truth: the description in the bytes written, and the density read back.
TEST_F(Writer, AnImageJDescriptionGoesIntoATiffOnlyWithItsDensity) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    constexpr std::string_view description = "ImageJ=1.54f\nunit=micron\n";
    const auto holdsDescription = [&](const std::vector<std::uint8_t>& bytes) {
        return std::ranges::search(bytes, std::string_view("unit=micron")).size() > 0;
    };
    const auto measured = encodeImage(image, {{}, test::densityExifBlock(2.5, 1, description), {}}, TiffWriteOptions{});
    ASSERT_TRUE(measured) << measured.error();
    EXPECT_TRUE(holdsDescription(*measured));
    const ReadBack read = roundTrip(image, TiffWriteOptions{}, {{}, test::densityExifBlock(2.5, 1, description), {}});
    const PixelDensity density = exifResolution(exifTiffStructure(read.info.rawExif)).value_or(PixelDensity{});
    EXPECT_DOUBLE_EQ(density.x, 2.5);
    EXPECT_EQ(density.unit, 1);

    const auto unmeasured = encodeImage(image, {{}, test::densityExifBlock(0, 0, description), {}}, TiffWriteOptions{});
    ASSERT_TRUE(unmeasured) << unmeasured.error();
    EXPECT_FALSE(holdsDescription(*unmeasured));
    const auto plain = encodeImage(image, {{}, test::densityExifBlock(0, 0, "A plain description"), {}}, TiffWriteOptions{});
    ASSERT_TRUE(plain) << plain.error();
    EXPECT_FALSE(std::ranges::search(*plain, std::string_view("A plain description")).empty()) << "other descriptions stay";
}

// A camera EXIF sample with both endian orders has orientation and GPS, but no offset.
// The original JPEG scans and ICC are the source of truth for preservation.
TEST_F(Writer, MetadataAddsAnOffsetAndRemovesLocationWithoutChangingJpegScans) {
    for (const bool little : {true, false}) {
        test::JpegOptions options;
        options.exif = test::exampleExifBlock(little);
        options.progressive = true;
        options.iccProfile = rgbProfile();
        auto bytes = test::encodeJpeg(options);
        EXPECT_EQ(readCaptureTime(bytes), (CaptureTime{"2024-05-01 12:30:00", ""}));
        const CaptureTime stamp{"2024-05-01 12:30:00", "+02:00"};
        ASSERT_EQ(editMetadata(bytes, {MetadataOperation::CaptureTime, stamp, {}}), true);
        EXPECT_EQ(readCaptureTime(bytes), stamp);
        auto decoded = test::decodeJpeg(bytes);
        // The original tag values, including opaque data, stay at the same offsets.
        ASSERT_GE(decoded.exif.size(), options.exif.size());
        EXPECT_TRUE(std::equal(options.exif.begin() + 14, options.exif.end(), decoded.exif.begin() + 14));
        EXPECT_EQ(parseExif(decoded.exif).orientation, Orientation::Rotate90CW);
        EXPECT_TRUE(parseExif(decoded.exif).latitude.has_value());
        EXPECT_EQ(decoded.iccProfile, options.iccProfile);
        ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveLocation, {}, {}}), true);
        decoded = test::decodeJpeg(bytes);
        EXPECT_FALSE(parseExif(decoded.exif).latitude.has_value());
        EXPECT_EQ(readCaptureTime(bytes), stamp);
        EXPECT_EQ(editMetadata(bytes, {MetadataOperation::RemoveLocation, {}, {}}), false);
        EXPECT_EQ(parseExif(decoded.exif).orientation, Orientation::Rotate90CW);

        ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveMetadata, {}, {}}), true);
        decoded = test::decodeJpeg(bytes);
        EXPECT_EQ(parseExif(decoded.exif).orientation, Orientation::Rotate90CW);
        EXPECT_TRUE(parseExif(decoded.exif).make.empty());
        EXPECT_EQ(decoded.iccProfile, options.iccProfile);
        EXPECT_EQ(editMetadata(bytes, {MetadataOperation::RemoveMetadata, {}, {}}), false);

        options.exif.clear();
        options.orientation = 6;
        // Orientation-only blocks may differ in layout; compare encoded bytes after the SOS.
        const auto baseline = test::encodeJpeg(options);
        constexpr std::array<std::uint8_t, 2> sos{0xff, 0xda};
        const auto body = std::ranges::search(bytes, sos).begin();
        const auto originalBody = std::ranges::search(baseline, sos).begin();
        ASSERT_NE(body, bytes.end());
        ASSERT_NE(originalBody, baseline.end());
        EXPECT_TRUE(std::equal(body, bytes.end(), originalBody, baseline.end()));
    }
}

// A camera settings trailer is metadata whose fields hold no location. It stays
// byte-identical when removing GPS, and goes with everything else. A record that is not
// known to be free of location goes with the GPS instead.
TEST_F(Writer, MetadataRemovesGpsFromJpegWithCameraSettingsTrailer) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    auto bytes = test::encodeJpeg(options);
    constexpr std::string_view trailer = "<camera>appversion=1.2,frame count=1,luma=4.2,</camera>";
    bytes.insert(bytes.end(), trailer.begin(), trailer.end());
    const auto original = bytes;
    ASSERT_TRUE(parseExif(test::decodeJpeg(bytes).exif).latitude.has_value());
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveLocation, {}, {}}), true);
    EXPECT_FALSE(parseExif(test::decodeJpeg(bytes).exif).latitude.has_value());
    EXPECT_TRUE(std::equal(trailer.begin(), trailer.end(), bytes.end() - trailer.size()));
    constexpr std::array<std::uint8_t, 2> sos{0xff, 0xda};
    const auto before = std::ranges::search(original, sos);
    const auto after = std::ranges::search(bytes, sos);
    ASSERT_FALSE(before.empty());
    ASSERT_FALSE(after.empty());
    EXPECT_TRUE(std::equal(before.begin(), original.end(), after.begin(), bytes.end()));

    const auto end = bytes.size() - trailer.size();
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveMetadata, {}, {}}), true);
    EXPECT_LT(bytes.size(), end);
    ASSERT_GE(bytes.size(), 2);
    EXPECT_EQ(bytes[bytes.size() - 2], 0xff);
    EXPECT_EQ(bytes.back(), 0xd9);

    auto unknown = test::encodeJpeg(options);
    const auto plain = unknown;
    constexpr std::string_view unknownTrailer = "<camera>GPSLat=1.2,</camera>";
    unknown.insert(unknown.end(), unknownTrailer.begin(), unknownTrailer.end());
    ASSERT_EQ(editMetadata(unknown, {MetadataOperation::RemoveLocation, {}, {}}), true);
    ASSERT_GE(unknown.size(), 2);
    EXPECT_EQ(unknown[unknown.size() - 2], 0xff);
    EXPECT_EQ(unknown.back(), 0xd9);
}

namespace {

// The JPEG with its last bytes, after the end marker, replaced or added.
std::vector<std::uint8_t> withTrailer(std::vector<std::uint8_t> jpeg, std::string_view trailer) {
    jpeg.insert(jpeg.end(), trailer.begin(), trailer.end());
    return jpeg;
}

bool endsWith(const std::vector<std::uint8_t>& bytes, std::string_view tail) {
    return bytes.size() >= tail.size() &&
           std::equal(tail.begin(), tail.end(), bytes.end() - tail.size(),
                      [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

}  // namespace

// Phones append data nothing points into, such as a Pixel's exposure debug record. It is
// copied whole when the time changes, and dropped with the location or all metadata,
// since it cannot be read for location. A file without location is left alone.
TEST_F(Writer, MetadataKeepsAnUnreadTrailerWithTheTimeAndDropsItWithTheLocation) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    const std::string trailer = std::string("aecDebug\xda\x40\x08\x01\x12", 13) + std::string(64, '\x2a');
    auto bytes = withTrailer(test::encodeJpeg(options), trailer);

    const CaptureTime stamp{"2024-05-01 12:30:00", "+02:00"};
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::CaptureTime, stamp, {}}), true);
    EXPECT_EQ(readCaptureTime(bytes), stamp);
    EXPECT_TRUE(endsWith(bytes, trailer));

    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveLocation, {}, {}}), true);
    EXPECT_FALSE(parseExif(test::decodeJpeg(bytes).exif).latitude.has_value());
    EXPECT_TRUE(endsWith(bytes, "\xff\xd9"));

    auto noLocation = withTrailer(bytes, trailer);
    const auto unedited = noLocation;
    EXPECT_EQ(editMetadata(noLocation, {MetadataOperation::RemoveLocation, {}, {}}), false);
    EXPECT_EQ(noLocation, unedited);
    ASSERT_EQ(editMetadata(noLocation, {MetadataOperation::RemoveMetadata, {}, {}}), true);
    EXPECT_TRUE(endsWith(noLocation, "\xff\xd9"));
}

namespace {

// A packet over 64 KB goes in pieces after the main XMP, each with the digest of the whole,
// its length and the piece's place. Put right after the start of the image.
std::vector<std::uint8_t> withExtendedXmp(std::vector<std::uint8_t> jpeg, std::string_view packet, std::size_t pieces) {
    const std::string_view digest = "0123456789ABCDEF0123456789ABCDEF";
    std::vector<std::uint8_t> segments;
    const auto step = (packet.size() + pieces - 1) / pieces;
    for (std::size_t at = 0; at < packet.size(); at += step) {
        const auto piece = packet.substr(at, step);
        const auto length = 2 + 35 + 32 + 8 + piece.size();
        for (const auto byte : {0xff, 0xe1, int(length >> 8), int(length & 0xff)}) {
            segments.push_back(static_cast<std::uint8_t>(byte));
        }
        const std::string_view prefix{"http://ns.adobe.com/xmp/extension/\0", 35};
        segments.insert(segments.end(), prefix.begin(), prefix.end());
        segments.insert(segments.end(), digest.begin(), digest.end());
        for (const auto value : {packet.size(), at}) {
            for (int shift = 24; shift >= 0; shift -= 8) {
                segments.push_back(static_cast<std::uint8_t>(value >> shift));
            }
        }
        segments.insert(segments.end(), piece.begin(), piece.end());
    }
    jpeg.insert(jpeg.begin() + 2, segments.begin(), segments.end());
    return jpeg;
}

bool contains(const std::vector<std::uint8_t>& bytes, std::string_view text) {
    return !std::ranges::search(bytes, text, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); }).empty();
}

// Stands in for the program's XML reader: drops a GPSLatitude attribute.
Result<std::vector<std::uint8_t>> withoutLatitude(std::span<const std::uint8_t> packet) {
    std::string text(packet.begin(), packet.end());
    if (const auto at = text.find(" exif:GPSLatitude=\"1\""); at != std::string::npos) {
        text.erase(at, 22);
    }
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

}  // namespace

// Phones keep large XMP (a Pixel's camera notes) as extended XMP, in pieces after the main
// packet. It is kept whole when the time changes or location is removed, and goes with all
// metadata. Location inside it is not rewritten, so such a file is refused, untouched.
TEST_F(Writer, MetadataKeepsExtendedXmpUnlessItHoldsLocation) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    options.xmp = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                  "<rdf:Description xmlns:xmpNote=\"http://ns.adobe.com/xmp/note/\" "
                  "xmpNote:HasExtendedXMP=\"0123456789ABCDEF0123456789ABCDEF\"/></rdf:RDF></x:xmpmeta>";
    const std::string notes = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><camera-notes>" + std::string(300, 'n') +
                              "</camera-notes></x:xmpmeta>";
    const auto original = withExtendedXmp(test::encodeJpeg(options), notes, 3);

    auto bytes = original;
    const MetadataEdit removeLocation{MetadataOperation::RemoveLocation, {}, withoutLatitude};
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::CaptureTime, {"2024-05-01 12:30:00", "+02:00"}, {}}), true);
    ASSERT_EQ(editMetadata(bytes, removeLocation), true);
    EXPECT_FALSE(parseExif(test::decodeJpeg(bytes).exif).latitude.has_value());
    EXPECT_TRUE(contains(bytes, notes.substr(0, 100)));
    EXPECT_TRUE(contains(bytes, "HasExtendedXMP"));
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::RemoveMetadata, {}, {}}), true);
    EXPECT_FALSE(contains(bytes, "camera-notes"));
    EXPECT_FALSE(contains(bytes, "xmp/extension"));

    const std::string located = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:Description exif:GPSLatitude=\"1\"/>" +
                                std::string(300, 'n') + "</x:xmpmeta>";
    for (const auto& file : {withExtendedXmp(test::encodeJpeg(options), located, 2),
                             // one piece of three missing
                             [&] {
                                 auto incomplete = withExtendedXmp(test::encodeJpeg(options), notes, 3);
                                 const std::array<std::uint8_t, 2> app1{0xff, 0xe1};
                                 const auto piece = std::ranges::search(incomplete, app1);
                                 const auto length = (std::size_t(piece[2]) << 8 | piece[3]) + 2;
                                 incomplete.erase(piece.begin(), piece.begin() + length);
                                 return incomplete;
                             }()}) {
        auto edited = file;
        EXPECT_FALSE(editMetadata(edited, removeLocation));
        EXPECT_EQ(edited, file);
    }
}

// Two equal-sized pieces can add up to the declared length while overlapping. Require
// exact coverage for location checks, and still accept valid pieces stored out of order.
TEST_F(Writer, MetadataRequiresContiguousExtendedXmpPieces) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    constexpr std::string_view packet = "<xmp>camera notes </xmp>";
    static_assert(packet.size() % 2 == 0);
    auto bytes = withExtendedXmp(test::encodeJpeg(options), packet, 2);
    constexpr std::size_t segmentHeader = 4 + 35 + 32 + 8;
    constexpr std::size_t segmentSize = segmentHeader + packet.size() / 2;
    const MetadataEdit removeLocation{MetadataOperation::RemoveLocation, {}, withoutLatitude};

    auto overlapping = bytes;
    --overlapping[2 + segmentSize + segmentHeader - 1];  // starts one byte early
    const auto original = overlapping;
    EXPECT_FALSE(editMetadata(overlapping, removeLocation).has_value());
    EXPECT_EQ(overlapping, original);

    std::rotate(bytes.begin() + 2, bytes.begin() + 2 + segmentSize, bytes.begin() + 2 + 2 * segmentSize);
    ASSERT_EQ(editMetadata(bytes, removeLocation), true);
    EXPECT_FALSE(parseExif(test::decodeJpeg(bytes).exif).latitude.has_value());
}

// What follows the image may be an attached image or video that MPF or XMP points to: a
// motion photo, a depth map, a gain map. Those are refused for every edit, the file
// untouched, as moving or dropping them would break the link.
TEST_F(Writer, MetadataRefusesJpegsWithAttachedImagesOrVideo) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    const auto plain = test::encodeJpeg(options);

    std::vector<std::vector<std::uint8_t>> files;
    files.push_back(withTrailer(plain, std::string_view(reinterpret_cast<const char*>(plain.data()), plain.size())));
    files.push_back(withTrailer(plain, std::string("\0\0\0\x18" "ftypmp42", 12) + std::string(32, '\x11')));
    test::JpegOptions motion = options;
    motion.xmp = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                 "<rdf:Description xmlns:Container=\"http://ns.google.com/photos/1.0/container/\"/>"
                 "</rdf:RDF></x:xmpmeta>";
    files.push_back(withTrailer(test::encodeJpeg(motion), std::string(48, '\x22')));
    // An MPF index right after the start of the image, pointing past its end.
    auto mpf = withTrailer(plain, std::string(48, '\x33'));
    constexpr std::array<std::uint8_t, 12> mpfSegment{0xff, 0xe2, 0, 10, 'M', 'P', 'F', 0, 'I', 'I', '*', 0};
    mpf.insert(mpf.begin() + 2, mpfSegment.begin(), mpfSegment.end());
    files.push_back(mpf);

    for (std::size_t i = 0; i < files.size(); ++i) {
        for (const auto operation : {MetadataOperation::CaptureTime, MetadataOperation::RemoveLocation,
                                     MetadataOperation::RemoveMetadata}) {
            auto bytes = files[i];
            const auto status = editMetadata(bytes, {operation, {"2024-05-01 12:30:00", "+02:00"}, {}});
            EXPECT_FALSE(status) << "file " << i;
            EXPECT_EQ(bytes, files[i]) << "file " << i;
        }
    }
}

// An edit in place may keep the file as it was, as exiftool does, in case the edit lost
// something no check noticed. Inputs: a file replaced twice. Truth: the bytes and time of the
// first version, still beside it under exiftool's name after both replacements, which go
// through a rename as every in-place writer here does.
TEST_F(Writer, KeepsTheFirstOriginalBesideAFileReplacedInPlace) {
    const auto path = m_folder / "photo.jpg";
    const std::vector<std::uint8_t> first{1, 2, 3};
    ASSERT_TRUE(writeFileSafely(path, first, false));
    const auto firstTime = fs::last_write_time(path) - std::chrono::hours(1);
    fs::last_write_time(path, firstTime);
    EXPECT_EQ(originalPath(path), m_folder / "photo.jpg_original");

    ASSERT_TRUE(keepOriginal(path));
    ASSERT_TRUE(writeFileSafely(path, std::vector<std::uint8_t>{4, 5}, true));
    ASSERT_TRUE(keepOriginal(path));
    ASSERT_TRUE(writeFileSafely(path, std::vector<std::uint8_t>{6}, true));
    EXPECT_EQ(readFile(path), (std::vector<std::uint8_t>{6}));
    EXPECT_EQ(readFile(originalPath(path)), first);
    EXPECT_EQ(fs::last_write_time(originalPath(path)), firstTime);

    EXPECT_FALSE(keepOriginal(m_folder / "missing.jpg")) << "nothing to keep is an error, so nothing is edited";
    EXPECT_FALSE(fs::exists(m_folder / "missing.jpg_original"));
}

// Why: on Windows a save failed when the picture's thumbnail was being read. Input: a file open for
// reading and partly read, replaced and then deleted. Truth: both succeed, the new bytes are there,
// and the open file goes on giving the old ones.
TEST_F(Writer, ReplacesAFileThatIsBeingRead) {
    const auto path = m_folder / "photo.jpg";
    ASSERT_TRUE(writeFileSafely(path, std::vector<std::uint8_t>{1, 2, 3}, false));
    InputFile reading(path);
    ASSERT_TRUE(reading.isOpen());
    std::vector<std::uint8_t> bytes(1);
    ASSERT_EQ(reading.read(bytes), 1u);

    const auto written = writeFileSafely(path, std::vector<std::uint8_t>{4, 5}, true);
    ASSERT_TRUE(written) << written.error();
    EXPECT_EQ(readFile(path), (std::vector<std::uint8_t>{4, 5}));
    EXPECT_TRUE(fs::remove(path));

    bytes.resize(5);
    EXPECT_EQ(reading.read(bytes), 2u) << "what is left, and no more";
    EXPECT_EQ(bytes[0], 2);
    EXPECT_EQ(bytes[1], 3);
    ASSERT_TRUE(reading.seek(0));
    EXPECT_EQ(reading.read(bytes), 3u);
    EXPECT_EQ(bytes[0], 1);
}

#ifdef _WIN32
// Why: a virus scanner or another viewer may hold a file for a moment without letting it be
// replaced, which failed the save. Input: a file held so by a stream, let go after a while on
// another thread. Truth: the save succeeds and the new bytes are there.
TEST_F(Writer, WaitsForAFileAnotherProgramHoldsForAMoment) {
    const auto path = m_folder / "photo.jpg";
    ASSERT_TRUE(writeFileSafely(path, std::vector<std::uint8_t>{1}, false));
    std::ifstream held(path, std::ios::binary);
    ASSERT_TRUE(held.is_open());
    std::jthread release([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        held.close();
    });
    const auto written = writeFileSafely(path, std::vector<std::uint8_t>{2}, true);
    ASSERT_TRUE(written) << written.error();
    EXPECT_EQ(readFile(path), (std::vector<std::uint8_t>{2}));
}
#endif

// Saving over a symbolic link changes the file it leads to, in its own folder, and keeps the link;
// the original kept beside the link is the old file, not a second way to the new one. A link to
// nothing is refused and left alone. Inputs: a link to a file in another folder, and one to a
// missing file. Truth: the bytes behind each name, and no temporary file left in either folder.
TEST_F(Writer, SavingOverASymbolicLinkWritesTheFileItLeadsTo) {
    const std::vector<std::uint8_t> before{1, 2, 3};
    const std::vector<std::uint8_t> after{4, 5};
    fs::create_directory(m_folder / "real");
    const auto file = m_folder / "real" / "photo.jpg";
    const auto link = m_folder / "link.jpg";
    const auto broken = m_folder / "broken.jpg";
    ASSERT_TRUE(writeFileSafely(file, before, false));
    std::error_code ec;
    fs::create_symlink(fs::path("real") / "photo.jpg", link, ec);
    if (ec) {
        GTEST_SKIP() << "no symbolic links here: " << ec.message();  // Windows without the right to
    }
    fs::create_symlink("missing.jpg", broken);

    ASSERT_TRUE(keepOriginal(link));
    ASSERT_TRUE(writeFileSafely(link, after, true));
    EXPECT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(readFile(file), after);
    EXPECT_EQ(readFile(originalPath(link)), before);

    EXPECT_FALSE(writeFileSafely(broken, after, true));
    EXPECT_TRUE(fs::is_symlink(broken));
    for (const auto& entry : fs::recursive_directory_iterator(m_folder)) {
        EXPECT_NE(entry.path().extension(), ".part") << entry.path();
    }
}

// Geotagging writes a GPS directory that readers, ours and others, take as the position: in
// both byte orders, south and west, below sea level, and into a file with no EXIF at all.
// The picture is not touched, and a debug trailer stays, as nothing is hidden by this edit.
TEST_F(Writer, MetadataSetsALocation) {
    const GpsPosition sydney{-33.856784, 151.215297, -12.5};
    const GpsPosition boston{42.360081, -71.058884, {}};
    const auto expectAt = [](const std::vector<std::uint8_t>& bytes, const GpsPosition& at) {
        const auto exif = parseExif(test::decodeJpeg(bytes).exif);
        ASSERT_TRUE(exif.latitude && exif.longitude);
        EXPECT_NEAR(*exif.latitude, at.latitude, 1e-7);
        EXPECT_NEAR(*exif.longitude, at.longitude, 1e-7);
        EXPECT_EQ(exif.altitude.has_value(), at.altitude.has_value());
        if (exif.altitude && at.altitude) {
            EXPECT_NEAR(*exif.altitude, *at.altitude, 0.01);
        }
    };
    constexpr std::array<std::uint8_t, 2> sos{0xff, 0xda};
    const auto picture = [&](const std::vector<std::uint8_t>& bytes) {
        return std::vector<std::uint8_t>(std::ranges::search(bytes, sos).begin(), bytes.end());
    };

    for (const bool little : {true, false}) {
        test::JpegOptions options;
        options.exif = test::exampleExifBlock(little);
        auto bytes = test::encodeJpeg(options);
        constexpr std::string_view trailer = "aecDebug-record";
        bytes.insert(bytes.end(), trailer.begin(), trailer.end());
        const auto before = picture(bytes);
        ASSERT_EQ(editMetadata(bytes, {MetadataOperation::SetLocation, {}, {}, sydney}), true);
        expectAt(bytes, sydney);
        EXPECT_EQ(parseExif(test::decodeJpeg(bytes).exif).orientation, Orientation::Rotate90CW);
        EXPECT_EQ(picture(bytes), before);
        EXPECT_TRUE(std::equal(trailer.begin(), trailer.end(), bytes.end() - trailer.size()));
        // A second position replaces the first, and the altitude goes with it.
        ASSERT_EQ(editMetadata(bytes, {MetadataOperation::SetLocation, {}, {}, boston}), true);
        expectAt(bytes, boston);
    }

    auto bare = test::encodeJpeg({});
    ASSERT_EQ(editMetadata(bare, {MetadataOperation::SetLocation, {}, {}, boston}), true);
    expectAt(bare, boston);

    for (const GpsPosition wrong : {GpsPosition{91, 0, {}}, GpsPosition{0, -181, {}}, GpsPosition{std::nan(""), 0, {}}}) {
        auto unchanged = test::encodeJpeg({});
        const auto original = unchanged;
        EXPECT_FALSE(editMetadata(unchanged, {MetadataOperation::SetLocation, {}, {}, wrong}));
        EXPECT_EQ(unchanged, original);
    }
}

// Some cameras pad the EXIF of a JPEG to nearly the 64 kB a marker holds, with bytes after the
// thumbnail that nothing points to, so a GPS directory appended after them would not fit.
// Input: the example EXIF with a thumbnail added and filler up to 65400 bytes, as a Fuji X100V
// writes. Truth: the position is set, the camera's fields and the thumbnail stay, and the
// filler is gone.
TEST_F(Writer, MetadataSetsALocationInAJpegWhoseExifFillsItsMarker) {
    std::vector<std::uint8_t> block = test::exampleExifBlock(true);  // "Exif\0\0" and a little-endian TIFF
    constexpr std::size_t kTiff = 6;
    const auto u16 = [&](std::size_t at) { return unsigned(block[kTiff + at] | block[kTiff + at + 1] << 8); };
    const auto put32 = [&](std::size_t at, std::uint32_t n) {
        for (int i = 0; i < 4; ++i) block[kTiff + at + i] = static_cast<std::uint8_t>(n >> (8 * i));
    };
    const std::size_t ifd0 = u16(4);
    const std::size_t next = ifd0 + 2 + 12 * u16(ifd0);
    ASSERT_EQ(u16(next), 0u) << "the example has no second directory";
    // A second directory pointing at a thumbnail, then the filler.
    const std::uint8_t thumbnail[]{0xff, 0xd8, 1, 2, 3, 4, 5, 6, 7, 0xff, 0xd9};
    if (block.size() % 2) block.push_back(0);
    const std::size_t ifd1 = block.size() - kTiff;
    block.resize(block.size() + 2 + 2 * 12 + 4, 0);
    block[kTiff + ifd1] = 2;
    const std::size_t thumbAt = ifd1 + 2 + 24 + 4;
    const std::uint16_t entries[2][2]{{513, 4}, {514, 4}};
    const std::uint32_t values[2]{static_cast<std::uint32_t>(thumbAt), sizeof thumbnail};
    for (int i = 0; i < 2; ++i) {
        const std::size_t e = kTiff + ifd1 + 2 + 12 * i;
        block[e] = static_cast<std::uint8_t>(entries[i][0]);
        block[e + 1] = static_cast<std::uint8_t>(entries[i][0] >> 8);
        block[e + 2] = static_cast<std::uint8_t>(entries[i][1]);
        put32(e - kTiff + 4, 1);
        put32(e - kTiff + 8, values[i]);
    }
    put32(next, static_cast<std::uint32_t>(ifd1));
    block.insert(block.end(), std::begin(thumbnail), std::end(thumbnail));
    for (std::uint8_t filler = 6; block.size() < 65400; ++filler) block.push_back(filler);

    test::JpegOptions options;
    options.exif = block;
    auto bytes = test::encodeJpeg(options);
    const ExifData before = parseExif(test::decodeJpeg(bytes).exif);
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::SetLocation, {}, {}, {50.08, 14.42, {}}}), true);
    const std::vector<std::uint8_t> written = test::decodeJpeg(bytes).exif;
    const ExifData after = parseExif(written);
    ASSERT_TRUE(after.latitude && after.longitude);
    EXPECT_NEAR(*after.latitude, 50.08, 1e-7);
    EXPECT_EQ(after.model, before.model);
    EXPECT_EQ(after.exposureSeconds, before.exposureSeconds);
    EXPECT_LT(written.size(), 4000u) << "the filler is cut";
    const auto found = std::ranges::search(written, thumbnail);
    EXPECT_FALSE(found.empty()) << "the thumbnail stays";
}

// The geotagging dialog leaves photos with a position alone unless told otherwise, so it
// must know which have one: from the start of a JPEG alone, as it reads no more. A GPS
// directory with no fix in it, as some cameras write, is no position.
TEST_F(Writer, MetadataTellsWhetherAPhotoHasALocation) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(true);
    auto located = test::encodeJpeg(options);
    ASSERT_TRUE(parseExif(test::decodeJpeg(located).exif).latitude) << "the sample has a position";
    const auto head = [](const std::vector<std::uint8_t>& bytes) {
        // The segments before the image data, and the scan's marker that ends them.
        return std::span(bytes).first(*jpegMetadataLength(bytes) + 4);
    };
    EXPECT_EQ(readLocated(head(located)), true);
    ASSERT_EQ(editMetadata(located, {MetadataOperation::RemoveLocation, {}, {}}), true);
    EXPECT_EQ(readLocated(head(located)), false);

    const auto bare = test::encodeJpeg({});
    EXPECT_EQ(readLocated(head(bare)), false);
    EXPECT_EQ(readCaptureTime(head(bare)), CaptureTime{}) << "no EXIF is no time, not an error";

    auto placed = bare;
    ASSERT_EQ(editMetadata(placed, {MetadataOperation::SetLocation, {}, {}, {1, 2, {}}}), true);
    EXPECT_EQ(readLocated(head(placed)), true);
}

// The old position must not survive a new one as unused bytes: whoever has the file could
// read where it was first said to be taken. Each value of the sample's GPS directory, a
// rational like 49/1 or 11/1, is looked for in the file afterwards.
TEST_F(Writer, MetadataLeavesNoTraceOfAReplacedLocation) {
    test::JpegOptions options;
    options.exif = test::exampleExifBlock(false);
    auto bytes = test::encodeJpeg(options);
    const auto oldExif = test::decodeJpeg(bytes).exif;
    ASSERT_TRUE(parseExif(oldExif).latitude);
    // The sample's latitude in degrees, minutes and tenths of seconds, big-endian.
    const auto latitude = *parseExif(oldExif).latitude;
    const auto degrees = static_cast<std::uint32_t>(latitude);
    const auto minutes = static_cast<std::uint32_t>((latitude - degrees) * 60);
    const std::array<std::uint8_t, 16> oldDegreesAndMinutes{0, 0, 0, static_cast<std::uint8_t>(degrees), 0, 0, 0, 1,
                                                            0, 0, 0, static_cast<std::uint8_t>(minutes), 0, 0, 0, 1};
    ASSERT_FALSE(std::ranges::search(bytes, oldDegreesAndMinutes).empty()) << "the sample changed";
    ASSERT_EQ(editMetadata(bytes, {MetadataOperation::SetLocation, {}, {}, {10.5, 20.25, {}}}), true);
    EXPECT_TRUE(std::ranges::search(bytes, oldDegreesAndMinutes).empty());
}

// A TIFF's own page carries the position, the strips untouched.
TEST_F(Writer, MetadataSetsALocationInATiff) {
    const auto path = m_folder / "page.tif";
    test::writeTiff(path, {test::TiffImage{.width = 32, .height = 32}});
    auto bytes = readFile(path);
    ASSERT_TRUE(bytes) << bytes.error();
    const auto original = *bytes;
    ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::SetLocation, {}, {}, {-1.5, -2.25, 300}}, 0), true);
    const auto exif = parseExif(*bytes);
    ASSERT_TRUE(exif.latitude && exif.longitude && exif.altitude);
    EXPECT_NEAR(*exif.latitude, -1.5, 1e-7);
    EXPECT_NEAR(*exif.longitude, -2.25, 1e-7);
    EXPECT_NEAR(*exif.altitude, 300, 0.01);
    ASSERT_TRUE(writeFileSafely(path, *bytes, true));
    const auto source = openImageSource(path);
    ASSERT_TRUE(source) << source.error();
    const auto tile = (*source)->readTile({0, 0, 0, 0}, {});
    EXPECT_TRUE(tile) << (tile ? "" : tile.error());
    // The viewer reads the position back, for the info panel and the map.
    const ExifData shown = (*source)->subimages().front().exif;
    ASSERT_TRUE(shown.latitude && shown.longitude);
    EXPECT_NEAR(*shown.latitude, -1.5, 1e-7);
    EXPECT_NEAR(*shown.longitude, -2.25, 1e-7);
}

// A bare JPEG XL codestream and a simple WebP must gain metadata without encoding their pixels.
TEST_F(Writer, MetadataCanPromoteBareJpegXlAndSimpleWebp) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    const CaptureTime stamp{"2026-11-27 16:00:00", "+01:00"};
    const WriteOptions formats[]{WebpWriteOptions{.lossless = true}, JxlWriteOptions{.lossless = true}};
    for (const auto& format : formats) {
        if (!canWrite(format)) {
            continue;
        }
        SCOPED_TRACE(extensionFor(format));
        auto bytes = encodeImage(image, {}, format);
        ASSERT_TRUE(bytes) << bytes.error();
        const auto original = *bytes;
        ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::CaptureTime, stamp, {}}), true);
        EXPECT_EQ(readCaptureTime(*bytes), stamp);
        const auto encoded = std::span(original).subspan(std::holds_alternative<WebpWriteOptions>(format) ? 12 : 0);
        EXPECT_FALSE(std::ranges::search(*bytes, encoded).empty());
    }
}

// The reduced IFD is a pyramid level of page one, never the directory for page two.
// The offsets in the original BigTIFF and the reader's two visible pages are the oracle.
TEST_F(Writer, MetadataFindsTheVisibleBigTiffPagePastReducedDirectories) {
    const auto path = m_folder / "pyramid.tif";
    const test::TiffImage main{.width = 64, .height = 64};
    const test::TiffImage overview{.width = 32, .height = 32, .reduced = true};
    test::writeTiff(path, {main, overview, main}, true);
    ASSERT_EQ(tiffDirectoryForPage(path, 1), 2);
    auto bytes = readFile(path);
    ASSERT_TRUE(bytes) << bytes.error();
    const CaptureTime stamp{"2026-11-27 16:00:00", "+01:00"};
    ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::CaptureTime, stamp, {}}, 2), true);
    EXPECT_EQ(readCaptureTime(*bytes, 0), CaptureTime{});
    EXPECT_EQ(readCaptureTime(*bytes, 1), CaptureTime{});
    EXPECT_EQ(readCaptureTime(*bytes, 2), stamp);
    ASSERT_TRUE(writeFileSafely(path, *bytes, true));
    {
        const auto source = openImageSource(path);
        ASSERT_TRUE(source) << source.error();
        ASSERT_EQ((*source)->subimages().size(), 2);
        EXPECT_EQ((*source)->subimages()[1].exif.captureOffset, stamp.offset);
    }
    ASSERT_EQ(editMetadata(*bytes, {MetadataOperation::RemoveMetadata, {}, {}}, -1), true);
    EXPECT_EQ(readCaptureTime(*bytes, 2), CaptureTime{});
}

// A damaged block must stay untouched when an edit cannot safely locate its fields.
TEST_F(Writer, MetadataRejectsTruncatedFilesWithoutChangingTheInput) {
    const std::vector<std::uint8_t> truncated{0xff, 0xd8, 0xff, 0xe1, 0, 38, 'E', 'x', 'i', 'f', 0, 0};
    auto input = truncated;
    EXPECT_FALSE(editMetadata(input, {MetadataOperation::RemoveMetadata, {}, {}}));
    EXPECT_EQ(input, truncated);
}

TEST_F(Writer, EveryFormatGivesBackTheImage) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    const Case cases[] = {
        {"JPEG", JpegWriteOptions{.quality = 95, .chroma = ChromaSubsampling::Full}, 12, 1.5},
        {"PNG", PngWriteOptions{}, 0, 0},
        {"TIFF none", TiffWriteOptions{.compression = TiffCompression::None}, 0, 0},
        {"TIFF LZW", TiffWriteOptions{.compression = TiffCompression::Lzw}, 0, 0},
        {"TIFF Deflate", TiffWriteOptions{.compression = TiffCompression::Deflate}, 0, 0},
        {"WebP", WebpWriteOptions{.quality = 95}, 24, 3},
        {"WebP lossless", WebpWriteOptions{.lossless = true}, 0, 0},
        {"AVIF", AvifWriteOptions{.quality = 95, .chroma = ChromaSubsampling::Full}, 12, 1.5},
        // Its colour space loses a little at the most saturated edge, here red 0 and green 255.
        {"JPEG XL", JxlWriteOptions{.distance = 0.5F}, 24, 1.5},
        {"JPEG XL lossless", JxlWriteOptions{.lossless = true}, 0, 0},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        if (!canWrite(c.options)) {
            continue;
        }
        const ReadBack back = roundTrip(image, c.options);
        ASSERT_FALSE(back.pixels.isNull());
        ASSERT_EQ(back.pixels.size(), image.size());
        const Difference d = difference(image, back.pixels);
        EXPECT_LE(d.largest, c.largest);
        EXPECT_LE(d.mean, c.mean);
    }
}

TEST_F(Writer, KeepsTheColourProfileAndTheExif) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    WriteMetadata metadata;
    metadata.iccProfile = rgbProfile();
    metadata.exif = test::exampleExifBlock(true);
    const WriteOptions all[] = {JpegWriteOptions{}, PngWriteOptions{}, TiffWriteOptions{}, WebpWriteOptions{},
                                AvifWriteOptions{}, JxlWriteOptions{}, JxlWriteOptions{.lossless = true}};
    for (const WriteOptions& options : all) {
        SCOPED_TRACE(std::string(extensionFor(options)));
        if (!canWrite(options)) {
            continue;
        }
        const ReadBack back = roundTrip(image, options, metadata);
        if (const auto* jxl = std::get_if<JxlWriteOptions>(&options); jxl && !jxl->lossless) {
            // Lossy JPEG XL stores a profile it recognises as a description, and gives back
            // one made from that, which converts the same.
            EXPECT_TRUE(convertTheSame(back.info.iccProfile, metadata.iccProfile));
        } else {
            EXPECT_EQ(back.info.iccProfile, metadata.iccProfile);
        }
        if (std::holds_alternative<TiffWriteOptions>(options)) {
            continue;  // EXIF in TIFF is not written yet
        }
        EXPECT_TRUE(back.info.exif.present);
        EXPECT_EQ(back.info.exif.make, "Canon");
        EXPECT_EQ(back.info.exif.iso, 400);
        // The pixels are written upright, so the orientation they had does not apply.
        EXPECT_EQ(back.info.exif.orientation, Orientation::Normal);
        // And the block itself comes back, for the next file to be written from it.
        EXPECT_EQ(parseExif(back.info.rawExif).model, "Canon EOS 5D");
    }
}

TEST_F(Writer, KeepsTheXmpWithItsOrientationReset) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, smooth);
    const std::string packet = R"(<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">)"
                               R"(<rdf:Description xmlns:tiff="http://ns.adobe.com/tiff/1.0/" xmlns:xmp="http://ns.adobe.com/xap/1.0/")"
                               R"( tiff:Orientation="6" xmp:Rating="4"/></rdf:RDF></x:xmpmeta>)";
    WriteMetadata metadata;
    metadata.xmp.assign(packet.begin(), packet.end());
    std::string expected = packet;
    expected.replace(expected.find("\"6\""), 3, "\"1\"");

    const WriteOptions all[] = {JpegWriteOptions{}, PngWriteOptions{}, TiffWriteOptions{}, WebpWriteOptions{},
                                AvifWriteOptions{}, JxlWriteOptions{}};
    for (const WriteOptions& options : all) {
        SCOPED_TRACE(std::string(extensionFor(options)));
        if (!canWrite(options)) {
            continue;
        }
        const auto bytes = encodeImage(image, metadata, options);
        ASSERT_TRUE(bytes) << bytes.error();
        // Every format stores the packet uncompressed, so it shows in the file as it is.
        const std::string_view file(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        EXPECT_NE(file.find(expected), std::string_view::npos);
        // And the readers find it.
        const ReadBack back = roundTrip(image, options, metadata);
        EXPECT_EQ(std::string(back.info.xmp.begin(), back.info.xmp.end()), expected);
    }
}

TEST_F(Writer, GrayPixelsAreWrittenAsGray) {
    const ImageBuffer gray = makeImage({64, 48}, PixelFormat::Bgrx8, [](int x, int, int) { return x / 63.0; });
    const WriteOptions grayable[] = {JpegWriteOptions{}, PngWriteOptions{}, JxlWriteOptions{.lossless = true}};
    WriteMetadata withRgbProfile;
    withRgbProfile.iccProfile = rgbProfile();
    for (const WriteOptions& options : grayable) {
        SCOPED_TRACE(std::string(extensionFor(options)));
        if (!canWrite(options)) {
            continue;
        }
        EXPECT_EQ(roundTrip(gray, options).info.stored.colorModel, "Grayscale");
        // An RGB profile becomes a gray one with its curve, which shows the grays the same.
        const ReadBack back = roundTrip(gray, options, withRgbProfile);
        EXPECT_EQ(back.info.stored.colorModel, "Grayscale");
        EXPECT_TRUE(showsGraysAlike(back.info.iccProfile, withRgbProfile.iccProfile));
    }
    EXPECT_EQ(roundTrip(gray, TiffWriteOptions{}).info.stored.colorModel, "Grayscale");
    const ReadBack tiff = roundTrip(gray, TiffWriteOptions{}, withRgbProfile);
    EXPECT_EQ(tiff.info.stored.colorModel, "Grayscale");
    EXPECT_TRUE(showsGraysAlike(tiff.info.iccProfile, withRgbProfile.iccProfile));
}

TEST_F(Writer, DeepGrayPixelsAreWrittenAsGray) {
    const ImageBuffer gray = makeImage({64, 48}, PixelFormat::Rgba16, [](int x, int, int) { return x / 63.0; });
    const ReadBack png = roundTrip(gray, PngWriteOptions{});
    EXPECT_EQ(png.info.stored.colorModel, "Grayscale");
    EXPECT_EQ(png.info.stored.bitsPerSample, 16);
    EXPECT_EQ(png.info.format, PixelFormat::Gray16);
    const ImageBuffer floats = makeImage({64, 48}, PixelFormat::Rgba32F, [](int x, int, int) { return x / 63.0; });
    EXPECT_EQ(roundTrip(floats, TiffWriteOptions{}).info.format, PixelFormat::Gray32F);
}

TEST_F(Writer, DeepImagesKeepTheirDepthWhereTheFormatCan) {
    // Steps finer than 8 bits can hold, which a reduction would lose.
    const auto fine = [](int x, int y, int c) { return (x * 48 + y + c * 7) / 4000.0; };
    const ImageBuffer rgb16 = makeImage({64, 48}, PixelFormat::Rgba16, fine);
    const ImageBuffer gray16 = makeImage({64, 48}, PixelFormat::Gray16, fine);
    const ImageBuffer grayFloat = makeImage({64, 48}, PixelFormat::Gray32F, [](int x, int y, int) { return x * 0.01 - y * 0.5; });

    for (const WriteOptions& options : {WriteOptions{PngWriteOptions{}}, WriteOptions{TiffWriteOptions{}},
                                        WriteOptions{JxlWriteOptions{.lossless = true}}}) {
        SCOPED_TRACE(std::string(extensionFor(options)));
        if (!canWrite(options)) {
            continue;
        }
        const ReadBack colour = roundTrip(rgb16, options);
        EXPECT_EQ(colour.pixels.format(), PixelFormat::Rgba16);
        EXPECT_EQ(difference(rgb16, colour.pixels).largest, 0);
        const ReadBack gray = roundTrip(gray16, options);
        EXPECT_EQ(gray.pixels.format(), PixelFormat::Gray16);
        EXPECT_EQ(difference(gray16, gray.pixels, 1).largest, 0);
    }

    // Floats, even outside 0 to 1, stay exactly as they were in TIFF.
    const ReadBack floats = roundTrip(grayFloat, TiffWriteOptions{});
    ASSERT_EQ(floats.pixels.format(), PixelFormat::Gray32F);
    EXPECT_EQ(difference(grayFloat, floats.pixels, 1).largest, 0);

    // AVIF keeps 10 bits of them.
    if (canWrite(AvifWriteOptions{})) {
        const ReadBack avif = roundTrip(rgb16, AvifWriteOptions{.quality = 100, .chroma = ChromaSubsampling::Full});
        EXPECT_EQ(avif.pixels.format(), PixelFormat::Rgba16);
        EXPECT_LE(difference(rgb16, avif.pixels).mean, 1.0);
    }

    // JPEG holds 8 bits, so it gets the nearest 8-bit values.
    const ReadBack reduced = roundTrip(rgb16, JpegWriteOptions{.quality = 100, .chroma = ChromaSubsampling::Full});
    EXPECT_EQ(reduced.pixels.format(), PixelFormat::Bgrx8);
    EXPECT_LE(difference(rgb16, reduced.pixels).largest, 3);
}

// A picture with alpha for the tests below: the colours of `smooth`, with alpha falling from
// opaque on the left to fully transparent in the last columns, where the colours stay, so a
// writer that drops what cannot be seen is caught.
ImageBuffer makeTransparent(PixelFormat format) {
    const ImageBuffer image = makeImage({64, 48}, format, smooth);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const double alpha = std::max(0.0, 1.0 - x / 56.0);
            switch (format) {
            case PixelFormat::Bgrx8:
                reinterpret_cast<std::uint8_t*>(image.row(y))[x * 4 + 3] = static_cast<std::uint8_t>(std::lround(alpha * 255));
                break;
            case PixelFormat::Rgba16:
                reinterpret_cast<std::uint16_t*>(image.row(y))[x * 4 + 3] = static_cast<std::uint16_t>(std::lround(alpha * 65535));
                break;
            default:
                reinterpret_cast<float*>(image.row(y))[x * 4 + 3] = static_cast<float>(alpha);
                break;
            }
        }
    }
    return image.withAlpha(true);
}

// Alpha in 8-bit steps, as sampleAt gives the colours.
double alphaAt(const ImageBuffer& image, int x, int y) {
    switch (image.format()) {
    case PixelFormat::Bgrx8:   return reinterpret_cast<const std::uint8_t*>(image.row(y))[x * 4 + 3];
    case PixelFormat::Rgba16:  return reinterpret_cast<const std::uint16_t*>(image.row(y))[x * 4 + 3] / 257.0;
    case PixelFormat::Rgba32F: return reinterpret_cast<const float*>(image.row(y))[x * 4 + 3] * 255.0;
    default:                   return 255;
    }
}

double largestAlphaDifference(const ImageBuffer& a, const ImageBuffer& b) {
    double largest = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            largest = std::max(largest, std::abs(alphaAt(a, x, y) - alphaAt(b, x, y)));
        }
    }
    return largest;
}

// Why: converting between lossless formats must not change a transparent picture at all.
// Input: a made-up picture with every degree of alpha, at 8 and 16 bits and, for TIFF, which
// alone here holds them, in floats. It is written and
// read back with the program's own readers; the truth is the picture itself, every sample of
// every pixel, the colours under full transparency included.
TEST_F(Writer, LosslessFormatsGiveBackATransparentPictureExactly) {
    // A format this build lacks is passed over below, so say which ones it must not lack.
    ASSERT_TRUE(canWrite(PngWriteOptions{}));
#ifdef IV_HAVE_WEBP
    ASSERT_TRUE(canWrite(WebpWriteOptions{}));
#endif
#ifdef IV_HAVE_JXL
    ASSERT_TRUE(canWrite(JxlWriteOptions{}));
#endif
    for (const PixelFormat format : {PixelFormat::Bgrx8, PixelFormat::Rgba16, PixelFormat::Rgba32F}) {
        const ImageBuffer image = makeTransparent(format);
        for (const WriteOptions& options : {WriteOptions{PngWriteOptions{}}, WriteOptions{TiffWriteOptions{}},
                                            WriteOptions{WebpWriteOptions{.lossless = true}},
                                            WriteOptions{JxlWriteOptions{.lossless = true}}}) {
            if (!canWrite(options) || (format == PixelFormat::Rgba16 && std::holds_alternative<WebpWriteOptions>(options))) {
                continue;  // WebP holds 8 bits
            }
            if (format == PixelFormat::Rgba32F && !std::holds_alternative<TiffWriteOptions>(options)) {
                continue;
            }
            SCOPED_TRACE(std::string(extensionFor(options)) + (format == PixelFormat::Bgrx8    ? ", 8 bits"
                                                               : format == PixelFormat::Rgba16 ? ", 16 bits"
                                                                                               : ", float"));
            EXPECT_TRUE(holdsAlpha(options));
            const ReadBack back = roundTrip(image, options);
            ASSERT_FALSE(back.pixels.isNull());
            EXPECT_TRUE(back.info.alpha);
            ASSERT_TRUE(back.pixels.hasAlpha());
            ASSERT_EQ(back.pixels.format(), format);
            const auto rowBytes = static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(bytesPerPixel(format));
            for (int y = 0; y < image.height(); ++y) {
                ASSERT_EQ(std::memcmp(image.row(y), back.pixels.row(y), rowBytes), 0) << "row " << y;
            }
        }
    }
}

// Lossy formats keep alpha too. Alpha itself comes back as it was, or nearly; the colours are
// compared where the picture is opaque enough to show them (the left half), within what the
// same formats lose on an opaque picture.
TEST_F(Writer, LossyFormatsKeepAlpha) {
#ifdef IV_HAVE_AVIF
    ASSERT_TRUE(canWrite(AvifWriteOptions{}));
#endif
    const ImageBuffer image = makeTransparent(PixelFormat::Bgrx8);
    struct Lossy {
        WriteOptions options;
        double alpha;
        double colour;
    };
    const Lossy cases[] = {
        {WebpWriteOptions{.quality = 95}, 0, 24},
        {AvifWriteOptions{.quality = 95, .chroma = ChromaSubsampling::Full}, 0, 12},
        {JxlWriteOptions{.distance = 0.5F}, 3, 24},
    };
    for (const Lossy& c : cases) {
        if (!canWrite(c.options)) {
            continue;
        }
        SCOPED_TRACE(std::string(extensionFor(c.options)));
        const ReadBack back = roundTrip(image, c.options);
        ASSERT_FALSE(back.pixels.isNull());
        EXPECT_TRUE(back.info.alpha);
        ASSERT_TRUE(back.pixels.hasAlpha());
        EXPECT_LE(largestAlphaDifference(image, back.pixels), c.alpha);
        const int half = image.width() / 2;
        EXPECT_LE(difference(image.view(0, 0, half, image.height()), back.pixels.view(0, 0, half, image.height())).largest, c.colour);
    }
}

// JPEG has no alpha: it gets the picture as it looks on mid gray, so the fully transparent
// right edge comes back gray 128, and the file has no alpha.
TEST_F(Writer, JpegGetsATransparentPictureOnMidGray) {
    const ImageBuffer image = makeTransparent(PixelFormat::Bgrx8);
    const JpegWriteOptions options{.quality = 100, .chroma = ChromaSubsampling::Full};
    EXPECT_FALSE(holdsAlpha(options));
    const ReadBack back = roundTrip(image, options);
    ASSERT_FALSE(back.pixels.isNull());
    EXPECT_FALSE(back.info.alpha);
    EXPECT_FALSE(back.pixels.hasAlpha());
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(sampleAt(back.pixels, 62, 24, c), 128, 2);
    }
}

// Gray pixels with alpha are written as gray with alpha where the format has that, which PNG,
// TIFF and JPEG XL do, and come back with their alpha, exactly. The file says what it holds.
TEST_F(Writer, GrayPixelsWithAlphaAreWrittenAsGrayWithAlpha) {
    ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, [](int x, int, int) { return x / 63.0; });
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            reinterpret_cast<std::uint8_t*>(image.row(y))[x * 4 + 3] = static_cast<std::uint8_t>(y * 5);
        }
    }
    image = image.withAlpha(true);
    for (const WriteOptions& options : {WriteOptions{PngWriteOptions{}}, WriteOptions{TiffWriteOptions{}},
                                        WriteOptions{JxlWriteOptions{.lossless = true}}}) {
        if (!canWrite(options)) {
            continue;
        }
        SCOPED_TRACE(std::string(extensionFor(options)));
        const ReadBack back = roundTrip(image, options);
        ASSERT_FALSE(back.pixels.isNull());
        EXPECT_EQ(back.info.stored.colorModel, "Grayscale + alpha");
        ASSERT_TRUE(back.pixels.hasAlpha());
        ASSERT_EQ(back.pixels.format(), PixelFormat::Bgrx8);
        for (int y = 0; y < image.height(); ++y) {
            ASSERT_EQ(std::memcmp(image.row(y), back.pixels.row(y), static_cast<std::size_t>(image.width()) * 4), 0) << "row " << y;
        }
    }
}

// The case this was built for: a transparent PNG saved as lossless WebP, the way Save As and a
// conversion do it, through saveSubimage. The WebP decodes to the very pixels the PNG does.
// The PNG has a colour profile, which sends the WebP through the code that adds metadata, and
// the profile has to arrive too.
TEST_F(Writer, ATransparentPngSavedAsLosslessWebpIsTheSamePicture) {
    if (!canWrite(PngWriteOptions{}) || !canWrite(WebpWriteOptions{})) {
        GTEST_SKIP();
    }
    const ImageBuffer image = makeTransparent(PixelFormat::Bgrx8);
    const fs::path png = m_folder / "from.png";
    WriteMetadata metadata;
    metadata.iccProfile = rgbProfile();
    ASSERT_TRUE(writeImage(png, image, metadata, PngWriteOptions{}, true));
    const auto source = openImageSource(png);
    ASSERT_TRUE(source) << source.error();
    const fs::path webp = m_folder / "to.webp";
    const auto saved = saveSubimage(**source, 0, webp, WebpWriteOptions{.lossless = true}, {}, true);
    ASSERT_TRUE(saved) << saved.error();
    const auto converted = openImageSource(webp);
    ASSERT_TRUE(converted) << converted.error();
    EXPECT_EQ((*converted)->subimages()[0].iccProfile, metadata.iccProfile);
    const auto tile = (*converted)->readTile({0, 0, 0, 0}, {});
    ASSERT_TRUE(tile) << tile.error();
    ASSERT_TRUE(tile->hasAlpha());
    for (int y = 0; y < image.height(); ++y) {
        ASSERT_EQ(std::memcmp(image.row(y), tile->row(y), static_cast<std::size_t>(image.width()) * 4), 0) << "row " << y;
    }
}

TEST_F(Writer, JpegFollowsItsOptions) {
    const ImageBuffer image = makeImage({64, 48}, PixelFormat::Bgrx8, [](int x, int y, int c) {
        return ((x * 7 + y * 13 + c * 5) % 17) / 16.0;  // busy, so that quality shows in the size
    });
    const ReadBack low = roundTrip(image, JpegWriteOptions{.quality = 30});
    const ReadBack high = roundTrip(image, JpegWriteOptions{.quality = 95});
    EXPECT_LT(low.fileSize, high.fileSize);
    EXPECT_EQ(high.info.stored.chromaSubsampling, "4:2:0");
    EXPECT_EQ(roundTrip(image, JpegWriteOptions{.chroma = ChromaSubsampling::Full}).info.stored.chromaSubsampling, "4:4:4");
    EXPECT_EQ(roundTrip(image, JpegWriteOptions{.chroma = ChromaSubsampling::Horizontal}).info.stored.chromaSubsampling, "4:2:2");
}

TEST_F(Writer, NeverReplacesAFileUnlessTold) {
    const ImageBuffer image = makeImage({8, 8}, PixelFormat::Bgrx8, smooth);
    const fs::path path = m_folder / "a.png";
    ASSERT_TRUE(writeImage(path, image, {}, JpegWriteOptions{}, false));
    const auto again = writeImage(path, image, {}, JpegWriteOptions{}, false);
    ASSERT_FALSE(again);
    EXPECT_NE(again.error().find("already exists"), std::string::npos);
    EXPECT_TRUE(writeImage(path, image, {}, JpegWriteOptions{}, true));
    EXPECT_FALSE(writeImage(m_folder / "b.png", ImageBuffer{}, {}, JpegWriteOptions{}, false));
}

TEST(WriterFormats, FollowTheExtension) {
    EXPECT_TRUE(std::holds_alternative<JpegWriteOptions>(*optionsForExtension("a/b.JPG")));
    EXPECT_TRUE(std::holds_alternative<TiffWriteOptions>(*optionsForExtension("b.tiff")));
    EXPECT_FALSE(optionsForExtension("b.gif"));
    EXPECT_EQ(extensionFor(PngWriteOptions{}), "png");
}

}  // namespace

// Why: Cancel during a save must leave no file, and JPEG XL can take minutes, so it stops on the
// way. Input: a picture of noise, which is slow to encode, in every format, stopped before the
// start, and as JPEG XL stopped from another thread soon after it. The truth: the error says so,
// and the file that was there is unchanged.
TEST_F(Writer, AStoppedWriteLeavesTheFileAsItWas) {
    ImageBuffer image = ImageBuffer::create({900, 700}, PixelFormat::Bgrx8);
    std::uint32_t random = 1;
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<std::uint8_t*>(image.row(y));
        for (int x = 0; x < image.width() * 4; ++x) {
            random = random * 1664525U + 1013904223U;
            row[x] = static_cast<std::uint8_t>(random >> 24);
        }
    }
    const auto path = m_folder / "old";
    std::ofstream(path) << "old";
    const auto expectStopped = [&](const WriteOptions& options, const std::stop_token& stop) {
        const auto written = writeImage(path, image, {}, options, true, stop);
        ASSERT_FALSE(written);
        EXPECT_EQ(written.error(), "cancelled") << extensionFor(options);
        EXPECT_EQ(std::filesystem::file_size(path), 3U) << extensionFor(options);
    };
    std::stop_source before;
    before.request_stop();
    for (const WriteOptions& options : {WriteOptions{JpegWriteOptions{}}, WriteOptions{PngWriteOptions{}}, WriteOptions{TiffWriteOptions{}},
                                        WriteOptions{WebpWriteOptions{}}, WriteOptions{AvifWriteOptions{}}, WriteOptions{JxlWriteOptions{}}}) {
        if (canWrite(options)) {
            expectStopped(options, before.get_token());
        }
    }
    JxlWriteOptions slow;
    slow.effort = 9;
    if (canWrite(slow)) {
        std::stop_source during;
        std::jthread later([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            during.request_stop();
        });
        expectStopped(slow, during.get_token());
    }
}

}  // namespace iv
