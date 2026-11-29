# Building on Linux

## With the system's libraries

Day-to-day builds use the distribution's `-devel` packages. It needs a C++23 compiler, CMake
3.28+, Qt 6.8+ (Quick, QuickControls2, ShaderTools, Svg, D-Bus), libjpeg-turbo, libtiff, libpng,
SQLite, LittleCMS 2 and, for the tests, GoogleTest. libwebp, libavif and libjxl are optional,
and each adds its format.

Open With uses the host's XDG Desktop Portal and its AppChooser backend. The integration test
uses a private bus and is available when CMake finds `dbus-run-session`.

openSUSE:

    sudo zypper in qt6-base-devel qt6-declarative-devel qt6-shadertools-devel qt6-svg-devel libjpeg62-devel libtiff-devel liblcms2-devel sqlite3-devel libpng16-devel libwebp-devel libavif-devel libjxl-devel gtest

Build, test and run:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build
    ctest --test-dir build
    build/src/app/imageviewer [file-or-folder]

## The AppImage

The AppImage is built differently, in a container, so that it runs on other distributions and
ships only libraries whose licences allow it.

    installer/build-appimage.sh            # Podman; ENGINE=docker for Docker

The AppImage lands in `dist/ImageViewer-<version>-x86_64.AppImage`. The first run builds the
container image and the libraries from source; later runs rebuild only the program.

### What the container holds

`installer/linux/Containerfile`:

| What | Version | Why |
| --- | --- | --- |
| AlmaLinux 9 | glibc 2.34 | Qt 6.12's official binaries need glibc 2.34, so this adds no floor of its own. The AppImage runs on Fedora 35+, openSUSE Leap 16 and Tumbleweed, Ubuntu 22.04+, Debian 12+. |
| gcc-toolset-14 | GCC 14 | C++23. The toolset links what the newer library adds into the program, so it needs only the system's libstdc++ (`GLIBCXX_3.4.29`). `std::stacktrace` is not available, as the toolset has no `libstdc++exp`. |
| Qt | 6.12.1 | Official binaries via `aqtinstall`, with Shader Tools and Wayland, and the qtbase sources' licence texts. Not built from source. |
| Conan | 2.34.0 | The libraries, from the same `conanfile.txt` as Windows, with `installer/linux/conan-profile`. jbig-kit (GPL) stays off. |
| uv | 0.13.9 | Installs aqtinstall, Conan, CMake and Ninja at fixed versions, each in its own environment. |
| linuxdeploy and its Qt plugin | continuous | Gather the libraries, Qt's plugins and QML modules, and make the AppImage. |

Two named volumes keep the Conan cache (`imageviewer-conan`) and the build tree
(`imageviewer-build`) between runs. About 6 to 8 GB in all.

### What the script does

1. Builds the libraries with Conan, then the program with every format required
   (`-DIV_REQUIRE_ALL_FORMATS=ON`), without tests.
2. Installs into an AppDir: the program, `imageviewer.desktop` and the icon (a placeholder).
3. Copies the licence texts to `usr/share/imageviewer/licenses`, where the About box finds them:
   ours, Inter's, Tabler's, Qt's and each Conan package's.
4. Runs linuxdeploy with the Qt plugin. Qt chooses Wayland or X11 when it starts
   (`QT_QPA_PLATFORM=xcb` or `wayland` forces one), so both go in. linuxdeploy brings xcb and
   Wayland's platform plugin, but not Wayland's graphics integrations (without `wayland-egl` no
   window opens), shell integrations or title bars (which GNOME leaves to the program); the
   script copies those from Qt, has linuxdeploy gather their libraries, and fails if any is
   missing.
5. Checks every bundled library's licence (`installer/linux/check_licences.py`) and fails on
   anything GPL; the LGPL and the GCC runtime's exception are fine.
6. Makes the AppImage.

### Why not the system's libraries

The distributions build their libraries with options of their own. openSUSE's libtiff links
jbig-kit and its Qt Network links libproxy, both GPL, which an AppImage would bundle. Conan builds
the same versions with the same options as on Windows, where the licences were already checked.

## Adding the AppImage to the menu

An AppImage adds nothing to the system, so it has no menu entry or file associations until it is
given one. Once per machine, with the AppImage kept in `~/AppImages`:

    cd ~/AppImages
    ln -sf ImageViewer-<version>-x86_64.AppImage ImageViewer.AppImage

Then copy [`installer/linux/imageviewer.desktop`](../installer/linux/imageviewer.desktop) to
`~/.local/share/applications/imageviewer.desktop`, with its `Exec` line changed and a `TryExec`
line added:

    TryExec=/home/<you>/AppImages/ImageViewer.AppImage
    Exec=/home/<you>/AppImages/ImageViewer.AppImage %F

and [`installer/linux/imageviewer.svg`](../installer/linux/imageviewer.svg) to
`~/.local/share/icons/hicolor/scalable/apps/imageviewer.svg`.

* **The link** has a fixed name, so an update is a new download and the link pointed at it; the
  entry and the file associations go on working.
* **`TryExec`** hides the entry when its file is gone, so a deleted AppImage leaves no broken
  launcher, and associations fall back to another program.
* **The name `imageviewer.desktop`** matters: the program reports itself as `imageviewer` only
  when an entry of that name is installed, which is how Wayland shows its icon and groups its
  windows.
