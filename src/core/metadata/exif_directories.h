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

    // The EXIF of the TIFF page whose directory is at `directory`, as a block of its own, the
    // way a JPEG holds it: the page's camera tags and orientation, and its EXIF and GPS
    // directories. Empty when the page has none, or the file is BigTIFF or not understood.
    // MakerNote is left out, as its own offsets may not survive the move.
    static std::vector<std::uint8_t> pageExif(std::span<const std::uint8_t> file, std::uint64_t directory);
    // Adds an EXIF block's camera tags, EXIF and GPS directories to the first page of a TIFF
    // file, of the same byte order, by appending them and a new first directory. Tags the page
    // has already stay as they are. MakerNote is left out, and so are the tags EXIF has for
    // JPEG alone (the pixel dimensions, the component order and the Interoperability index).
    static Result<void> addToTiff(std::vector<std::uint8_t>& file, std::span<const std::uint8_t> exif);

private:
    struct Directory {
        std::size_t link;
        std::size_t offset;
        std::size_t count;
        std::size_t end;
    };

    Result<Directory> directory(std::size_t link, bool header = false) const;
    Result<Directory> directoryAt(std::uint64_t offset, std::size_t link) const;
    // An entry copied to the end of `to`, a classic TIFF structure of the same byte order: its
    // twelve bytes, with an EXIF, GPS or Interoperability directory it points to copied too,
    // of the entries `keep` picks.
    Result<std::vector<std::uint8_t>> copyEntry(std::size_t entry, std::vector<std::uint8_t>& to, bool (*keep)(unsigned),
                                                int depth) const;
    // A directory's entries that `keep` picks, copied to the end of `to` with what they hold.
    Result<std::size_t> copyDirectory(const Directory& dir, std::vector<std::uint8_t>& to, bool (*keep)(unsigned),
                                      int depth) const;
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
