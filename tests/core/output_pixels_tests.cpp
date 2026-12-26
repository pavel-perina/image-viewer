// What a save changes of the pixels on request: colours to sRGB and depth to eight bits
// (core/save/output_pixels.h). The pictures are made up. The truth for colours was worked out from
// the primaries and curves of Adobe RGB (1998) and sRGB outside this program; for depth it is the
// average of the pixels, which dithering keeps.

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "core/color/color.h"
#include "core/edit/image_layer.h"
#include "core/formats/jpeg_source.h"
#include "core/metadata/exif.h"
#include "core/model/whole_image_source.h"
#include "core/save/output_pixels.h"
#include "core/save/save_image.h"

using namespace iv;

namespace {

using Colour = std::array<double, 4>;  // R, G, B and alpha, in steps of 1/255

// A picture of one colour. Gray formats take R.
ImageBuffer filled(PixelFormat format, const Colour& colour, Size size = {64, 64}) {
    ImageBuffer image = ImageBuffer::create(size, format);
    const int channels = isGray(format) ? 1 : 4;
    for (int y = 0; y < size.height; ++y) {
        for (int i = 0; i < size.width * channels; ++i) {
            const auto c = static_cast<std::size_t>(i % channels);
            switch (format) {
            case PixelFormat::Bgrx8: reinterpret_cast<std::uint8_t*>(image.row(y))[i] = static_cast<std::uint8_t>(colour[c < 3 ? 2 - c : 3]); break;
            case PixelFormat::Gray8: reinterpret_cast<std::uint8_t*>(image.row(y))[i] = static_cast<std::uint8_t>(colour[0]); break;
            case PixelFormat::Gray16:
            case PixelFormat::Rgba16: reinterpret_cast<std::uint16_t*>(image.row(y))[i] = static_cast<std::uint16_t>(std::lround(colour[c] * 257)); break;
            case PixelFormat::Gray32F:
            case PixelFormat::Rgba32F: reinterpret_cast<float*>(image.row(y))[i] = static_cast<float>(colour[c] / 255); break;
            }
        }
    }
    return image;
}

// The average colour, in the same steps.
Colour average(const ImageBuffer& image) {
    Colour sum{};
    const int channels = isGray(image.format()) ? 1 : 4;
    for (int y = 0; y < image.height(); ++y) {
        for (int i = 0; i < image.width() * channels; ++i) {
            auto c = static_cast<std::size_t>(i % channels);
            double value = 0;
            switch (image.format()) {
            case PixelFormat::Bgrx8: c = c < 3 ? 2 - c : 3; [[fallthrough]];
            case PixelFormat::Gray8: value = reinterpret_cast<const std::uint8_t*>(image.row(y))[i]; break;
            case PixelFormat::Gray16:
            case PixelFormat::Rgba16: value = reinterpret_cast<const std::uint16_t*>(image.row(y))[i] / 257.0; break;
            case PixelFormat::Gray32F:
            case PixelFormat::Rgba32F: value = reinterpret_cast<const float*>(image.row(y))[i] * 255.0; break;
            }
            sum[c] += value / (image.width() * image.height());
        }
    }
    return sum;
}

SubimageInfo adobeRgb(PixelFormat format) {
    SubimageInfo info;
    info.format = format;
    info.iccProfile = adobeRgbProfile();
    return info;
}

void expectNear(const Colour& actual, const Colour& expected, double tolerance, const char* what) {
    for (std::size_t c = 0; c < 4; ++c) {
        EXPECT_NEAR(actual[c], expected[c], tolerance) << what << ", channel " << c;
    }
}

}  // namespace

// Why: a wide-gamut photo looks dull where its profile is ignored, so its colours must be changed
// rather than its profile dropped. Input: two Adobe RGB colours at every depth, one with alpha.
// The truth: the sRGB values worked out apart, and the alpha as it was.
TEST(OutputPixels, AdobeRgbColoursAreConvertedAtEveryDepth) {
    for (const PixelFormat format : {PixelFormat::Bgrx8, PixelFormat::Rgba16, PixelFormat::Rgba32F}) {
        const double tolerance = format == PixelFormat::Bgrx8 ? 1.0 : 0.05;
        const auto warm = toSrgb(filled(format, {200, 100, 50, 255}), adobeRgb(format));
        EXPECT_EQ(warm.format(), format);
        expectNear(average(warm), {227.07, 100.07, 42.35, 255}, tolerance, "warm");
        const auto green = toSrgb(filled(format, {100, 150, 120, 90}).withAlpha(true), adobeRgb(format));
        EXPECT_TRUE(green.hasAlpha());
        expectNear(average(green), {65.98, 151.41, 119.28, 90}, tolerance, "green");
    }
}

// Why: most photos are sRGB already and must not change at all. Input: a picture without a profile
// and one with a damaged profile. The truth: the very same pixels.
TEST(OutputPixels, SrgbPicturesComeBackAsTheyAre) {
    const ImageBuffer image = filled(PixelFormat::Rgba16, {200, 100, 50, 255});
    SubimageInfo info;
    info.format = image.format();
    EXPECT_EQ(toSrgb(image, info).row(0), image.row(0));
    info.iccProfile = {1, 2, 3};
    EXPECT_EQ(toSrgb(image, info).row(0), image.row(0));
}

// Why: 16-bit pictures reduced by rounding show steps in a sky. Input: values between two steps of
// eight bits, gray and colour, at each deeper format. The truth: only those two steps are used and
// their average is the value; and the colours of a gray pixel stay equal.
TEST(OutputPixels, EightBitsKeepTheAverageOfDeeperOnes) {
    for (const PixelFormat format : {PixelFormat::Rgba16, PixelFormat::Rgba32F, PixelFormat::Gray16, PixelFormat::Gray32F}) {
        const ImageBuffer reduced = toEightBits(filled(format, {100.3, 100.3, 100.3, 255}, {256, 256}));
        EXPECT_EQ(reduced.format(), isGray(format) ? PixelFormat::Gray8 : PixelFormat::Bgrx8);
        EXPECT_NEAR(average(reduced)[0], 100.3, 0.02);
        const int channels = isGray(format) ? 1 : 4;
        for (int x = 0; x < reduced.width(); ++x) {
            const auto* p = reinterpret_cast<const std::uint8_t*>(reduced.row(7)) + x * channels;
            EXPECT_TRUE(p[0] == 100 || p[0] == 101);
            if (channels == 4) {
                EXPECT_TRUE(p[0] == p[1] && p[1] == p[2] && p[3] == 255);
            }
        }
    }
}

// Why: black, white and flat areas that eight bits hold exactly must not get noise. Input: each of
// the 256 values in 16 bits, and floats past both ends. The truth: exactly those values.
TEST(OutputPixels, ValuesEightBitsHoldStayExact) {
    for (int value = 0; value < 256; ++value) {
        const ImageBuffer reduced = toEightBits(filled(PixelFormat::Gray16, {static_cast<double>(value)}, {32, 4}));
        for (int x = 0; x < 32; ++x) {
            ASSERT_EQ(static_cast<int>(reduced.row(2)[x]), value);
        }
    }
    EXPECT_EQ(average(toEightBits(filled(PixelFormat::Rgba32F, {400, -50, 255, 255}))), (Colour{255, 0, 255, 255}));
    const ImageBuffer eight = filled(PixelFormat::Bgrx8, {1, 2, 3, 255});
    EXPECT_EQ(toEightBits(eight).row(0), eight.row(0));
}

// Why: the file must not say Adobe RGB of pixels that no longer are, neither by a profile nor by the
// camera's mark in EXIF, or viewers would convert them again. Input: a 16-bit Adobe RGB picture
// whose EXIF has both marks, saved as JPEG with and without the option. The truth: read back, the
// one is Adobe RGB still, and the other is sRGB with the colours worked out apart.
TEST(OutputPixels, ASavedFileSaysTheColoursItHas) {
    // Little-endian: IFD0 with the EXIF directory, that with ColorSpace 65535 and the
    // interoperability directory, that with the index R03.
    const std::vector<std::uint8_t> exif = {
        'I', 'I', 42, 0, 8, 0, 0, 0,
        1, 0, 0x69, 0x87, 4, 0, 1, 0, 0, 0, 26, 0, 0, 0, 0, 0, 0, 0,
        2, 0, 0x01, 0xA0, 3, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0x05, 0xA0, 4, 0, 1, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0x01, 0x00, 2, 0, 4, 0, 0, 0, 'R', '0', '3', 0, 0, 0, 0, 0};
    SubimageInfo info = adobeRgb(PixelFormat::Rgba16);
    info.rawExif = exif;
    const Size size{16, 16};
    const auto source = makeWholeImageSource(info, size, [size](const std::stop_token&) -> Result<ImageBuffer> {
        return filled(PixelFormat::Rgba16, {200, 100, 50, 255}, size);
    });
    const auto path = std::filesystem::temp_directory_path() / ("iv_output_pixels_" + std::to_string(std::hash<const void*>{}(source.get())) + ".jpg");
    for (const bool srgb : {false, true}) {
        const auto saved = saveSubimage(*source, 0, path, JpegWriteOptions{.quality = 100, .chroma = {}}, {.toSrgb = srgb}, true);
        ASSERT_TRUE(saved) << saved.error();
        const auto read = openImageSource(path);
        ASSERT_TRUE(read) << read.error();
        const SubimageInfo& written = (*read)->subimages()[0];
        EXPECT_EQ(written.iccProfile.empty(), srgb);
        EXPECT_EQ(written.exif.adobeRgb, !srgb);
        expectNear(average(readLevel(**read, 0, 0, {}).value()), srgb ? Colour{227.07, 100.07, 42.35, 255} : Colour{200, 100, 50, 255}, 1.6,
                   srgb ? "converted" : "kept");
    }
    std::filesystem::remove(path);
}
