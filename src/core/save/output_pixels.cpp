#include "core/save/output_pixels.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "core/color/color.h"
#include "core/edit/image_layer.h"
#include "core/edit/image_ops.h"

namespace iv {

namespace {

// The fourth channel of one picture in place of the other's, whose depth may be another.
void copyAlpha(const ImageBuffer& from, ImageBuffer& to) {
    for (int y = 0; y < from.height(); ++y) {
        for (int x = 0; x < from.width(); ++x) {
            const std::size_t at = static_cast<std::size_t>(x) * 4 + 3;
            if (from.format() == PixelFormat::Bgrx8) {
                reinterpret_cast<std::uint8_t*>(to.row(y))[at] = reinterpret_cast<const std::uint8_t*>(from.row(y))[at];
            } else if (from.format() == PixelFormat::Rgba16) {
                reinterpret_cast<std::uint16_t*>(to.row(y))[at] = reinterpret_cast<const std::uint16_t*>(from.row(y))[at];
            } else {
                const float alpha = reinterpret_cast<const float*>(from.row(y))[at];
                if (to.format() == PixelFormat::Rgba32F) {
                    reinterpret_cast<float*>(to.row(y))[at] = alpha;
                } else {
                    reinterpret_cast<std::uint16_t*>(to.row(y))[at] = static_cast<std::uint16_t>(std::lround(std::clamp(alpha, 0.0F, 1.0F) * 65535.0F));
                }
            }
        }
    }
}

// Sixteen bits through floats, some rows at a time. Little CMS converts sixteen bits directly by a
// coarse table, which is off by as much as 20 steps of eight bits for strong dark colours.
ImageBuffer convertedExactly(const ImageBuffer& source, const ColorTransform& transform) {
    constexpr int kRows = 64;
    ImageBuffer target = ImageBuffer::create(source.size(), PixelFormat::Rgba16);
    const int samples = source.width() * 4;
    for (int top = 0; top < source.height(); top += kRows) {
        const int rows = std::min(kRows, source.height() - top);
        const ImageBuffer strip = ImageBuffer::create({source.width(), rows}, PixelFormat::Rgba32F);
        for (int y = 0; y < rows; ++y) {
            const auto* in = reinterpret_cast<const std::uint16_t*>(source.row(top + y));
            std::transform(in, in + samples, reinterpret_cast<float*>(strip.row(y)), [](std::uint16_t v) { return static_cast<float>(v) / 65535.0F; });
        }
        const ImageBuffer converted = transform.applyFloat(strip);
        for (int y = 0; y < rows; ++y) {
            const auto* in = reinterpret_cast<const float*>(converted.row(y));
            std::transform(in, in + samples, reinterpret_cast<std::uint16_t*>(target.row(top + y)),
                           [](float v) { return static_cast<std::uint16_t>(std::clamp(v, 0.0F, 1.0F) * 65535.0F + 0.5F); });
        }
    }
    return target;
}

// From 0 up to 1, without a pattern the eye finds, by the place alone.
float noiseAt(int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1U ^ static_cast<std::uint32_t>(y) * 0x85EBCA77U;
    h = (h ^ (h >> 15)) * 0x2C1B3C6DU;
    h = (h ^ (h >> 12)) * 0x297A2D39U;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) * 0x1p-24F;
}

template <typename Sample>
void reduceRow(const Sample* in, std::uint8_t* out, int width, int channels, int y) {
    const auto scaled = [](Sample value) {
        if constexpr (std::is_floating_point_v<Sample>) {
            return value >= 0 ? std::min(value, 1.0F) * 255.0F : 0.0F;  // 0 for what is no number too
        } else {
            return static_cast<float>(value) / 257.0F;
        }
    };
    for (int x = 0; x < width; ++x, in += channels, out += channels) {
        // One for all colours, or gray would come out tinted and be stored as colour.
        const float noise = noiseAt(x, y);
        if (channels == 1) {
            out[0] = static_cast<std::uint8_t>(scaled(in[0]) + noise);
            continue;
        }
        out[2] = static_cast<std::uint8_t>(scaled(in[0]) + noise);  // R, G, B to B, G, R
        out[1] = static_cast<std::uint8_t>(scaled(in[1]) + noise);
        out[0] = static_cast<std::uint8_t>(scaled(in[2]) + noise);
        out[3] = static_cast<std::uint8_t>(scaled(in[3]) + 0.5F);
    }
}

}  // namespace

ImageBuffer toSrgb(const ImageBuffer& pixels, const SubimageInfo& subimage) {
    if (subimage.iccProfile.empty()) {
        return pixels;
    }
    SubimageInfo described;
    described.iccProfile = subimage.iccProfile;
    described.stored.colorModel = isGray(pixels.format()) ? "Grayscale" : subimage.stored.colorModel;
    const ImageBuffer colours = toColour(pixels);
    described.format = colours.format();
    const auto transform = displayTransform(described, ColorTarget{});
    if (!transform) {
        return pixels;
    }
    ImageBuffer converted;
    if (colours.format() == PixelFormat::Bgrx8) {
        converted = transform->apply(colours);
    } else if (colours.format() == PixelFormat::Rgba16) {
        converted = transform->appliesToFloats() ? convertedExactly(colours, *transform) : transform->applyWide(colours);
    } else if (transform->appliesToFloats()) {
        converted = transform->applyFloat(colours);
    } else {
        converted = toDisplayWide(colours.withAlpha(false), fullRange(colours.format()), transform.get());
    }
    if (pixels.hasAlpha()) {
        copyAlpha(colours, converted);
    }
    return converted.withAlpha(pixels.hasAlpha());
}

ImageBuffer toEightBits(const ImageBuffer& pixels) {
    const PixelFormat format = pixels.format();
    if (format == PixelFormat::Bgrx8 || format == PixelFormat::Gray8) {
        return pixels;
    }
    const int channels = isGray(format) ? 1 : 4;
    ImageBuffer reduced = ImageBuffer::create(pixels.size(), channels == 1 ? PixelFormat::Gray8 : PixelFormat::Bgrx8);
    for (int y = 0; y < pixels.height(); ++y) {
        auto* out = reinterpret_cast<std::uint8_t*>(reduced.row(y));
        if (format == PixelFormat::Gray16 || format == PixelFormat::Rgba16) {
            reduceRow(reinterpret_cast<const std::uint16_t*>(pixels.row(y)), out, pixels.width(), channels, y);
        } else {
            reduceRow(reinterpret_cast<const float*>(pixels.row(y)), out, pixels.width(), channels, y);
        }
    }
    return reduced.withAlpha(pixels.hasAlpha());
}

}  // namespace iv
