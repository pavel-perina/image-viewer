#pragma once

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace iv::test {

// The number of this process, which keeps apart the temporary folders of tests run in parallel.
inline int processId() {
#ifdef _WIN32
    return ::_getpid();
#else
    return static_cast<int>(::getpid());
#endif
}

}  // namespace iv::test
