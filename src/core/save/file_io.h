#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#include "core/model/image_source.h"

namespace iv {

// A file open for reading that others may meanwhile rename, replace or delete, as on Linux: reading
// goes on from the file that was opened. On Windows the standard streams do not allow that, so a
// picture could not be saved while its thumbnail was being read. Every reader of pictures opens
// them through this.
class InputFile {
public:
    InputFile() = default;
    explicit InputFile(const std::filesystem::path& path) { open(path); }
    ~InputFile() { close(); }
    InputFile(const InputFile&) = delete;
    InputFile& operator=(const InputFile&) = delete;

    bool open(const std::filesystem::path& path);
    void close();
    bool isOpen() const;
    // How many bytes were read: fewer than asked for at the end of the file or on an error.
    std::size_t read(std::span<std::uint8_t> to);
    bool seek(std::uint64_t at);

#ifdef _WIN32
    void* handle() const { return m_handle; }  // a HANDLE, null when closed

private:
    void* m_handle = nullptr;
#else
private:
    std::ifstream m_stream;
#endif
};

Result<std::vector<std::uint8_t>> readFile(const std::filesystem::path& path);

// Writes a new file, or replaces one, through a temporary file in the same folder, so that the
// target is never left half written, not even by a power cut: the data is on the disk before the
// old file goes. Through a symbolic link, the file it leads to is replaced. A replaced file keeps
// its permissions. With replace off, fails if the target exists. On Windows another program may
// have the target open and forbid replacing it, so that is tried for up to a second.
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
