#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "core/model/geometry.h"

namespace iv {

// The EXIF fields worth showing, which come from a JPEG APP1 block or from TIFF tags.
struct ExifData {
    bool present = false;  // whether a valid block was found at all
    Orientation orientation = Orientation::Normal;
    bool hasOrientation = false;  // whether it was there
    std::string make;
    std::string model;
    std::string lens;
    std::string filmSimulation;  // the look a Fujifilm camera gave its JPEG, unless the standard one
    std::string photoStyle;      // the same of a Panasonic
    std::string software;
    std::string dateTaken;  // "YYYY-MM-DD HH:MM:SS", empty if unknown
    std::string captureOffset;  // EXIF OffsetTimeOriginal, only with DateTimeOriginal
    std::optional<double> exposureSeconds;
    std::optional<double> fNumber;
    std::optional<double> focalLength;     // millimetres
    std::optional<double> focalLength35mm;  // millimetres, the equivalent on 35mm film
    std::optional<double> exposureBias;     // EV
    std::optional<int> iso;
    std::optional<int> meteringMode;  // as stored: 1 average, 3 spot, 5 pattern and so on
    std::optional<int> whiteBalance;  // as stored: 0 auto, 1 manual
    // The same by the camera's own name, which says more: "Auto (warm)", and the temperature in kelvin
    // it settled on. Of a Panasonic only.
    std::string whiteBalanceMode;
    std::optional<int> colorTemperature;
    std::optional<int> lightSource;   // as stored: 1 daylight, 10 cloudy, 11 shade and so on
    bool adobeRgb = false;  // a camera set to Adobe RGB, which says so here instead of a profile
    // Where it was taken, in degrees with south and west negative, if both are known.
    std::optional<double> latitude;
    std::optional<double> longitude;
    std::optional<double> altitude;  // metres above sea level, negative below
};

// Reads a TIFF structure holding EXIF, with or without the "Exif\0\0" that precedes it in a
// JPEG APP1 marker. The data is untrusted; whatever is malformed is left out.
ExifData parseExif(std::span<const std::uint8_t> app1);

// The TIFF structure of an EXIF block, without the "Exif\0\0" that may precede it, or nothing
// if it does not start like one.
std::span<const std::uint8_t> exifTiffStructure(std::span<const std::uint8_t> block);

// For pixels stored upright at the given size: sets the orientation to 1 and the stored pixel
// dimensions, and unlinks the thumbnail, which would show the old pixels. Works in place on a
// TIFF structure (without "Exif\0\0"), keeping its size so that offsets in maker notes hold.
// Whatever is malformed is left alone.
void resetExifForPixels(std::span<std::uint8_t> tiff, int width, int height);

// The density of the pixels, as IFD0's XResolution, YResolution and ResolutionUnit give it.
// For a photo it is only a size to print at, but a scanner or a program that measures writes
// what a pixel spans, and the unit may be given elsewhere, as in an ImageJ description.
struct PixelDensity {
    double x = 72;
    double y = 72;
    int unit = 2;  // as stored: 1 none, 2 inch, 3 centimetre
};

// The density of a TIFF structure (without "Exif\0\0"), if it gives both resolutions.
std::optional<PixelDensity> exifResolution(std::span<const std::uint8_t> tiff);

// Multiplies the resolutions in place by the scale of a resize, so that a pixel still spans
// what it does, which keeps a measured density right. Whatever is malformed is left alone.
void scaleExifResolution(std::span<std::uint8_t> tiff, double scale);

// Empties the GPS directory in place, zeroing the values too, so that no trace of the position
// is left. The directory stays, with no entries. Whatever is malformed is left alone.
void removeExifLocation(std::span<std::uint8_t> tiff);

// Marks the pixels as sRGB in place where the EXIF says something of their colours, by its colour
// space and by the index cameras set to "R03" for Adobe RGB. Whatever is malformed is left alone.
void markExifSrgb(std::span<std::uint8_t> tiff);

// Turns "2024:05:01 12:30:00" into "2024-05-01 12:30:00". Cameras write blanks or zeros for
// an unset clock, and those and anything else malformed give an empty string.
std::string normalizeExifDate(std::string_view date);
bool validCaptureOffset(std::string_view offset);

// Removes what cameras pad text fields with: trailing NULs and spaces, control characters.
std::string cleanExifText(std::string_view text);

}  // namespace iv
