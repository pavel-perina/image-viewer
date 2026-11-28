# Missing features: discussion and handoff, 2026-11-28

The program is a fast folder-based image viewer and light editor. Its editing tools are
more complete than some everyday browsing and file-processing workflows. The candidates
below are an assessment, not an approved implementation plan. Only Software and Light
source have been implemented in this discussion.

## Scope

* RAW decoding and video playback are out of scope: the user explicitly wants to avoid
  expanding the program in those directions.
* Copying a mixed SD-card folder should still be possible without decoding everything
  it contains. An explicit **Copy entire folder** could include unsupported files while
  the viewer continues to preview supported images only. Recursive copying is not yet
  implemented; a complete camera-import workflow would be a separate, larger proposal.
* Slideshow is optional. There is no usage evidence from this discussion that makes it
  a requirement. A small version would have timed advance, pause, stop and an end-of-list
  rule, without presentation effects or music.
* Wallpaper is optional platform integration. Avoid maintaining individual fallback
  commands for GNOME, KDE, Sway, Hyprland and other desktops.

## Completed: Software and Light source

Implemented in commit `c0c98b3` (Show EXIF software and named white balance in image details).

* `ExifData` now carries Software and LightSource, read by the existing EXIF parser and
  the TIFF reader. No new library was added.
* **Software** appears under **Image** when present: it can identify camera firmware or
  the application that generated the image.
* **White balance** prefers a recognised light-source name, such as **Cloudy**, **Shade**
  or **Tungsten**. It does not prefix these with Manual.
* An absent, unknown or unrecognised light source falls back to **Auto** or **Manual**
  from the existing WhiteBalance tag. If neither field gives useful information, the
  row is omitted.
* TIFF now reads Auto/Manual white balance too; previously this was missing there.
* Tests cover both EXIF byte orders, JPEG/TIFF integration, named sources, fallback
  behaviour and Software placement. The decision is recorded in `design/decisions.md`.

Validation completed:

* `cmake --build build -j4` passed.
* `build/tests/iv_core_tests --gtest_filter='Exif.*:Both/ExifEndian.*:Details.*'`:
  all 17 tests passed.
* `ctest --test-dir build -j4 --output-on-failure`: 862 tests discovered;
  851 passed, seven GPU tests were skipped by the software renderer, and four natural-sort
  tests failed under the inherited `LC_ALL=C.UTF-8` environment.
* `LC_ALL=en_US.UTF-8 ctest --test-dir build --rerun-failed -j4 --output-on-failure`:
  all four sorting tests passed. No production sorting changes were made.
* `git diff --check` passed. GPU rendering was not separately checked under OpenGL.

## Remaining candidates

Difficulty means a finished, tested feature using the current architecture, rather than
just a minimal demonstration. Small, medium and large are relative estimates.

| Feature | Difficulty | Existing support and missing pieces |
| --- | --- | --- |
| Sort by capture date | Medium | Capture-date parsing exists. Needs background metadata loading/cache, sorting integration and rules for missing dates. |
| Set file timestamps from capture date | Small–medium | Existing EXIF date reader and file jobs; Qt has timestamp setters. Needs timezone handling, a preview and platform-aware creation-time support. |
| Strip EXIF/XMP without recompressing | Medium for JPEG; larger across formats | Metadata removal during Save As already exists. Needs a metadata-only rewrite path preserving compressed pixels, ICC and apparent orientation. |
| Remove GPS without recompressing | Medium | EXIF/XMP location-removal functions exist. Needs the same metadata-only rewrite path. |
| Geotag from GPX | Medium–large | GPS reading/display and file jobs exist. Needs GPX parsing, camera timezone/clock correction, time matching with a maximum gap, preview and EXIF insertion. |
| Geotag from FIT | Large overall; medium after GPX | Would reuse track matching and metadata writing, but needs a separate binary decoder or dependency. Optional and deferred. |
| Copy entire SD-card folder | Small–medium | Reuse file jobs, progress and conflicts. Needs recursive folder copying and explicit inclusion of unsupported files. No RAW/video decoder required. |
| Slideshow | Small–medium | Reuse navigation and fullscreen viewing. Needs timing, pause/stop and handling of slow or failed loads. |
| Set wallpaper on Windows | Small–medium | Native `IDesktopWallpaper` supports one monitor or all monitors. Needs a platform adapter and monitor choice; saving can provide a supported image format. |
| Set wallpaper through the Linux portal | Medium | Needs a D-Bus adapter, availability detection and asynchronous completion. Backend support varies; the standard portal has no monitor selector. |
| Open With / external editor | Medium | Existing file paths, selections and unsaved-edit guard. Needs application discovery and launching per platform. |
| Reload an externally changed image | Medium | Folder watching and thumbnail invalidation exist. Needs viewer invalidation/reopening and protection for unsaved edits. The current image can otherwise stay stale. |
| Batch resize and conversion | Medium–large | Resize, encoders, save options and background jobs exist. Needs orchestration, naming/destination rules, conflicts, cancellation and result reporting. |
| Batch rename | Medium | Rename and file jobs exist. Needs a preview, collision checks and safe handling of names that exchange places. |
| Pick/reject flags or ratings | Medium–large | Needs a persistence decision first: application database, sidecars or embedded metadata, followed by filtering and UI. Avoid assuming a full photo catalogue. |
| Folders in the thumbnail grid | Medium | Folder listing/tree and file grid exist. Needs mixed folder/image navigation, selection and file-operation behaviour. |
| Animated image playback | Large | Still-image decoding exists. Needs animation frames, timing, compositing/disposal, buffering and controls. Optional; distinct from video support. |
| Printing | Medium | Image rendering/export exists. Needs printing integration, page layout, scaling and colour-handling decisions. Optional. |

The initial suggested priorities were batch resize/conversion, external-editor handoff
with reliable reload, and capture-date sorting. These are suggestions only; the user has
not selected the next feature. EXIF utilities also fit the intended scope well.

## Foundations shared by several candidates

* A background metadata cache supports capture-date sorting and later metadata filters.
* Metadata-only rewriting supports standalone stripping, GPS removal and geotagging.
* A batch-operation framework supports resize/conversion, rename and metadata operations.
* A platform-integration adapter supports Open With and wallpaper.
* Reliable image reload completes the external-editor workflow and helps operations
  that change files in place.

## EXIF insertion versus XMP

Adding a bounded set of EXIF fields without another library is feasible. EXIF uses TIFF
directories and offsets. A writer can often append a replacement directory and new values,
then update the directory pointer, leaving unrelated data at its original offsets. Keeping
maker notes valid, handling malformed input, and respecting the JPEG APP1 size limit are
the harder parts. This has not been implemented.

XMP defines GPS, capture date and other camera properties and is supported by photographic
tools, but should not be assumed to replace EXIF in every consumer. The proposed approach
for JPEG geotagging is EXIF GPS first, keeping any existing XMP GPS consistent. This remains
a design suggestion. Existing XMP support preserves packets and patches selected fields;
it does not yet read XMP GPS into the info panel. General XMP editing needs namespace-aware
XML handling, so it also introduces infrastructure.

Useful references checked during the discussion:

* [Adobe XMP EXIF schema](https://developer.adobe.com/xmp/docs/xmp-namespaces/exif/)
* [Adobe TIFF-to-XMP mapping, including Software/CreatorTool](https://developer.adobe.com/xmp/docs/xmp-namespaces/tiff/)
* [ExifTool geotagging into EXIF or XMP](https://exiftool.org/geotag.html)
* [GPX schema](https://www.topografix.com/gpx/1/1/)
* [FIT binary protocol](https://developer.garmin.com/fit/protocol/)
* [Qt file timestamps](https://doc.qt.io/qt-6.8/qfiledevice.html#setFileTime)
* [Windows wallpaper API](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-idesktopwallpaper-setwallpaper)
* [XDG Wallpaper portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Wallpaper.html)

## Restart handoff

Start the next session in `/home/pavel/devel/image-viewer`, rather than `doc`, so source,
tests and build directories fall within the workspace. Read `CLAUDE.md` and this note
before continuing. No remaining candidate above has been authorised for implementation.

The requested `openaiDeveloperDocs` MCP server was also added to the global Codex
configuration at `https://developers.openai.com/mcp`. That configuration is outside the
repository and is not part of the commits for this work.
