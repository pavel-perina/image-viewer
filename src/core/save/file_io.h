#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "core/model/image_source.h"

namespace iv {

Result<std::vector<std::uint8_t>> readFile(const std::filesystem::path& path);

// Writes a new file, or replaces one, through a temporary file in the same folder, so that the
// target is never left half written, not even by a power cut: the data is on the disk before the
// old file goes. Through a symbolic link, the file it leads to is replaced. A replaced file keeps
// its permissions. With replace off, fails if the target exists.
Result<void> writeFileSafely(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, bool replace);

// Where keepOriginal() keeps a file: photo.jpg_original, the name exiftool uses, so that its
// -restore_original and -delete_original work on it too.
std::filesystem::path originalPath(const std::filesystem::path& path);
// Keeps a file as it is, beside it, before it is replaced in place by a rename, as the writers
// here and QSaveFile do. The first one kept stays, so it remains the file as it came. A hard
// link where the disk has them, which copies nothing; a copy with the same modification time
// where not, as on the FAT and exFAT of camera cards.
Result<void> keepOriginal(const std::filesystem::path& path);

}  // namespace iv
