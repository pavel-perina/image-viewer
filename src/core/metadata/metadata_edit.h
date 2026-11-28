#pragma once

#include "core/model/image_source.h"

#include <functional>

namespace iv {

struct CaptureTime {
    std::string dateTime;  // EXIF date, normalized to YYYY-MM-DD HH:MM:SS
    std::string offset;    // ±HH:MM, empty if unknown
    bool operator==(const CaptureTime&) const = default;
};

enum class MetadataOperation { CaptureTime, RemoveLocation, RemoveMetadata };

struct MetadataEdit {
    MetadataOperation operation;
    CaptureTime capture;
    // Used for XMP location removal. The core can remain independent of the XML library.
    std::function<Result<std::vector<std::uint8_t>>(std::span<const std::uint8_t>)> removeXmpLocation;
};

bool supportsMetadataEditing(const std::filesystem::path& path);
// A JPEG needs only its start, up to the first scan, which jpegMetadataLength() measures.
Result<CaptureTime> readCaptureTime(std::span<const std::uint8_t> image, int page = 0);
// How many bytes from the start of a JPEG hold its metadata: everything before the image
// data. 0 when the bytes given end before that; an error when they are not a JPEG.
Result<std::size_t> jpegMetadataLength(std::span<const std::uint8_t> head);
// Returns true when the byte buffer changed. A failed edit is never committed by the caller.
Result<bool> editMetadata(std::vector<std::uint8_t>& image, const MetadataEdit& edit, int page = 0);

}  // namespace iv
