# Image Viewer

An image viewer and basic editor in the spirit of old ACDSee and FastStone Image Viewer, but
multiplatform and fast. Qt 6.8+ (QML), C++23, Linux and Windows.

## Where things are

| Path | What |
| --- | --- |
| `src/core` | Library `iv_core`. Pure C++23, **no Qt**. Decoders, tiles, colour, edits, writers. |
| `src/kit` | Library `iv_kit`, QML module `ImageViewerKit`: controls, `Theme`, icons, for any Qt program. |
| `src/ui` | Library `iv_ui`, QML module `ImageViewer`: the program, C++ and QML side by side by feature. |
| `src/ui/controls` | QML module `ImageViewerStyle`: the controls' own look (buttons, check boxes, fields, menus, tool bars), falling back to Fusion for the rest. |
| `src/app` | Only `main()` and the Windows install rules. |
| `assets` | What is not code: `fonts`, `shaders` (resampling `mks_*`, the colour preview), `icons`. |
| `tests` | GoogleTest. `core` (`iv_core_tests`, no Qt), `ui` (`iv_ui_tests`, offscreen QML), `kit` (`iv_kit_tests`, the kit alone), `support` (helpers both share); `source_tiers.txt`. |
| `doc/design` | `decisions.md`: what holds for the whole program, and a list of the other files, one per area, to read only when working on it. `visual-style.md` before changing anything seen. |
| `doc/todo.md` | Everything open, one line each; `doc/design/plans.md` has the longer plans. |
| `doc` | `building-windows.md`, `building-linux.md` (native and the AppImage), `development.md` (backends, styles, benchmarks), `keyboard.md` (every key), `manual-checks.md`, `known-bugs.md`. |
| `installer` | Windows: Inno Setup script and the PowerShell that stages it. Linux: `build-appimage.sh` and `linux/` (Containerfile, Conan profile, licence check). |
| `tools` | Scripts that make test images for the checks by hand. |

**`src/README.md` is the map of the source**: every feature folder and what its files do, and
the tiers of what may be reused (kit, reusable, app), kept by `tests/source_tiers.txt` and its
test. Read it before looking for a class, and update it when adding or moving a file. A new
kit or reusable file goes in `source_tiers.txt` too.

## Build and test

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build
    ctest --test-dir build -j8

* While working, run only the tests of the area changed, with `--gtest_filter`. Run the whole
  suite once at the end. Run sanitizers before committing substantial changes or merging
  to `main`, or when investigating a specific memory/lifetime concern, in a build folder of
  their own; not for routine UI iterations:

      cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
          -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
      cmake --build build-asan && ctest --test-dir build-asan -j8
* UI tests must run offscreen, or they open windows on the desktop:

      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
          build/tests/iv_ui_tests --gtest_filter='Crop.*'

* The tests use the program's own style, whatever `QT_QUICK_CONTROLS_STYLE` says, and its own
  font (Inter, bundled) at 10 points, whatever the platform gives.
* The software renderer skips the GPU shader tests. Run those under Xvfb with OpenGL.
* Tests use made-up images and a temporary home folder. Never read the user's pictures, cache
  or settings.

## Rules for code

1. **Core has no Qt.** `iv_core_tests` links none, so a Qt include in core breaks the build.
2. **Look before adding.** Before a new class, QML component or helper, search for one that
   does the job or nearly does. Extend it, or say why not. On the second copy of anything,
   extract the shared part before going on.
3. **Logic in C++, not QML.** QML holds layout, bindings and short handlers. Anything with a
   rule worth a test goes in C++.
4. **QML uses the shared controls and `Theme`.** No colours or fonts written into a page, nor
   sizes that pages share: text sizes, panel widths, margins and spacing come from `Theme`. A
   number that lays out one page alone may stay in it. A dialog is an `AppDialog`, a menu an
   `AppMenu`.
5. **Tools on the image derive from `ImageOverlay`** (`src/ui/tools/image_overlay.h`), which owns
   the view binding, the coordinates, panning and click against drag, and draws the common
   lines and grips. A tool adds its own model and painting. Colours come from `Theme` through
   `OverlayStyle`, never written into the C++.
6. **Headers keep libraries to themselves.** No header of core or UI includes a header of a
   codec or other outside library, so nothing depends on libtiff or the like by way of
   another class's private part: such members go behind pimpl. Core's own value types
   (points, rectangles, shapes) may appear in UI headers. A class with much state of its own
   hides it behind pimpl too, but that is a preference, not a rule.
7. **Nothing blocks the UI thread.** Disk and decoding go through the work queue. An object
   that receives results cancels its group and waits in its destructor.
8. **Nothing assumes one view.** A `BrowseContext` is one tab or panel.
9. **Caches of decoded images are keyed by the file's time and size**, so a changed file is
   never shown stale.
10. **Every behaviour gets a test**, named for what the program promises.
11. **A decision goes in `doc/design`**, with the reason, in the same change: in `decisions.md` if it
    binds the whole program, else in the file of its area. Replace what no longer holds instead
    of adding below it.
12. **Briefly document tests**, for example explain motivation why it exists, what are
    inputs and outputs and what is source of truth, if applicable
13. **Prefer `return`, `break` and `continue` on a line of their own**, not after an `if` on the
    same line. Fine on one line: a `case` that only returns a value, and short lambdas. Don't
    reformat existing code for this.

## Rules for libraries

* No GPL libraries, including as a dependency of a dependency.
* From other viewers and editors, take behaviour only, never code.
* A new library needs asking first. On Windows it goes in `conanfile.txt`; Linux uses the
  system's packages.

## How to work

* Design before code for anything larger than a fix: say what will be added and where it fits,
  and wait for agreement.
* Small changes, one topic each, that can be read in one sitting.
* Small changes and bug fixes are committed on `main`. Only a feature of several commits gets
  a branch, from `main`: it is merged with a merge commit (`--no-ff`), named for what it
  brings, and deleted at once, so that branches do not pile up.
* Commit only when asked, one topic per commit, files named one by one. Never push or merge
  unasked.
* Say before opening a window on the real desktop.

