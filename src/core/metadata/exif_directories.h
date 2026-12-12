#pragma once

#include "core/metadata/metadata_edit.h"

namespace iv {

// TIFF directories shared by embedded EXIF and standalone TIFF. Appended directories keep
// untouched values at their original offsets, including opaque MakerNotes.
class ExifDirectories {
public:
    explicit ExifDirectories(std::span<const std::uint8_t> bytes);

    Result<CaptureTime> capture(int page) const;
    // Whether the page has a GPS directory with a latitude and a longitude; some cameras
    // write one with only a version when they had no fix.
    bool located(int page) const;
    Result<bool> edit(std::vector<std::uint8_t>& bytes, const MetadataEdit& edit, int page, bool standalone) const;

private:
    struct Directory {
        std::size_t link;
        std::size_t offset;
        std::size_t count;
        std::size_t end;
    };

    Result<Directory> directory(std::size_t link, bool header = false) const;
    Result<Directory> pageDirectory(int page) const;
    std::size_t find(const Directory& dir, unsigned tag) const;
    // Where the last byte anything points to ends: the directories, their values and the
    // thumbnail. Some cameras pad the block to the size of a JPEG marker with bytes nothing
    // points to. Nothing when the structure is not understood throughout.
    std::optional<std::size_t> usedEnd() const;
    Result<std::span<const std::uint8_t>> value(std::size_t entry) const;
    std::uint64_t number(std::size_t at, unsigned width) const;
    void put(std::vector<std::uint8_t>& bytes, std::size_t at, unsigned width, std::uint64_t number) const;
    bool fits(std::uint64_t at, std::uint64_t length) const;

    std::span<const std::uint8_t> m_bytes;
    bool m_little = false;
    bool m_valid = false;
    unsigned m_pointerSize = 4;
    unsigned m_countSize = 2;
    unsigned m_entrySize = 12;
};

}  // namespace iv
