# Source layout: plan for the restructuring

A handoff for whoever carries this out, person or agent. Agreed in discussion on 2026-11-26;
written on a machine that could not build, so nothing below has been tried yet. Read
`CLAUDE.md` first: its rules (design before code, tests, decisions, commits) still apply.

## Goal

`src/core` (about 100 files), `src/ui` (90) and `src/ui/qml` (66) are flat. Group them by
feature, and make the reusable parts reusable in fact, by what they may depend on rather than
by how reusable they feel.

Not a goal: more libraries for their own sake. A library is split off only where it enforces
a rule (as `iv_core` already enforces "no Qt").

## The three tiers

| Tier | May depend on | Enforced by |
| --- | --- | --- |
| **kit**: any Qt program | Qt, `Theme`, core's small helpers (`fuzzy_match`, `font_families`, `palette`, `color_choice`) | its own library and QML module, `iv_kit` / `ImageViewerKit`, which links nothing of `iv_ui` |
| **parts**: any image program | kit, all of core, `BrowseContext` | a test that greps `src/ui/parts` for `Preferences`, `FolderLists`, `ViewSettings`, `Screens`, `window.` |
| **app**: this program | anything | nothing needed |

"Reusable" is decided by this table. Where a file's place is unclear, its includes and the
QML types it names decide; a file that uses something above its tier either gets that thing as
a property set by its user, or stays a tier higher until it does.

## Target layout

C++ and QML of one feature live in the same folder. Still one QML module per library: QML files
may sit in subfolders of a module, the type is still the file's base name, and nothing loads
QML by path (checked: the only `qrc:` strings are shaders and icons, which do not move).

```
src/core/        library iv_core, unchanged name
  model/         image_source.h, image_buffer, geometry, viewport, overview_source,
                 whole_image_source, bands.h, canvas, strip_layout
  formats/       jpeg, tiff, png, webp, avif, jxl sources; libraries (the codecs this build
                 has, for About)
    legacy/      bmp, gif, tga, netpbm sources, decompress, byte_reader.h
  metadata/      exif, xmp, image_details
  color/         color, color_edit, white_balance, oklab.h, histogram, pixel_probe, rgba.h
  edit/          document, crop, perspective, image_ops, shapes, image_layer, coverage
  save/          image_writer, save_image, jpeg_transform, jxl_transcode, file_io
  background/    work_queue, disk_gate, thumbnail, thumbnail_cache
  util/          fuzzy_match, font_families, palette, color_choice

src/kit/         NEW library iv_kit, QML module ImageViewerKit
  look/          Theme.qml, theme_palette, themed_icon
  controls/      AppDialog, DialogWindow, AppMenu, AppMenuItem, AppScrollBar, AppScrollArea,
                 BarButton, IconButton, Caret, DecimalSpinBox, NumberRow, ListFrame,
                 MessageBox, PaneHeader, SelectionBackground, SliderRow, GradientSlider,
                 slider_scale, key_names
  search/        SearchCombo, FilterField, fuzzy_list_model, fuzzy_marks
  color/         ColorChooser, ColorChooserDialog, ColorField, ColorSwatches, color_choice_model

src/ui/          library iv_ui, QML module ImageViewer
  parts/
    browse/      browse_context(+_p), file_list_model, directory_tree_model, folder_listing,
                 subfolder_list, thumbnail_store, thumbnail_provider, hidden_folders,
                 FolderTree, PathBar, FileListView, ThumbnailCell, FileChooser
    viewer/      image_view, edited_image, histogram_view, histogram_handle, color_lut,
                 qimage_bridge, ImageSurface, ResampledView, ImageScrollBars, CompareSplitter,
                 ColorPreviewEffect, InfoPanel, PreviewPanel
    tools/       image_overlay, overlay_style, ToolPanel, ToolSection
      crop/  straighten/  probe/  annotate/ (+ shape_painter)  adjust/ (AdjustPanel,
             LevelsControl, gray_pick_overlay, color_table_list)
  app/
    window/      Main, FileActions, BrowserPage, ViewerPage, AboutDialog, JpegMenu,
                 FolderButton, FolderMenu, app_info, display_output, program_font,
                 Screens, ViewSettings, color_settings
    files/       file_operations, file_job_runner, file_clipboard, NameDialog,
                 SaveOptionsDialog, ResizeDialog, FrameDialog, ThumbnailCacheDialogs,
                 StripBuilderDialog, strip_builder
    settings/    preferences, settings_draft, appearance_draft, retired_settings,
                 folder_lists, SettingsDialog, SettingsPage, Settings*Page
src/ui/controls/ unchanged: module ImageViewerStyle, the controls' look
tests/core/  tests/ui/  tests/support/
```

The table is a starting point, not a verdict. Before moving a file into `kit/` or `parts/`, check
it against the tier rule. Known now:

* Many QML files that look like parts name app objects today: `ImageSurface`, `ResampledView`,
  `InfoPanel`, `PreviewPanel`, `ColorPreviewEffect`, `CropPanel`, `ProbePanel`, `AdjustPanel`,
  `FolderButton`, `FolderMenu` (find them with
  `grep -lE 'Preferences|FolderLists|ViewSettings|Screens' src/ui/qml/*.qml`). Each either gets
  a property, or goes in `app/` for now. Only the three in step 1 are decoupled as part of
  this work; the rest are later, separate changes.
* `color_ramp`, `key_hold`, `hidden_folders`, `qimage_bridge`, `color_settings`,
  `strip_builder`: placement above is a guess; check their includes and users.

## Steps

On a branch from `main`, named for what it brings (say `source-layout`), merged with `--no-ff`
and deleted at once. Every commit builds, and the whole suite passes after it
(`ctest --test-dir build -j8`, UI tests offscreen as `CLAUDE.md` says).

1. **Take the app out of the browser parts.** Real changes, each with a test (rule 10) and a
   short decision note (rule 11).
   * `FolderTree.qml:26` reads `Preferences.showHiddenFolders`: a `showHidden` property,
     set by `BrowserPage` and `FileChooser`.
   * `PathBar.qml:91` the same; `PathBar.qml:107` calls `FolderLists.noteVisited`: a signal
     (`visited(path)`) the page connects. It already has `recordVisits`.
   * `FileChooser.qml:58,105-112,209,242` uses `FolderLists.places/favorites/recent/exists`
     and `Preferences.showHiddenFolders`: properties for the rows of places and for showing
     hidden folders, given by its users (`FileActions`, `Main`, `SettingsViewingPage`,
     `AdjustPanel`). Look for a shared place to build the rows once (rule 2).
   Tests: each part does what its property says, with no `Preferences` set up.

2. **Make `Theme` independent of `Preferences`.** `theme_palette.cpp:7,12,35-38` reads
   `Preferences` (hue, accent and surface chroma, perhaps more). Give `ThemePalette` those as
   properties, and have the app feed them from `Preferences` at start and on change. Without
   this, kit cannot hold `Theme`, and kit's rule fails on day one. Test: changing the
   preference still changes `Theme`'s colours (an existing test may already say so; keep it
   passing).

3. **Create `iv_kit` and move the kit parts into it.**
   * `src/kit/CMakeLists.txt`: `qt_add_library(iv_kit STATIC)`, `qt_add_qml_module(... URI
     ImageViewerKit ...)`, `Theme.qml` keeps `QT_QML_SINGLETON_TYPE`. Links `iv_core` (for its
     util files) and Qt, never `iv_ui`.
   * `iv_ui` links `iv_kit`; its module lists `ImageViewerKit` under `IMPORTS` or
     `DEPENDENCIES`.
   * QML files using kit types add `import ImageViewerKit`. So do the QML snippets written
     inline in the UI tests (they `import ImageViewer` today).
   * `ImageViewerStyle` uses only `Theme` from `ImageViewer` (170 uses, in 14 files): it imports
     `ImageViewerKit` instead, so the style no longer depends on the whole program.
   * `Q_IMPORT_QML_PLUGIN(ImageViewerKitPlugin)` in `src/app/main.cpp` and
     `tests/ui_test_main.cpp`.
   * Decision in `decisions.md` (see "Docs" below for when).

4. **Mechanical moves**, one commit per area (`core`, `ui`, `tests`): `git mv` and path fixes
   only, no code changes, so that git sees renames and the diff reads as one.
   * Write the mapping old to new path as a file, and a script that does the `git mv` and
     rewrites `#include "core/x.h"` / `"ui/x.h"` lines in `src`, `tests` and `benchmarks`.
     Includes keep their path from `src/`: `#include "core/formats/jpeg_source.h"`. Fix the
     bare `#include "themed_icon.h"` in `themed_icon.cpp` on the way.
   * Source lists in each `CMakeLists.txt` take the folder prefix; one `CMakeLists.txt` per
     library stays enough.
   * `tests/CMakeLists.txt` lists test files by name: update it.

5. **The signpost: `src/README.md`.** A map of the layout and the tier table above, for people
   browsing the source. `CLAUDE.md`'s "Where things are" then becomes a short version and points
   to it.

6. **Docs last, in one commit**: `CLAUDE.md` (the map, rule 5's path `src/ui/image_overlay.h`),
   `decisions.md` (the kit library and why: it enforces the tier rule; QML stays one module per
   library because modules importing each other easily become circular), and any doc naming a
   moved path (`grep -rn "src/ui/\|src/core/" doc`). A branch with doc changes is open on another
   machine; keeping these edits in one late commit leaves one place to resolve when the two
   meet.

## After the layout: two files to split

Separate changes, each designed and agreed first (`CLAUDE.md`, "Design before code").

* **`src/ui/image_view.cpp`, about 2,080 lines.** `ImageView` is two things: the tiled view
  (source, page, zoom, pan, painting, resampling, histogram, mouse) and the entry point for
  every edit (crop, resize, frame, grayscale, rotate and flip, drawing, colour preview and
  adjustment, colour cube, undo and redo, probe, pick gray, straighten): 38 `Q_INVOKABLE`s.
  Two ways:
  * *Lighter, first:* split the `.cpp` by area (`image_view.cpp`, `image_view_edits.cpp`,
    `image_view_color.cpp`, `image_view_straighten.cpp`), same class, QML unchanged.
  * *Fuller:* an `ImageEditor` object that owns the document and the edits, reached as
    `view.editor`; the view only shows. Changes the QML call sites in the tool panels and
    `FileActions`, and the tests that call edits on the view.
* **`src/core/image_ops.cpp`, about 1,220 lines.** Already four topics in one file:
  scaling (`shrink`, `shrinkBlockInto`, `halve`, `halveRows`, `resize`, `warp`), pixel
  conversion (`toGray`, `flattened`), orientation (`applyOrientation`), and display range
  (`fullRange`, `autoRange`, `usesAutoRangeByDefault`, `toDisplay`, `toDisplayWide`). Split
  into files by topic; the functions stay as they are.

## Open questions

* `src/README.md` or `doc/source-layout.md` for the signpost: `src/README.md` was preferred,
  not yet confirmed.
* Whether the folder names `parts/` and `app/` read well in includes
  (`#include "ui/parts/browse/browse_context.h"` is long). Shorter alternative: drop the tier
  from the path (`ui/browse/...`) and keep the tier rule in the test alone.
