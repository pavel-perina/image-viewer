# Decisions

What holds for the whole program, and why. Read this before changing code; the rest only when
working on what it describes. Each file says how things are now and the reasons that still matter,
not how they came to be, which is in git.

| File | What |
| --- | --- |
| [visual-style.md](visual-style.md) | Colours, controls, selection, sizes, icons and text: for anything that is seen. |
| [interface.md](interface.md) | How dialogs, menus, Settings, the command palette and searched lists behave. |
| [tools.md](tools.md) | What tools on the image share: the overlay, the panel, taking turns. |
| [images.md](images.md) | Formats, levels and tiles, colour management, resampling, transparency. |
| [viewing.md](viewing.md) | The large view and the preview: zoom, histogram and details, comparing, the probe. |
| [browsing.md](browsing.md) | Folders, thumbnails, file operations, the file chooser, the clipboard. |
| [editing.md](editing.md) | The edit list, and each tool: crop, resize, straighten, annotations, frame, strip. |
| [adjust-colours.md](adjust-colours.md) | Adjust Colours: its stages and how they are computed. |
| [saving.md](saving.md) | Writers, Save and Save As, the lossless JPEG tools. |
| [batch-convert.md](batch-convert.md) | Copies of many pictures at once: names, collisions, the order of steps. Being built. |
| [metadata.md](metadata.md) | Changing times and locations without encoding again. |
| [packaging.md](packaging.md) | How a build is named, the AppImage and the Windows installer. |
| [performance-notes.md](performance-notes.md) | Measurements. |
| [plans.md](plans.md) | Thought through, not built. The short list is [todo.md](../todo.md). |

**Where a decision goes:** here only if it binds code all over the program; otherwise in the file of
its area. Change what it replaces rather than adding below it, so that no file says two things.

## Layers

* Core is pure C++23 without Qt: decoders, tiles, colour, edits, writers. `iv_core_tests` links no
  Qt, so a Qt include in core breaks the build. Rules worth a test are there or in the UI's C++;
  QML holds layout, bindings and short handlers.
* No header, of core or of the UI, includes a header of a codec or other outside library, so no
  class depends on libtiff or the like through another's private part. That is what pimpl is for
  here. Core's value types may appear in UI headers, and whether a class hides its own state is a
  preference.
* Folders are named by feature, with a feature's C++ and QML side by side, so that one folder
  holds what one change touches. Includes keep their path from `src`.
* One QML module per library, as modules that import each other easily become circular. QML files
  keep their type names in subfolders, and nothing loads QML by path. Qt's generated type
  registrations include each header by its name alone, so each library lists every folder holding
  a QML type as a private include folder.

## Linear light for averages, display values for what the eye judges

* Pixels are averaged in linear light, assuming the sRGB curve, and sharpened on display values.
  Anything new that mixes, scales or sharpens pixels follows the table and the reasons in
  [images.md](images.md#linear-light-when-and-when-not), or says there why not.

## Three tiers of reuse, kept by a list and a test

* The kit serves any Qt program, the reusable parts any image program, and the rest is this
  program. `src/README.md` says what each tier may use.
* Which files are kit or reusable is a list, `tests/source_tiers.txt`, and a test fails on a
  listed file that uses anything above its tier. The tier is not in the folder names, so a file
  becomes reusable by a line in the list, without a move. It is a check of the text: a type named
  only in a string can fool it, which is accepted for a check that needs no build of its own.
* The kit is also a library of its own that does not link `iv_ui`, and `tests/kit` links it alone,
  as another program would. It links all of `iv_core`; the tier test keeps it to `core/util`.
* The program's module re-exports the kit, so the program's QML imports `ImageViewer` alone. The
  kit's QML and the style import `ImageViewerKit`.
* Deployment tools scan all of `src` for QML imports, as the kit and the style import Qt modules
  the program's own QML does not.

## Preferences have one owner; remembered state stays local

* `Preferences` owns the typed preferences and their `QSettings` keys, one instance per process. An
  out-of-range value is refused when set, and read as the default without rewriting the file.
* Reusable parts read no preferences. The program feeds them at start and on every change
  (`bindToPreferences`: the colour target, the thumbnail cache's budget, the palette) or passes a
  property (hidden folders, through the browsing context).
* What a tool or dialog remembers (the last crop ratio, a window's size, folded sections, recent
  folders) is state, not a preference, and stays with its owner.
* Settings edits a draft of its own; what changes a choice elsewhere changes `Preferences`. A
  setting that is dropped is listed in `retired_settings`, which removes its saved value.
* `IV_OUTPUT_BITS` overrides the preference for output depth. The depth really given is a value of
  its own (`DisplayOutput`), never assumed from what was asked.

## Nothing assumes one view

* `BrowseContext` is one browsing context: folder, file list, current image, selection, history. A
  tab or panel is one context plus its views, so tabs, dual panels and batch tools can build on it.

## Threads

* Nothing blocks the UI thread: disk and decoding go through our own work queue rather than
  oneTBB, because visible-first priorities and cancelling what scrolled away are the central
  requirement. It takes 2/3 of the logical cores.
* Anything posting results to a QObject cancels its group and waits for it in the destructor.
* Reading a file whole goes through `DiskGate`: one file at a time per disk unless the disk is
  solid-state, so that ten workers do not seek between ten files. Decoding stays parallel. Opening
  an image goes before thumbnails waiting for the same disk, and a cancelled one stops waiting.
  * The disk is found per folder and cached: on Linux from `/proc/self/mountinfo` and the block
    device's `queue/rotational`, on Windows from the drive type and its seek penalty. Network and
    removable drives, and anything not recognised, count as spinning.
  * TIFF is not gated, as libtiff reads in parts while decoding and would hold the disk throughout.

## Caches and files

* Caches of decoded pictures are keyed by the file's time and size, so a changed file is never
  shown stale.
* Files are written to a temporary file, flushed to the disk and renamed over the target
  (`writeFileSafely`, or `QSaveFile` in the UI), so that a failure or a power cut leaves the old file
  or the new one, whole. The folder is not flushed: that decides only which of the two it is.
  Symbolic links are followed. An existing file is replaced only when asked.

## Errors

* Errors are strings. The one that has to be told apart, a refusal for size alone, is always
  `kTooLargeError`, and callers compare with it; one kind did not justify an error type through
  every decoder. The thumbnail provider remembers the ids it refused for size, as Qt's Image says
  only that it failed, and the cell says "File too big" rather than "Invalid image file".

## Libraries

* No GPL, also not as a dependency of a dependency. That rules out Exiv2, and Qt Charts and Qt
  Graphs, which have no LGPL option; EXIF has our own reader, and graphs are drawn by us. The
  program is MIT, with Qt linked dynamically for its LGPL.
* Small settled formats and GPX are read by our own code or Qt's, rather than by a new library.
* Conan's builds (Windows and the AppImage) use zlib-ng in place of zlib, for libpng, libtiff and
  our own code alike, in its mode with zlib's names. On 36 MB of made-up data like a filtered photo
  it unpacked in 150-170 ms against 240-280 and packed in about 1 s against 2.3. Everyday Linux
  builds use the system's zlib.
* libtiff may pull in another libjpeg (`libjpeg.so.8`) than the program links (`.62`). Their symbols
  are versioned, so both load into one process, and a test decodes with both. The linker's warning
  about it is harmless.

## Testing

* Every behaviour has a test, on made-up images and with a temporary home. UI tests run in the
  program's own style and font whatever the environment says, so that they see what people see.
* ThreadSanitizer with GCC 16 aborts on any `longjmp`. When running core tests under it, add
  `--gtest_filter=-Jpeg.ReportsErrorsForDamagedFiles`.
