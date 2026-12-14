# Building on Windows

Conan is used on Windows and for the Linux AppImage (see `doc/building-linux.md`). Everyday Linux
builds use the system `-devel` packages (see `building-linux.md`) and never read `conanfile.txt`.

Last checked on 2026-11-29, from a clean Windows 11 Enterprise Evaluation in a virtual machine,
with Visual Studio 2026 and Qt 6.12.1.

## What you need

About 80 GB of disk for a virtual machine with Windows, or 60 GB free on a Windows 11 machine,
depending on what is installed already. Most of the time goes on installing: Windows about
20 minutes, Visual Studio 40, Qt 20, and building the libraries about 30 on a 4-core laptop.

* **[Visual Studio 2026 Community](https://visualstudio.microsoft.com/vs/community/)** with
  *Desktop development with C++*, and under *Individual components* **Git for Windows**: the build
  takes the commit shown in About from git. Its CMake and Ninja are the ones used; nothing else
  needs installing for them.
* **[Qt 6.12](https://www.qt.io/development/download-qt-installer-oss)**, from the Qt Online
  Installer, which needs a Qt account. Under *Qt for Development* > *Qt 6.12.1*:
  * **MSVC 2022 64-bit.** It works with Visual Studio 2026.
  * **Additional Libraries > Qt Shader Tools.** Not always ticked: `C:\Qt\6.12.1\msvc2022_64\bin\qsb.exe`
    must exist. Don't take Qt from Conan, whose Qt has none.
  * **Sources**, only for the installer, which ships Qt's licence texts from them.
  * Qt Creator, and CMake and Ninja under *Build Tools*, are ticked by default and not needed, as Visual Studio ships them.

  ![The components to tick in the Qt installer](images/build_windows_qt6.webp)

* **Python and Conan 2**, below.
* **[Inno Setup 6](https://jrsoftware.org/inno-setup/downloads#v6)**, only for the installer.

On 2026-11-29 the Qt installer twice stopped with an unknown error while fetching the list of packages; trying again got past it.

### Python and Conan

The [Python install manager](https://www.python.org/downloads/windows/) works too, but
[uv](https://docs.astral.sh/uv/) does it in a few commands, and brings its own Python. In
PowerShell:

    winget install astral-sh.uv --source winget
    uv tool install conan
    uv tool update-shell
    uv python install --default

* `uv tool update-shell` puts `%USERPROFILE%\.local\bin` on `PATH`, where `conan` is. Open a new
  window afterwards.
* `uv python install --default` puts a `python` command there too. Some libraries build with
  Meson (dav1d, for AVIF), which runs `python`; Conan's own Python is private to it, so without
  this the first build fails there.

Then let Conan find the compiler, and set the C++ standard to 23 in the profile it writes:

    conan profile detect
    edit %USERPROFILE%\.conan2\profiles\default

The profile used here (`compiler.version=195` is Visual Studio 2026):

    [settings]
    arch=x86_64
    build_type=Release
    compiler=msvc
    compiler.cppstd=23
    compiler.runtime=dynamic
    compiler.runtime_type=Release
    compiler.version=195
    os=Windows

Keep the standard in the profile and don't also pass `-s compiler.cppstd=...` on the command line:
the installer's script runs Conan with the profile alone, and a different standard there means
other packages, built again.

## Building

Run these in **cmd**, not PowerShell, because `conanbuild.bat` has to set the variables in the
shell that runs CMake. From the repository root:

    :: The libraries, built from source the first time; later runs take seconds.
    conan install . -of build/conan -pr default -pr ./installer/conan-zlib-ng -s build_type=Release -c tools.cmake.cmaketoolchain:generator=Ninja --build=missing

    :: Visual Studio's compiler, CMake and Ninja on PATH, once per cmd window.
    build\conan\conanbuild.bat

    :: The program.
    cmake -S . -B build\release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=%CD%/build/conan/conan_toolchain.cmake -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
    cmake --build build\release

The first `conan install` compiles every library from source, since Conan Center has no binaries
for this compiler and these options. Later runs reuse them from `%USERPROFILE%\.conan2`. The
libraries are linked statically, so only the Qt DLLs are needed at run time.

### Troubleshooting

* **"Cannot open include file" for standard headers** such as `<string>` or `<vector>` means
  `conanbuild.bat` wasn't run in this cmd window. It can't be run from PowerShell, as the
  variables it sets end with the cmd it runs in.
* **`cmake` or `ninja` not found:** the same; they come with `conanbuild.bat`.
* **The build of dav1d fails, or Meson says it can't find Python:** `uv python install --default`,
  then a new window. `where python` must show a real `python.exe`, not the Microsoft Store stub
  in `WindowsApps`; *Manage app execution aliases* in Windows Settings turns the stub off.

  ![Python's aliases turned off in Manage app execution aliases](images/windows_app_aliases.webp)

* **A download fails with 502, 503, or a timeout**, such as libtiff's from `download.osgeo.org`: that
  site is down. Run the same `conan install` later; what was built stays in the cache.
* **Always pass `-of build/conan`** (or another folder). Without it Conan writes its files into
  the repository root, and without the Ninja setting it writes them for the Visual Studio
  generator, which the steps here don't use.
* **The installer has the old version:** it is the one in `project()` of the top-level
  `CMakeLists.txt`, not the git tag. Pull, build, then make the installer.
* **Conan says CMakeConfigDeps needs `tools.cmake.cmakedeps:new`:** that Conan is too old for
  `conanfile.txt` (2.24 says so, 2.35 does not). `conan --version` and `where conan` show which
  one runs: update that one, with `uv tool upgrade conan` or `pip install -U conan`. Keep only
  one of them, as whichever comes first on `PATH` wins over the other.
* **After a Visual Studio update the compiler "is not able to compile a simple test program"**,
  as `link.exe` of the old version is gone: the Conan files and the build folder still name it.
  Run `conan install` again, then configure with `cmake --fresh`. If `conanbuild.bat` says
  `vswhere.exe` is not recognised, put `%ProgramFiles(x86)%\Microsoft Visual Studio\Installer` on
  `PATH` first.

### Debugging information

The Release build already writes a `.pdb` next to each program, which is enough for a profiler
(VTune, Windows Performance Analyzer) or a crash dump. The installer leaves them out and keeps
`imageviewer.pdb` in a `-symbols.tar.zst` beside the setup. For Qt's own function names, add
"Qt Debug Information Files" for this Qt version in Qt's Maintenance Tool.

### RelWithDebInfo

For stepping through the code in a debugger, where Release's inlining gets in the way, keep the
libraries as Release and make only this project RelWithDebInfo, with `&:`. Conan then reuses the
Release libraries without building anything:

    conan install . -of build/conan-relwithdebinfo -pr default -pr ./installer/conan-zlib-ng -s build_type=Release -s "&:build_type=RelWithDebInfo" -c tools.cmake.cmaketoolchain:generator=Ninja --build=missing
    build\conan-relwithdebinfo\conanbuild.bat
    cmake -S . -B build\relwithdebinfo -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_TOOLCHAIN_FILE=%CD%/build/conan-relwithdebinfo/conan_toolchain.cmake -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
    cmake --build build\relwithdebinfo

Configuring `build\release` with `-DCMAKE_BUILD_TYPE=RelWithDebInfo` doesn't work. The files Conan
wrote there describe the libraries for Release only, so CMake finds no libraries for
RelWithDebInfo, and the Visual C++ runtime isn't set for it either.

## Running

Each time `imageviewer.exe` is linked, a post-build step runs `windeployqt`, which copies the Qt
DLLs, plugins and QML modules into `build\release`. So the app starts from there without Qt on
`PATH`, by double-click too. Compiler runtime DLLs aren't copied, as Visual Studio installs them.

    build\release\imageviewer.exe

The tests also need Qt on `PATH`, for Qt Test:

    set PATH=C:\Qt\6.12.1\msvc2022_64\bin;%PATH%
    ctest --test-dir build\release -j 8 --timeout 120 --output-on-failure

The GPU shader tests are skipped under `ctest`, which uses the software renderer. They pass on
`d3d11`, `opengl` and `vulkan`. To run them by hand, opening real windows:

    set QSG_RHI_BACKEND=d3d11
    build\release\iv_ui_tests --gtest_filter=ResampledView.*:ColorPreview.*

## Making the installer

Needs [Inno Setup 6](https://jrsoftware.org/inno-setup/downloads#v6).
After building as above, from the repository root:

    powershell -ExecutionPolicy Bypass -File installer\build-installer.ps1

It writes `build\installer\ImageViewer-<version>-setup.exe`, about 24 MB. The version is the one
in the top-level `CMakeLists.txt`. Build first, as the script only packages what is already built.
For the licence texts it runs `conan install` with `--build=missing`, so a library version that
Conan has no prebuilt package of for this compiler is built rather than stopping it; rebuild the
app after that, so that it uses the same version.

Beside the setup it writes `ImageViewer-<version>-symbols.tar.zst`, the program with its `.pdb`,
which the installer leaves out, kept for reading crash dumps and profiles of that build: unpack it
with `tar -xf` and point the debugger or profiler at the folder. And
`ImageViewer-<version>-sbom.cdx.json`, the software bill of materials in CycloneDX 1.6: every
library shipped, with version and licence (`installer/write-sbom.ps1`).

The icon, of the executable, its windows and the installer, is `src/app/windows/imageviewer.ico`,
made from the AppImage's `installer/linux/imageviewer.svg` by
`uv run tools/make_windows_icon.py`, which fetches its packages itself. Both it and `imageviewer.rc` are committed, so only a changed
SVG needs the script.

The script runs `cmake --install` into `build\stage`, which is the exact content of the installer:
the app, a `windeployqt` copy of Qt without the plugins it doesn't need or the software OpenGL
renderer, the Visual C++ runtime DLLs, and the licence texts of the project, the Conan packages
and Qt (taken from Qt's `Src\LICENSES`, so the Qt sources must be installed). They go in a
`licenses` folder beside the executable, which Help > About opens with its Licence Texts button.

The installer is per-user, so it needs no admin rights. It installs to
`%LOCALAPPDATA%\Programs\Image Viewer`, adds a Start Menu shortcut and optionally a desktop one.
Unless its task is unticked, it offers the program for the types it reads, in Open with and in
Settings > Apps > Default apps, without taking any: the user chooses there. Uninstalling removes
those entries and nothing else. `AppId` in `installer/imageviewer.iss` must never change, as it's
how a new version finds the old one to upgrade.

A new format goes in the `Ext[]` list of `installer/imageviewer.iss` too;
`Formats.TheWindowsInstallerOffersWhatItReads` fails until it does.

Before distributing it: the LGPL's source-availability obligation still
has to be met (see the Qt licensing section), and Inno Setup asks commercial users to buy a licence.

## Project licence

The project is MIT licensed (`LICENSE`). Qt stays under the LGPL as separate DLLs, and the other
libraries are permissive.

## Messages you can ignore when configuring

* `Could NOT find WrapVulkanHeaders`. The Vulkan headers matter only to code that uses Qt's Vulkan
  classes, and this project has none. To silence it, install the Vulkan SDK from
  <https://vulkan.lunarg.com/>, open a new shell so `VULKAN_SDK` is set, and configure again.
  Direct3D 11 is Qt Quick's default on Windows, so the app doesn't need the SDK.
* `Could NOT find Qt6TaskTree`. An optional dependency of one of Qt's own QML plugins, which this
  project doesn't use.

## Dependencies

All come from Conan Center, pinned in `conanfile.txt`: libjpeg-turbo, libtiff, SQLite 3, Little
CMS 2, libpng, libwebp, libavif, libjxl, zlib-ng, GoogleTest, and pkgconf as a build tool.

* **No GPL libraries.** Don't add any, including as transitive dependencies of an optional feature.
  Exiv2 was ruled out for this reason. jbig-kit is GPL, so `conanfile.txt` turns it off in libtiff.
* **One libjpeg-turbo for everything.** libtiff and libyuv default to IJG libjpeg on Conan, so
  `conanfile.txt` points them at libjpeg-turbo.
* **zlib-ng instead of zlib**, mainly for faster PNG. libtiff and libpng ask for zlib, and only a
  profile can replace it for them, so every `conan install` also takes `installer/conan-zlib-ng`.
  Its version must be the one in `conanfile.txt`.
* **AVIF needs an encoder**, because Save As writes AVIF. The Conan recipe uses libaom for encoding
  and dav1d for decoding. `conanfile.txt` turns on libaom's assembly.
* Google Benchmark is optional and not in `conanfile.txt`. Without it `iv_benchmarks` isn't built.
* lcms2, WebP, AVIF and JPEG XL are found through `pkg_check_modules`, as on Linux. On Windows the
  `.pc` files come from Conan's `PkgConfigDeps`, so the CMake files need no Windows branch.

## Test status

On 2026-12-14: 991 tests, of which 5 failed: two folder tree tests and the last three below.
`MessageBox` and `Compare` failed on 2026-11-08 and passed this time. Which folder tree tests
fail changes from run to run. The causes are not known yet.

| Tests | What happens |
| --- | --- |
| `MessageBox.TakesTheHeightOfAllItsText` | The box doesn't grow to fit several lines of text in time. |
| `Compare.TwoFilesZoomAndScrollTogether` | A simulated mouse drag doesn't scroll the image. |
| `BrowserPage.Tree*`, `BrowserPage.DoubleClickingAFolder*` | Rows aren't found in time. The tree shows the real path to the temporary folder, and many folders beside it may push rows out of view. An empty `TEMP` fixed only some of these. |
| `Annotate.TextTakesATypefaceAndBold` | The text's typeface comes back empty instead of Inter Variable. |
| `ColorTableList.ListsTheTablesOfAFolderAndItsSubfoldersByName` | A folder named `.hidden` is listed: on Windows a leading dot doesn't hide it. |
| `Kit.ItsControlsLoadAndDrawWithoutTheProgram` | The kit's controls give QML warnings. |

On Windows the tests can't confirm that a file reached the Recycle Bin, as it renames what it
receives, and those tests send small files to the real Recycle Bin. Tests that need a libtiff codec
skip themselves if it's missing.

## Compiler warnings

MSVC gives 41 distinct warnings at `/W4`, none of which stop the build. Most are harmless name
hiding (C4458) and padding (C4324). The one to review is C4611, in the JPEG and PNG code: `setjmp`
combined with C++ objects that have destructors, since a `longjmp` over those is non-portable.

## Parts never run on Windows

Expect bugs here first. The test failures above already touch several of them.

* Paths with drive letters and UNC paths: the path bar, the file chooser, typed paths.
* The file chooser's places (`FolderLists::places`), which name drives "Name (C:)".
* The thumbnail cache location and the settings (QSettings).
* Telling SSDs from spinning disks for the disk gate
  (`src/core/background/disk_gate.cpp`): the Windows part has not even been compiled yet. A
  wrong answer only costs speed: an SSD taken for a spinning disk reads one file at a time.
* High-DPI scaling with fractional factors.

## Qt licensing for a commercial release

This is not legal advice. Have it checked before a commercial release.

* Using Qt under LGPLv3 in a closed-source commercial application is allowed, and nothing
  requires building Qt from source. The official prebuilt binaries are the same LGPL libraries.
  The obligations are, roughly:
  * link Qt dynamically (DLLs, as `windeployqt` ships it) so users can replace it;
  * ship the LGPL and GPL licence texts and say that Qt is used;
  * make the Qt source available, including any changes you make to Qt;
  * don't forbid, by licence or technical means, replacing the Qt libraries.

  Static linking or modifying Qt makes this harder. Either one is a reason to consider the
  commercial licence.
* Check the licence of each module used, as not every Qt module is LGPL (some are GPL-only).
  Core, Gui, Qml, Quick, QuickControls2 and Svg (which draws the icons) are LGPL. Svg is one of
  Qt's essential modules, installed with Qt by default. **Shader Tools** is used only at build
  time, by `qt_add_shaders`/`qsb`, to compile the shaders. The app doesn't link it or ship it, but
  confirm its licence on its documentation page anyway. Qt Test is used only by the tests.
* The Qt Online Installer asks open-source users to accept its terms. The LGPL obligations above
  apply either way.
* The other dependencies are permissive (BSD, MIT, IJG, libpng, public domain). Ship their licence
  texts with the app. AV1 (aom, dav1d) also comes with the Alliance for Open Media patent licence,
  which is royalty-free.
