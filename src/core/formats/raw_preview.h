#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/model/image_source.h"

namespace iv {

// The finished JPEG a camera stores in its RAW file, which is shown in place of the RAW. Nothing is
// developed. doc/design/file-groups-draft.md says what is known of each format.
struct RawPreview {
    std::vector<std::uint8_t> jpeg;
    // A TIFF structure, for a JPEG without EXIF of its own: from a smaller one in the same file, or
    // the RAW's own tags. Empty when the JPEG has it, or nothing does.
    std::vector<std::uint8_t> exif;
    // What the RAW says, for when the EXIF used says nothing of it.
    std::optional<Orientation> orientation;
    std::string container;  // "RW2"
    Size fullSize;          // of the photo the camera would make from the RAW, as stored; or empty
};

// Whether the file is to be read by readRawPreview. Some formats tell themselves by their header; others look
// like any TIFF there, so for those the name decides.
bool hasRawPreview(std::span<const std::uint8_t> header, const std::filesystem::path& path);

// Finds the largest JPEG and reads only it and the tags, not the tens of megabytes of the RAW.
Result<RawPreview> readRawPreview(const std::filesystem::path& path);

// A JPEG source that says what it is a preview of.
Result<std::shared_ptr<ImageSource>> openRawPreview(RawPreview preview);

}  // namespace iv
