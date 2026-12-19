# Builds and packages

How a build is named and what is shipped.

## The build is named by its commit

The About dialog shows `git describe --tags --dirty --always` and the time of the build, as in "v0.4.0-6-gdd77fb9, built 2026-12-08 16:00 UTC".

* Releases are tagged, but a number alone would not do between them: the commit says exactly which
  source a bug report is about, and `-dirty` says when it is not quite that.
* `cmake/build_info.cmake` writes the header at every build, not at configure time, or it would
  go stale after the first commit. The file is rewritten only when its text changes, so a
  rebuild within one minute recompiles nothing; only `main.cpp` includes it.
* Without git, as in an unpacked archive, it says "unknown".
* The version in `CMakeLists.txt` names the packages' files.

## Qt's styles

* FluentWinUI3, Imagine, Material and Universal are left out of both packages, as the program always
  uses its own. Fusion stays, which it falls back to, and Basic, which Fusion does. Qt's tools copy
  them all, since `QtQuick.Controls` names them, so they are removed after. The AppImage's script
  fails if a library left still needs one.

## Linux

* Linux is shipped as an AppImage built in an AlmaLinux 9 container (`installer/build-appimage.sh`,
  `doc/building-linux.md`). Qt 6.12's own binaries need glibc 2.34, AlmaLinux 9's, so the base
  sets no floor beyond Qt's; gcc-toolset-14 gives C++23 while needing only the system's
  libstdc++, at the cost of `std::stacktrace`. Qt is taken from its official binaries rather than
  built, and the other libraries from Conan with the Windows options, because distributions build
  theirs with GPL parts (openSUSE's libtiff links jbig-kit, its Qt Network libproxy). A check
  fails the build if any bundled library is GPL. Every optional format is required there.
* Build the AppImage before tagging a release. It is the only build that uses GCC 14, so code that
  everyday compilers accept can fail there: 0.5.0 was tagged and then did not compile, over a
  lambda with an explicit `this` that used members of its class, which made 0.5.1 necessary.
* On Linux the program sets its window icon itself (`AppInfo::programIcon`), drawn from the same
  `installer/linux/imageviewer.svg` the installers use, and names its desktop entry
  (`imageviewer`). Without that, a Linux window shows a generic icon unless the desktop finds an
  installed entry, which an AppImage does not have until it is added to the menu. It draws the
  sizes itself rather than relying on Qt's SVG icon plugin, which a package may leave out. On
  Windows the window takes the icon of the program file, made from the same picture.

## Windows

* Windows takes the AppImage's SVG icon, so both show the same one. `tools/make_windows_icon.py`
  draws every size from the SVG (Skia; Pillow packs the `.ico`), as scaled down from 256 px the
  small ones blur. The `.ico` and `.rc` are committed, so a build needs no Python. The resource
  is `IDI_ICON1`, the name Qt looks for, so the windows take the executable's icon.
* The Windows installer offers the program for its types and takes none. Since Windows 8 a
  program cannot make itself the default, and should not try: it registers a type
  (`ImageViewer.Image`), adds it to each extension's `OpenWithProgids`, and lists its
  capabilities under `RegisteredApplications`, so it shows in Open with and in Default apps,
  where the user picks it for all its types at once. Per user, like the install, behind a task
  that is ticked by default. `Software\ImageViewer` also holds the settings, so uninstalling
  removes only its `Capabilities`. The extensions are listed in the script, as Inno cannot ask
  the program, and a core test compares them with `supportedExtensions()`.
* The Windows Release build writes a `.pdb` for each program (`/Zi`, linked with `/DEBUG`), so
  that a profiler or a crash dump of the very build that is shipped shows function names. The
  code is the same: `/OPT:REF /OPT:ICF`, which `/DEBUG` would otherwise turn off, are asked for
  again, and the program file grows only by the line naming its `.pdb`. The installer ships the
  programs alone (its script fails if a `.pdb` is staged) and packs `imageviewer.pdb` with
  `imageviewer.exe` into `ImageViewer-<version>-symbols.tar.zst` beside the setup: a debugger
  needs the exact program too, which is awkward to get back out of a setup. zstd through the
  `tar` that comes with Windows 10, so nothing is installed for it. Qt's own symbols come from
  the "Qt Debug Information Files" component.
* The Windows installer comes with a software bill of materials, CycloneDX 1.6 JSON, written by
  `installer/write-sbom.ps1` from the same Conan graph the licence texts are collected from, so
  it always matches the build. It lists the libraries built for the program, not Conan's build
  tools nor what only the tests use, with SPDX licences, `pkg:conan` purls and their direct
  dependencies. Conan does not know of Qt, the font, the icons and the Visual C++ runtime, so the
  script adds them, Qt with each of its DLLs that is shipped and a CPE for vulnerability scanners.
  A recipe lists the licences of its whole package, so a few are corrected to what is linked:
  xz's GPL covers its programs, liblzma is 0BSD. Written in PowerShell from the graph rather than
  with Conan's own `cyclonedx_1_6()`, which runs only inside Conan, as Conan may be installed
  with `uv tool`, where no other Python can import it.
* Opening several files from Explorer starts one window for each, as each gets its own process.
  Handing them to a window already open would need a single instance, left for later.
