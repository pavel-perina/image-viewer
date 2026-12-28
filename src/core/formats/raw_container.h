#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/metadata/exif.h"
#include "core/model/geometry.h"
#include "core/save/file_io.h"

// What the readers of the camera RAW formats share, for raw_preview alone.
namespace iv::raw {

using Bytes = std::vector<std::uint8_t>;

// Reads parts of a file. Everything is checked against its size, as the offsets are the file's word.
class RawFile {
public:
    explicit RawFile(const std::filesystem::path& path);

    bool isOpen() const { return m_file.isOpen(); }
    std::uint64_t size() const { return m_size; }

    // The bytes, or nothing if not all are there.
    Bytes read(std::uint64_t at, std::uint64_t length);

private:
    InputFile m_file;
    std::uint64_t m_size = 0;
};

// A number of 1 to 4 bytes, which the caller knows to be there.
std::uint32_t readNumber(const Bytes& bytes, std::size_t at, unsigned width, bool little);

struct EmbeddedJpeg {
    std::uint64_t at = 0;
    std::uint64_t length = 0;
    Size size;
    Bytes exif;  // the TIFF structure
};

// What the JPEG at the place is, from its markers up to the frame. Nothing unless it can be shown:
// a DNG stores the RAW itself as a lossless JPEG, which has frames of other kinds.
std::optional<EmbeddedJpeg> probeJpeg(RawFile& file, std::uint64_t at, std::uint64_t length);

// What a RAW file holds that matters here.
struct RawContents {
    std::vector<EmbeddedJpeg> jpegs;
    Size fullSize;  // of the photo, without the sensor's borders where that is known
    std::optional<Orientation> orientation;
    Bytes exif;  // the RAW's own tags, as a TIFF structure
};

// Puts together a TIFF structure of the tags of a RAW, wherever in the file they are.
class ExifBlock {
public:
    struct Entry {
        std::uint32_t tag = 0;
        std::uint32_t type = 0;
        std::uint32_t count = 0;
        Bytes value;
    };

    explicit ExifBlock(bool little);
    // The entries of a directory whose offsets count from `base`, with the EXIF and GPS directories
    // it points to. Left out: MakerNote, whose offsets would not hold, and what is too long for EXIF.
    std::vector<Entry> read(RawFile& file, std::uint64_t base, std::uint64_t at, int depth = 0);
    // Of a directory written before its parent, as the parent's entry.
    Entry link(std::uint32_t tag, std::vector<Entry> entries);
    Entry number(std::uint32_t tag, std::uint32_t type, std::uint32_t value) const;
    // The block with this as its first directory, holding only the tags that describe a photo.
    Bytes finish(std::vector<Entry> entries);

private:
    std::uint32_t write(std::vector<Entry> entries);

    bool m_little;
    Bytes m_out;
};

// A RAW built as a TIFF, which most are.
RawContents readTiffLike(RawFile& file, const Bytes& header);

// Canon's newer format, boxes as in MP4, and its older one.
RawContents readCr3(RawFile& file);
RawContents readCrw(RawFile& file, const Bytes& header);

}  // namespace iv::raw
