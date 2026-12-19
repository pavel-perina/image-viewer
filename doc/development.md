# Development notes

For building, see [building-linux.md](building-linux.md) and
[building-windows.md](building-windows.md); for the design and its reasons, [design](design).

## Graphics backend

Qt picks the backend through its RHI. To choose one, or to see which backend and GPU are in use:

    QSG_RHI_BACKEND=opengl build/src/app/imageviewer image.jpg
    QSG_RHI_BACKEND=vulkan build/src/app/imageviewer image.jpg
    QT_FORCE_STDERR_LOGGING=1 QSG_INFO=1 build/src/app/imageviewer image.jpg

A window with 10 bits per channel, for smoother gradients, is asked for with `IV_OUTPUT_BITS=10`,
which also switches to OpenGL; About shows what the driver gave. `IV_NO_DITHER=1` turns off the
dithering of deep images, to compare (see `doc/manual-checks.md`).

`IV_LINEAR_PREVIEW=0` turns off the linear preview path, to compare
([adjustments-draft.md](design/adjustments-draft.md), build order 1): tiles in linear light,
unclipped, which the colour preview and sharp resampling encode once at the end: for pictures
of more than 8 bits always, for 8-bit ones while Adjust is open. Only the viewer's surface
encodes them, so tests that draw a bare `ImageView` of a deep picture look dark unless they turn it off.

Logging to stderr also matters when output is redirected, since Qt may otherwise send messages,
including QML errors, to the system journal.

`ctest` runs on the software renderer, where shaders do not exist. The test of the sharp resampling
shaders is skipped there, so run it by hand on a display:

    QT_QPA_PLATFORM=xcb QSG_RHI_BACKEND=opengl build/tests/iv_ui_tests --gtest_filter='ResampledView.*'

## Style

The controls use a style of their own (`src/ui/controls`, the QML module `ImageViewerStyle`),
which takes from Fusion what it does not redo. To see the application in one of Qt's styles, for
comparison, set it in the environment:

    QT_QUICK_CONTROLS_STYLE=Fusion build/src/app/imageviewer

    QT_QUICK_CONTROLS_STYLE=Universal QT_QUICK_CONTROLS_UNIVERSAL_THEME=Dark build/src/app/imageviewer
    QT_QUICK_CONTROLS_STYLE=Material QT_QUICK_CONTROLS_MATERIAL_THEME=Dark build/src/app/imageviewer
    QT_QUICK_CONTROLS_STYLE=FluentWinUI3 build/src/app/imageviewer

The layouts are made for the program's own sizes, so the others overflow in places.

The colours, for the controls too, are all set in `src/kit/look/Theme.qml`, so the system's
colour scheme does not change them.

The interface uses the Inter typeface, embedded in the executable, under the SIL Open Font License
(`assets/fonts/Inter-LICENSE.txt`).
The icons are from [Tabler Icons](https://tabler.io/icons), under the MIT licence
(`assets/icons/tabler/LICENSE`).

## Sanitizers

`CLAUDE.md` has the commands. CTest passes `tests/lsan.supp`, which leaves out what the system's
libraries keep until the end. For a test run by hand:

    LSAN_OPTIONS=suppressions=$PWD/tests/lsan.supp QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        build-asan/tests/iv_ui_tests --gtest_filter='Crop.*'

## Benchmarks

Google Benchmark is optional and adds `iv_benchmarks` (`benchmark-devel` on openSUSE; see
`doc/design/performance-notes.md`). Optionally with a real photo:

    IV_BENCHMARK_IMAGE=photo.jpg build/benchmarks/iv_benchmarks
