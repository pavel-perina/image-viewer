cmake_minimum_required(VERSION 3.28)
project(ImageViewer VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    # Both come with every use of libjpeg and libpng, which report errors by longjmp, and neither
    # finds a fault: C4611 is given for any setjmp in C++, whatever is there to destroy, and C4324
    # for any struct holding a jmp_buf, which is aligned to 16 bytes.
    add_compile_options(/wd4611 /wd4324)
    # Release keeps its optimisation but writes a .pdb beside each program, for profilers and
    # crash dumps; the installer ships only the programs. /DEBUG alone would turn off removing
    # unused code and merging identical functions, so both are asked for again.
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo,Release>:ProgramDatabase>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

option(IV_BUILD_TESTS "Build the test suite" ON)
# For what is shipped: every format must be found, rather than left out quietly.
option(IV_REQUIRE_ALL_FORMATS "Fail if an optional image format's library is missing" OFF)

# Added before Qt is set up, so that core cannot pick up any Qt settings.
add_subdirectory(src/core)

# Measurements behind performance decisions, built only where Google Benchmark is installed.
# Before Qt, like core, as they use core alone.
find_package(benchmark QUIET)
if(benchmark_FOUND)
    add_subdirectory(benchmarks)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 ShaderTools Svg)
if(NOT WIN32)
    find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.8)
if(MSVC)
    # Given for Qt's own templates (C4702, unreachable code, found too late for the switches that
    # quiet outside headers) and for the C++ that Qt generates from QML (C4864). Core keeps both.
    add_compile_options(/wd4702 /wd4864)
endif()

add_subdirectory(src/kit)
add_subdirectory(src/ui)
add_subdirectory(src/ui/controls)
add_subdirectory(src/app)

if(IV_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
