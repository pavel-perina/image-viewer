#include "core/save/file_io.h"

#include <format>
#include <fstream>
#include <new>
#include <random>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace iv {

namespace fs = std::filesystem;

namespace {

// Waits until a written file is on the disk and not only in the system's memory. False if that
// failed; a file system that cannot do it counts as done.
bool flushToDisk(const fs::path& path) {
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    const bool done = FlushFileBuffers(file) || GetLastError() == ERROR_INVALID_FUNCTION || GetLastError() == ERROR_NOT_SUPPORTED;
    CloseHandle(file);
#else
    const int file = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (file < 0) {
        return false;
    }
    const bool done = ::fsync(file) == 0 || errno == EINVAL || errno == ENOSYS || errno == ENOTSUP;
    ::close(file);
#endif
    return done;
}

}  // namespace

Result<std::vector<std::uint8_t>> readFile(const fs::path& path) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        return std::unexpected(ec.message());
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::unexpected("cannot open file");
    }
    try {
        std::vector<std::uint8_t> bytes(size);
        file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
        if (static_cast<std::uintmax_t>(file.gcount()) != size) {
            return std::unexpected("cannot read file");
        }
        return bytes;
    } catch (const std::bad_alloc&) {
        return std::unexpected("not enough memory to read file");
    }
}

fs::path originalPath(const fs::path& path) {
    auto kept = path;
    kept += "_original";
    return kept;
}

Result<void> keepOriginal(const fs::path& path) {
    const auto kept = originalPath(path);
    std::error_code ec;
    if (fs::exists(fs::symlink_status(kept, ec))) {
        return {};
    }
    // Of the file itself: a hard link to a symbolic link would lead to what is written next.
    const auto file = fs::canonical(path, ec);
    if (!ec) {
        fs::create_hard_link(file, kept, ec);
        if (!ec) {
            return {};
        }
    }
    fs::copy_file(path, kept, fs::copy_options::none, ec);
    if (ec) {
        const auto message = ec.message();
        fs::remove(kept, ec);
        return std::unexpected("cannot keep the original: " + message);
    }
    if (const auto time = fs::last_write_time(path, ec); !ec) {
        fs::last_write_time(kept, time, ec);
    }
    return {};
}

Result<void> writeFileSafely(const fs::path& path, std::span<const std::uint8_t> bytes, bool replace) {
    std::error_code ec;
    if (!replace && fs::exists(path, ec)) {
        return std::unexpected(path.filename().string() + " already exists");
    }
    // Through a symbolic link, the file it leads to is replaced and the link stays.
    fs::path target = path;
    if (fs::is_symlink(path, ec)) {
        target = fs::canonical(path, ec);
        if (ec) {
            return std::unexpected("cannot follow the link: " + ec.message());
        }
    }
    // A name of its own for each save, so that two at once do not write into one file. Hidden, and
    // not an image extension, so a folder view does not pick it up meanwhile.
    std::random_device random;
    const fs::path temporary = target.parent_path() / std::format(".{:08x}{:08x}.part", random(), random());
    const auto fail = [&temporary](const std::string& message) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return std::unexpected(message);
    };

    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) {
        return std::unexpected("cannot write to the folder");
    }
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    // On the disk before the rename: a power cut could otherwise leave the new name with no data
    // in it, and the old file gone.
    if (!file || !flushToDisk(temporary)) {
        return fail("cannot write the file, the disk may be full");
    }
    if (const auto status = fs::status(target, ec); fs::exists(status)) {
        // Checked again just before, which leaves only a tiny window for another program.
        if (!replace) {
            return fail(path.filename().string() + " already exists");
        }
        fs::permissions(temporary, status.permissions(), ec);
    }
    fs::rename(temporary, target, ec);
    if (ec) {
        return fail("cannot replace the file: " + ec.message());
    }
    return {};
}

}  // namespace iv
