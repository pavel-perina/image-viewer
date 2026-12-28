#include "core/save/file_io.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <fstream>
#include <new>
#include <random>
#include <thread>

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

#ifdef _WIN32
// Renames over a file even while it is open, if whoever has it open allows deletion, as Linux
// does: the old file lives on, nameless, until it is closed. The usual rename refuses that. False
// if it could not, as on FAT and many network shares, which do not know this way.
bool renameOverOpenFile(const fs::path& from, const fs::path& to) {
    const HANDLE file = CreateFileW(from.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    std::error_code ec;
    const std::wstring name = fs::absolute(to, ec).wstring();
    const std::size_t nameBytes = name.size() * sizeof(wchar_t);
    // The name follows the structure, which has room for its first character, here for the NUL.
    const std::size_t size = sizeof(FILE_RENAME_INFO) + nameBytes;
    std::vector<std::uint64_t> buffer(size / sizeof(std::uint64_t) + 1);  // aligned for the structure
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    info->FileNameLength = static_cast<DWORD>(nameBytes);
    std::memcpy(info->FileName, name.data(), nameBytes);
    const bool done = !ec && SetFileInformationByHandle(file, FileRenameInfoEx, info, static_cast<DWORD>(size));
    CloseHandle(file);
    return done;
}
#endif

// Gives the new file the old one's name. On Windows a virus scanner, an indexer or another viewer
// may have the old one open for a moment without letting it be replaced, so it is tried again for
// a while rather than failing the save.
void replaceFile(const fs::path& from, const fs::path& to, std::error_code& ec) {
#ifdef _WIN32
    const auto rename = [&] {
        ec.clear();
        if (!renameOverOpenFile(from, to)) {
            fs::rename(from, to, ec);
        }
    };
    rename();
    constexpr int kRetries = 20;
    constexpr std::chrono::milliseconds kRetryDelay{50};
    for (int i = 0; i < kRetries && (ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION); ++i) {
        std::this_thread::sleep_for(kRetryDelay);
        rename();
    }
#else
    fs::rename(from, to, ec);
#endif
}

}  // namespace

#ifdef _WIN32
bool InputFile::open(const fs::path& path) {
    close();
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    m_handle = file == INVALID_HANDLE_VALUE ? nullptr : file;
    return isOpen();
}

void InputFile::close() {
    if (m_handle) {
        CloseHandle(m_handle);
        m_handle = nullptr;
    }
}

bool InputFile::isOpen() const { return m_handle != nullptr; }

std::size_t InputFile::read(std::span<std::uint8_t> to) {
    std::size_t done = 0;
    while (done < to.size()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(to.size() - done, 1u << 30));
        DWORD got = 0;
        if (!ReadFile(m_handle, to.data() + done, chunk, &got, nullptr) || got == 0) {
            break;
        }
        done += got;
    }
    return done;
}

bool InputFile::seek(std::uint64_t at) {
    LARGE_INTEGER distance{};
    distance.QuadPart = static_cast<LONGLONG>(at);
    return SetFilePointerEx(m_handle, distance, nullptr, FILE_BEGIN) != 0;
}
#else
bool InputFile::open(const fs::path& path) {
    close();
    m_stream.open(path, std::ios::binary);
    return isOpen();
}

void InputFile::close() {
    m_stream.close();
    m_stream.clear();
}

bool InputFile::isOpen() const { return m_stream.is_open(); }

std::size_t InputFile::read(std::span<std::uint8_t> to) {
    m_stream.read(reinterpret_cast<char*>(to.data()), static_cast<std::streamsize>(to.size()));
    return static_cast<std::size_t>(m_stream.gcount());
}

bool InputFile::seek(std::uint64_t at) {
    m_stream.clear();
    m_stream.seekg(static_cast<std::streamoff>(at));
    return static_cast<bool>(m_stream);
}
#endif

Result<std::vector<std::uint8_t>> readFile(const fs::path& path) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        return std::unexpected(ec.message());
    }
    InputFile file(path);
    if (!file.isOpen()) {
        return std::unexpected("cannot open file");
    }
    try {
        std::vector<std::uint8_t> bytes(size);
        if (file.read(bytes) != size) {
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
    replaceFile(temporary, target, ec);
    if (ec) {
        return fail("cannot replace the file: " + ec.message());
    }
    return {};
}

}  // namespace iv
