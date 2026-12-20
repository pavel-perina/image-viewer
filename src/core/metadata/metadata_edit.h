#pragma once

#include "core/model/image_source.h"

#include <functional>
#include <optional>

namespace iv {

struct CaptureTime {
    std::string dateTime;  // EXIF date, normalized to YYYY-MM-DD HH:MM:SS
    std::string offset;    // ±HH:MM, empty if unknown
    bool operator==(const CaptureTime&) const = default;
};

enum class MetadataOperation { CaptureTime, RemoveLocation, RemoveMetadata, SetLocation };

// Where a photo was taken, in degrees with south and west negative.
struct GpsPosition {
    double latitude = 0;
    double longitude = 0;
    std::optional<double> altitude;  // metres above sea level, negative below
    bool operator==(const GpsPosition&) const = default;
};

struct MetadataEdit {
    MetadataOperation operation;
    CaptureTime capture;
    // Used for XMP location removal. The core can remain independent of the XML library.
    std::function<Result<std::vector<std::uint8_t>>(std::span<const std::uint8_t>)> removeXmpLocation;
    // For SetLocation, which replaces any position the file had, in EXIF and in XMP.
    GpsPosition location{};
};

bool supportsMetadataEditing(const std::filesystem::path& path);
// A JPEG needs only its start, up to the first scan, which jpegMetadataLength() measures.
Result<CaptureTime> readCaptureTime(std::span<const std::uint8_t> image, int page = 0);
// Whether the page's EXIF holds a position, read from as little as readCaptureTime().
Result<bool> readLocated(std::span<const std::uint8_t> image, int page = 0);
// How many bytes from the start of a JPEG hold its metadata: everything before the image
// data. 0 when the bytes given end before that; an error when they are not a JPEG.
Result<std::size_t> jpegMetadataLength(std::span<const std::uint8_t> head);
// The start of a JPEG file, up to its image data, which holds its metadata; nothing for a file of
// another format, whose metadata may come anywhere.
Result<std::optional<std::vector<std::uint8_t>>> readJpegHead(const std::filesystem::path& path);
// Returns true when the byte buffer changed. A failed edit is never committed by the caller.
Result<bool> editMetadata(std::vector<std::uint8_t>& image, const MetadataEdit& edit, int page = 0);

}  // namespace iv
