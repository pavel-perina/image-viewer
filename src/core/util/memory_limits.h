#pragma once

#include <cstdint>

namespace iv {

// How much memory one picture may take, by how much the machine has. Physical memory rather
// than what is free now, so that a file which opens today opens tomorrow too.
struct MemoryLimits {
    std::uint64_t decoded = 0;    // bytes of pixels decoded at once
    std::uint64_t overviews = 0;  // bytes of the reduced sizes generated from them
    bool operator==(const MemoryLimits&) const = default;
};

// Half of the memory: 3/8 for the pixels and 1/8 for the reduced sizes. The other half is for
// the next picture, a second copy while editing, and other programs. Fixed limits for 0, which
// stands for memory that is not known.
MemoryLimits memoryLimitsFor(std::uint64_t physicalBytes);

// Those of this machine, asked for once. Safe from any thread.
MemoryLimits memoryLimits();

// Replaces them, so that a test can reach them with small pictures.
void setMemoryLimits(MemoryLimits limits);

}  // namespace iv
