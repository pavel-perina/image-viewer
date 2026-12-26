#include "core/util/memory_limits.h"

#include <atomic>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace iv {

namespace {

constexpr std::uint64_t kGiB = 1024ull * 1024 * 1024;

// 0 if the system does not tell.
std::uint64_t physicalMemory() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullTotalPhys : 0;
#else
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGESIZE);
    return pages > 0 && pageSize > 0 ? static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(pageSize) : 0;
#endif
}

struct Current {
    std::atomic<std::uint64_t> decoded;
    std::atomic<std::uint64_t> overviews;

    explicit Current(MemoryLimits limits) : decoded(limits.decoded), overviews(limits.overviews) {}
};

Current& current() {
    static Current limits(memoryLimitsFor(physicalMemory()));
    return limits;
}

}  // namespace

MemoryLimits memoryLimitsFor(std::uint64_t physicalBytes) {
    if (physicalBytes == 0) {
        return {8 * kGiB, 2 * kGiB};
    }
    const std::uint64_t eighth = physicalBytes / 8;
    return {3 * eighth, eighth};
}

MemoryLimits memoryLimits() { return {current().decoded.load(), current().overviews.load()}; }

void setMemoryLimits(MemoryLimits limits) {
    current().decoded.store(limits.decoded);
    current().overviews.store(limits.overviews);
}

}  // namespace iv
