# Image Viewer

A fast image viewer and light editor for Linux and Windows, in the spirit of the old ACDSee and
FastStone Image Viewer: a folder of thumbnails, a large view one key away, and the everyday
edits a photo needs before it is sent or published.

![The browser: folder tree, thumbnails and preview](doc/images/main.webp)

> **Status:** usable every day on Linux and Windows, in active development.
> **[Download](https://github.com/pavel-perina/image-viewer/releases/latest)** the Windows
> installer or the Linux AppImage, or [build it](#building) from source. The AppImage adds no
> menu entry by itself; [adding one](doc/building-linux.md#adding-the-appimage-to-the-menu) takes
> a minute.

What it does well:

* **Big images stay fast.** They are decoded in tiles and levels, so a gigapixel TIFF pans and
  zooms like a phone photo.
* **Colour done properly.** The file's ICC profile and a display profile, 16-bit and
  floating-point images, and a 10-bit window where the driver offers one.
* **Sharp at every zoom,** with Magic Kernel Sharp resampling.
* **Edits that respect the photo.** Perspective corrected as if the camera had been turned,
  colours adjusted in Oklab, and JPEGs rotated or repacked as JPEG XL without loss.
* **Nothing changes behind your back.** Edits change nothing on disk until you save, and the
  program makes no network connections.

What it does not do, at least for now: organise a catalogue of photos, develop camera raw files (it
shows the JPEG the camera stored in them), or play videos.

## Why another viewer / simple editor

On Windows, ACDSee and later FastStone were the way to go through a folder of photos: quick
thumbnails, a full-size view that opens instantly, the arrow keys for the next picture, and a
crop or a resize without starting a full editor. On Linux I never found the same mix: there are
viewers with only basic editing; the closest to what I wanted is [Nomacs](https://nomacs.org).
Even FastStone has rather old-school colour adjustments.

So this started as that viewer for Linux, with the features I actually use, and a
place to try ideas. Some of them are, as far as I know, not found in other viewers: the
Straighten tool corrects perspective as if the camera had been turned, from lines drawn along
edges or found by itself, and JPEGs can be repacked as JPEG XL with a check that the original
comes back byte for byte.

**Why C++ and Qt?** They are what I know well; I last tried Rust years ago. Qt Quick gives a
GPU-drawn interface on Linux and Windows from one code base.

**Written with AI?** Much of the code is written with Claude Code. I decide what goes in, agree
on a design before anything larger than a fix, and try the result in daily use. The rules it
works by are in [CLAUDE.md](CLAUDE.md): every behaviour gets a test, and the sanitizers run
before a feature is merged.

**Why no GPL?** The code is MIT-licensed so that any part of it can be reused elsewhere, which
rules out GPL libraries, including a library's own dependencies.

## Features

### Browsing

* Thumbnails of a folder, cached on disk, with a folder tree, a path bar, favourite and recent
  folders, and back and forward through the folders visited.
* Copy, cut, paste, rename, move to the trash and drag and drop, also with other applications.
  An image on the clipboard pastes as a new file.
* A fuzzy filter (Ctrl+F or /) narrows the folder to the names that fit a few typed letters,
  fzf-style, and takes no room until it is asked for.
* A file chooser of its own for opening and saving, with the same places and filter.

![The filter narrowing a folder to the names that fit "d8", the matched letters underlined](doc/images/filter.webp)

### Viewing

* Large images open quickly: they are decoded in tiles and levels, so a pyramidal TIFF of
  gigapixels pans and zooms as smoothly as a phone photo.
* 16-bit and floating-point images, with auto contrast for data that does not fill its range.
* Colour management with the file's ICC profile and a display profile, and a 10-bit window
  where the driver offers one.
* Sharp resampling (Magic Kernel Sharp 2013).
* An info panel with the histogram, the file, the camera and lens, and the GPS position, which
  opens in a choice of maps.
* Before and after the edits, side by side with a line to drag, and the selected images compared
  the same way, a favourite against each of the others, to pick the best.
* A surround of black, middle gray or white to judge a picture on, with a margin and a soft shadow.
* A colour probe reads single pixels, as stored, as sRGB and as OKLCH; a click copies a value.

![The large view with the info panel: histogram, file, image and camera](doc/images/viewer.webp)

### Editing

Every edit can be undone and redone, and leaving an edited picture asks first.

* **Crop** to the pixel, free or at a fixed ratio, including that of each screen.
* **Resize** to an exact size, with presets for screens, long edges and percentages.
* **Straighten** levels a horizon and corrects converging verticals or a board photographed from
  the side. Lines are drawn along edges that should be vertical or horizontal, or found by
  Detect, and the result keeps the largest rectangle with no empty corners.
* **Adjust Colours:** white balance, exposure, tone in stops (highlights, midtones, shadows,
  whites, blacks, contrast) with a graph of the curve, clarity, haze removal, saturation and
  vibrance in the Oklab colour space, and colour tables from `.cube` files, previewed live on
  the GPU. Brightening rolls off into white instead of cutting the lights off.
* **Black and White:** colour filters or eight colours made lighter or darker, also by dragging on
  the picture, haze, exposure and tone, Clarity, and contrast of whole areas such as
  hills in fog.
* **Annotate** with lines, arrows, rectangles, ellipses, highlighter, pixelated boxes, text and
  numbered points, each movable and restyled until applied.
* **Frame** with up to three borders and a soft shadow.
* **Image Strip** puts several pictures side by side in one, for a web page or a manual.

![Straighten: lines along the edges of a board photographed from the side set the rotation and perspective](doc/images/straighten.webp)

![Adjust Colours, with before and after either side of a line that can be dragged](doc/images/adjust-20261204.webp)

![Annotate: text, a highlighter mark, a pixelated box, shapes and numbered points](doc/images/annotate.webp)

### Lossless JPEG

* Rotate and flip JPEGs without recompressing them.
* Repack a JPEG as JPEG XL, typically a fifth smaller, with a byte-for-byte check that the original JPEG
  can be restored from it.

### Capture time and location

Fixes the time photos were taken and adds where, for many files at once, without touching the
picture: JPEG, PNG, TIFF, WebP and JPEG XL. Each file shows its thumbnail and its time or place
before and after, and the files that could not be changed are reported and left selected. The
file as it was is kept beside it as `photo.jpg_original`, as exiftool does, unless turned off.

* **Set the zone, keep the camera's time:** the clock was right but its zone missing or wrong.
* **Convert to a zone, keep the moment:** the clock showed home time on a trip.
* **Fix drift:** the clock was off; add or take away seconds, the same for every photo.
* **Set the file's date to the time taken:** when copying or editing lost it. Photos can be sorted by
  the time taken in any case.
* **Add the location from GPX tracks:** each photo is placed on one or more recordings by its
  time, in the camera's zone and corrected by the seconds its clock was off. The track's
  shape beside the list shows whether the photos fall along the walk; a photo off the track
  says how far before or after it lies, which gives away a wrong zone. Photos with a
  position keep it unless told otherwise, and each new one opens in a choice of maps.
* **Remove the location, or all metadata,** before a photo is shared.

![Add Location from GPX: photos with their times and places beside the shape of the walk](doc/images/geotagging.webp)

### Saving

Save As writes JPEG, PNG, TIFF, WebP, AVIF or JPEG XL with options per format, keeping the camera
data (EXIF, XMP) and the colour profile; the GPS position can be left out. For sharing, colours can be
converted to sRGB and 16-bit pictures reduced to 8 bits.

**Batch Convert** writes copies of the selected photos by one set of rules: a long or short edge, a box
or percent, grayscale, a frame, the format, and names from parts such as the date and a counter.
Every new name is shown beforehand, clashes are marked, and no file is ever replaced.

## Formats

| Format | Read | Write | Notes |
| --- | :---: | :---: | --- |
| JPEG | ✓ | ✓ | Lossless rotate, flip and JPEG XL repacking |
| TIFF | ✓ | ✓ | Pyramids, multipage, BigTIFF, 16-bit and float |
| PNG | ✓ | ✓ | |
| WebP | ✓ | ✓ | |
| AVIF | ✓ | ✓ | |
| JPEG XL | ✓ | ✓ | |
| GIF | ✓ | | First frame of an animation |
| BMP | ✓ | | |
| TGA | ✓ | | |
| Netpbm (PBM, PGM, PPM, PAM, PFM) | ✓ | | |
| Camera raw: RW2, RWL, ARW, SR2, RAF, NEF, ORF, PEF, SRW, CR2, CR3, CRW, DNG, 3FR | ✓ | | The JPEG the camera stored in it, not the raw data |

WebP, AVIF and JPEG XL are optional when building; each library found adds its format.

## Keys

The essentials; the full list is in [doc/keyboard.md](doc/keyboard.md).

| Key | Action |
| --- | --- |
| Enter, double-click | Open the large view |
| Esc | Back to the browser |
| Right, Space / Left | Next / previous image |
| F / 1 | Fit to the window / 100% |
| F11 | Full screen |
| I | Info panel |
| Ctrl+F, / | Filter the folder by name |
| X, S, A, Shift+A, D | Crop, Straighten, Adjust Colours, Black and White, Annotate; once the open tool is applied or cancelled |
| B | Before and after |
| Ctrl+Z, Ctrl+Shift+Z | Undo, Redo |
| Ctrl+S, Ctrl+Shift+S | Save, Save As |
| Del | Move to the trash |

## Building

It needs a C++23 compiler, CMake 3.28+ and Qt 6.8+, with libjpeg-turbo, libtiff, libpng,
LittleCMS 2 and SQLite; libwebp, libavif and libjxl are optional.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
build/src/app/imageviewer [file-or-folder]
```

* **Linux:** the packages, the tests and the AppImage are in
  [doc/building-linux.md](doc/building-linux.md).
* **Windows:** Visual Studio with Conan, and the installer, in
  [doc/building-windows.md](doc/building-windows.md).
* **Development:** graphics backends, Qt styles, the shader tests and benchmarks are in
  [doc/development.md](doc/development.md). How it is built inside, and why, is in
  [doc/design](doc/design).

## Licence

MIT, see [LICENSE](LICENSE). The interface uses the [Inter](https://rsms.me/inter/) typeface,
under the SIL Open Font License, and icons from [Tabler Icons](https://tabler.io/icons), under
the MIT licence. Only libraries whose licences allow it are used; nothing is GPL.
