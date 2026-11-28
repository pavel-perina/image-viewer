# Source layout: plan for the restructuring

A handoff for whoever carries this out, person or agent. Agreed in discussion on 2026-11-26,
revised on 2026-11-27 after two reviews checked it against the source. Steps 0 to 6 were
carried out on 2026-11-28; the layout now lives in `src/README.md`, and this plan stays as the
record of how and why. "After the layout" is still to do. Read `CLAUDE.md` first: its rules
(design before code, tests, decisions, commits) still apply.

## Goal

`src/core` (about 100 files), `src/ui` (90) and `src/ui/qml` (66) are flat. Group them by
feature, and make the reusable parts reusable in fact, by what they may depend on rather than
by how reusable they feel.

Not a goal: more libraries for their own sake. A library is split off only where it enforces
a rule (as `iv_core` already enforces "no Qt").

## The three tiers

| Tier | May depend on | Enforced by |
| --- | --- | --- |
| **kit**: any Qt program | Qt, kit itself, `core/util` | its own library and QML module, `iv_kit` / `ImageViewerKit`, which links nothing of `iv_ui`; the tier test checks that its core includes are only `core/util/` |
| **reusable**: any image program | kit, all of core, other reusable files | the tier test, against a list of reusable files |
| **app**: this program | anything | nothing needed |

The tier is not in the path. Inside `src/ui`, folders are named by feature; a file becomes
reusable by being added to the list, not by moving. Decoupling a file is then one line in the
list, with no move and no rewritten includes, and the feature, which rarely changes, stays the
organising principle. `src/kit` is a folder of its own because it is a library of its own.

### The tier test

* **The list:** `tests/source_tiers.txt`, one file name per line in a `[kit]` and a
  `[reusable]` section, found wherever it is under `src`, so that moving a file does not
  change the list. The test is `tests/source_tier_tests.cpp`, in `iv_core_tests` as it needs
  no Qt. It started (2026-11-28) with every file the audit marks reusable once step 1 was
  done, and grows as files are decoupled.
* **C++:** a listed file may include only Qt, the standard library, `core/`, `kit/` and other
  listed files.
* **QML:** a listed file may name only Qt types, kit types and the types of other listed
  files. The names of the app's types are read from the app's own files (QML file names,
  `QML_ELEMENT` / `QML_NAMED_ELEMENT` / `QML_SINGLETON` classes), so a new app type is
  covered without editing the test.
* **Kit:** every `#include "core/…"` of a kit file is one of core's small helpers (by file
  name, so it holds before and after core moves into `core/util/`).

A text check, not a compiler, so it can be fooled by a type named in a string; that is
accepted.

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

src/kit/         NEW library iv_kit, QML module ImageViewerKit; links Qt6::Svg; owns the
                 icon resources (qrc:/icons, from assets/icons, which stays where it is)
  look/          Theme.qml, theme_palette, themed_icon
  controls/      AppDialog, DialogWindow, AppMenu, AppMenuItem, AppScrollBar, AppScrollArea,
                 BarButton, IconButton, Caret, DecimalSpinBox, NumberRow, ListFrame,
                 MessageBox, PaneHeader, SelectionBackground, SliderRow, GradientSlider,
                 color_ramp (GradientSlider's background), slider_scale, key_names
  search/        SearchCombo, FilterField, fuzzy_list_model, fuzzy_marks
  color/         ColorChooser, ColorChooserDialog, ColorField, ColorSwatches, color_choice_model

src/ui/          library iv_ui, QML module ImageViewer
  browse/        browse_context(+_p), file_list_model, directory_tree_model, folder_listing,
                 subfolder_list, thumbnail_store, thumbnail_provider, hidden_folders,
                 folder_lists, FolderTree, PathBar, FolderButton, FolderMenu, NameDialog,
                 FileListView, ThumbnailCell, FileChooser
  viewer/        image_view, edited_image, histogram_view, histogram_handle, color_lut,
                 color_settings, qimage_bridge, ImageSurface, ResampledView, ImageScrollBars,
                 CompareSplitter, ColorPreviewEffect, InfoPanel, PreviewPanel
  tools/         image_overlay, overlay_style, ToolPanel, ToolSection
    crop/  straighten/  probe/  annotate/ (+ shape_painter)  adjust/ (AdjustPanel,
           LevelsControl, gray_pick_overlay, color_table_list)
  window/        Main, FileActions, BrowserPage, ViewerPage, AboutDialog, JpegMenu,
                 app_info, display_output, program_font, Screens, ViewSettings,
                 key_hold (used by Main only)
  files/         file_operations, file_job_runner, file_clipboard, SaveOptionsDialog,
                 ResizeDialog, FrameDialog, ThumbnailCacheDialogs, StripBuilderDialog,
                 strip_builder
  settings/      preferences, settings_draft, appearance_draft, retired_settings,
                 SettingsDialog, SettingsPage, Settings*Page
src/ui/controls/ unchanged: module ImageViewerStyle, the controls' look
tests/core/  tests/ui/  tests/kit/  tests/support/
```

Placement by feature is settled by the table; whether a file is reusable is not, and is
decided by the audit (step 0) and the tier test.

## Steps

On a branch from `main`, named for what it brings (say `source-layout`), merged with `--no-ff`
and deleted at once. Every commit builds, and the whole suite passes after it
(`ctest --test-dir build -j8`, UI tests offscreen as `CLAUDE.md` says).

0. **Audit the dependencies.** Done on 2026-11-27: every C++ file's `#include "ui/…"` and
   every QML file's project types (QML file names and `QML_ELEMENT` classes, by name, outside
   comments). Kept here so that step 1 can be checked against it.

   **The finding:** the app reaches the parts almost only through `Preferences`, directly or
   by way of one C++ singleton, `ColorSettings`. `FolderLists` was assumed to be app; it is
   not. It keeps favourite and recent folders in `QSettings` by itself and includes nothing of
   the UI, so it is reusable as it stands, and so are its users once `Preferences` is gone.

   | Depends on | Files | Choice |
   | --- | --- | --- |
   | nothing above kit | `directory_tree_model`, `folder_listing`, `subfolder_list`, `hidden_folders`, `folder_lists`, `file_operations`, `file_job_runner`, `file_clipboard`, `qimage_bridge`, `edited_image`, `histogram_view`, `histogram_handle`, `color_lut`, `overlay_style`, `shape_painter`; QML `FileListView`, `ThumbnailCell`, `NameDialog`, `FolderMenu`, `FolderButton`, `LevelsControl`, `ToolPanel`, `ToolSection` | reusable now |
   | `Preferences.showHiddenFolders` | QML `FolderTree:26`, `PathBar:91`, `FileChooser:209,242` | a `showHidden` property, set by the users |
   | `Preferences`, the thumbnail cache budget | `thumbnail_provider.cpp:130,132`, `thumbnail_store.cpp:37` | a budget set by the app (a static setter, as the budget is read on workers), and `ThumbnailStore::measure` called by the app on change |
   | `Preferences`, colour management on or off and the display profile | `color_settings.cpp:61-134` | the app sets `enabled` and the profile at start and on change, and writes the user's choices back to `Preferences`; `ColorSettings` keeps only the state, read from any thread |
   | `ColorSettings` | `browse_context`, `thumbnail_provider`, `image_view` | none needed once `ColorSettings` is reusable; it is the display's colour target, which any image program needs, not an app choice |
   | the above, through others | `file_list_model`, `thumbnail_store`, `browse_context`, `image_view`, `image_overlay` and the tools' overlays, `strip_builder` | reusable once the above are |
   | app QML (`Preferences`, `ViewSettings`, `Screens`) | QML `ImageSurface`, `ResampledView`, `ColorPreviewEffect`, `InfoPanel`, `PreviewPanel` (through `ImageSurface`), `CompareSplitter` (the same), `CropPanel`, `AdjustPanel`, `ResizeDialog` | off the list; later, separate changes |
   | kit | the kit candidates | none name an app type; see step 3 for their imports, `ColorRamp`, the icons and Svg |

   Rule 2, seen on the way: `FolderButton` and `FileChooser` each build rows of places,
   favourites and recent folders from `FolderLists` in JavaScript. One `FolderLists` method
   returning the rows serves both. Not needed for the tiers; a small change of its own.

   Placement changes, made in the layout above: `folder_lists`, `FolderButton`, `FolderMenu` and
   `NameDialog` go in `browse/`; `color_settings` in `viewer/`. `file_operations`,
   `file_job_runner` and `file_clipboard` stay in `files/` and are reusable there, which is
   what keeping the tier out of the path allows.

1. **Take `Preferences` out of the parts, and add the tier test.** Real changes, each with a
   test (rule 10) and a short decision note (rule 11), one commit each:
   * `ColorSettings`: fed by the app as above. Tests: setting it changes `target()` and
     `generation()` and emits `changed`, with no `Preferences`; the app's wiring still saves
     and restores the choice.
   * Thumbnail budget: set by the app. Tests: the cache opened takes the budget set; changing
     the preference still re-measures.
   * `FolderTree`, `PathBar`, `FileChooser`: a `showHidden` property. Tests: each shows or
     hides a hidden folder by the property, with no `Preferences` set up.
   * The tier test, with the list holding every file the audit marks reusable, now or after
     these changes. Each change above that unblocks files adds them in the same commit, so the
     test proves the change did what it says.

2. **Make `Theme` independent of `Preferences`.** `theme_palette.cpp:7,12,35-38` reads
   `Preferences` (hue, accent and surface chroma, perhaps more). Give `ThemePalette` those as
   properties, and have the app feed them from `Preferences` at start and on change. Without
   this, kit cannot hold `Theme`. `ThemePalette` also has a temporary preview
   (`preview()` / `clearPreview()`, used by `AppearanceDraft`), which must keep working.
   Tests, keeping any existing ones passing:
   * changing the preference changes `Theme`'s colours;
   * Cancel after a preview restores the saved choices;
   * Apply after a preview keeps the previewed colours, and they are saved;
   * a preference changed during a preview is shown once the preview ends.

3. **Create `iv_kit` and move the kit parts into it.**
   * `src/kit/CMakeLists.txt`: `qt_add_library(iv_kit STATIC)`, `qt_add_qml_module(... URI
     ImageViewerKit ...)`, `Theme.qml` keeps `QT_QML_SINGLETON_TYPE`. Links `iv_core` (for its
     util files), Qt and `Qt6::Svg`, never `iv_ui`.
   * The icon resources (`iv_icons`, `qt_add_resources(... "icons" PREFIX "/icons")`) move from
     `src/ui/CMakeLists.txt` to kit's, since `ThemedIcon` loads them.
   * `color_ramp` moves with `GradientSlider`.
   * Kit's QML files drop `import ImageViewer`; they import `ImageViewerKit` (implicitly, as
     their own module) and Qt only.
   * `iv_ui` links `iv_kit`; its module lists `ImageViewerKit` under `IMPORTS` or
     `DEPENDENCIES`.
   * QML files using kit types add `import ImageViewerKit`. So do the QML snippets written
     inline in the UI tests (they `import ImageViewer` today).
   * `ImageViewerStyle` uses only `Theme` from `ImageViewer` (170 uses, in 14 files): it imports
     `ImageViewerKit` instead, so the style no longer depends on the whole program.
   * `Q_IMPORT_QML_PLUGIN(ImageViewerKitPlugin)` in `src/app/main.cpp` and
     `tests/ui_test_main.cpp`.
   * **A consumer test**, `tests/kit/`: an executable that links `iv_kit` and not `iv_ui`, loads
     a few kit controls (an `AppDialog`, a `SliderRow`, a `GradientSlider`, an `IconButton`
     with an icon) offscreen, and checks they load without errors and the icon is not empty.
     The program's own executable would hide a missing dependency; this one cannot.
   * Decision in `decisions.md` (see "Docs" below for when).

4. **Mechanical moves**, one commit per area (`core`, `ui`, `tests`): `git mv` and path changes
   only, so that git sees renames and the diff reads as one. Moving one area also changes the
   includes of it in the others; those go in the same commit.
   * Write the mapping old to new path as a file, and a script that does the `git mv` and
     rewrites `#include "core/x.h"` / `"ui/x.h"` lines in `src`, `tests` and `benchmarks`.
     Includes keep their path from `src/`: `#include "core/formats/jpeg_source.h"`. Fix the
     bare `#include "themed_icon.h"` in `themed_icon.cpp` on the way.
   * Source lists in each `CMakeLists.txt` take the folder prefix; one `CMakeLists.txt` per
     library stays enough.
   * `tests/CMakeLists.txt` lists test files by name: update it.
   * **Packaging**, which the build-tree tests do not see: the QML folders given to the
     deployment tools must cover the new folders and kit's.
     * `src/app/CMakeLists.txt:34` and `:56`: `windeployqt --qmldir src/ui/qml`.
     * `installer/build-appimage.sh:63`: `QML_SOURCES_PATHS=/src/src/ui/qml`.
     Both scanners search their folder recursively, so `src/ui` and `src/kit` (and
     `src/ui/controls`, which is under `src/ui`) should do; check it.
   * **A packaged launch**, once at the end of this step: build the AppImage, start it, open
     a folder and an image, open a tool and a dialog; the same with the Windows installer.
     A missing QML import shows only there. Add it to `doc/manual-checks.md`.

5. **The signpost: `src/README.md`.** A map of the layout and the tier table above, for people
   browsing the source; GitHub and Forgejo show it when `src/` is opened. `CLAUDE.md`'s
   "Where things are" then becomes a short version and points to it.

6. **Docs last, in one commit**: `CLAUDE.md` (the map, rule 5's path `src/ui/image_overlay.h`),
   `decisions.md` (the kit library and why: it enforces the tier rule; QML stays one module per
   library because modules importing each other easily become circular; folders by feature,
   the tier in a list and a test rather than in the path, and why), and any doc naming a moved
   path (`grep -rn "src/ui/\|src/core/" doc`). One commit gives one place to review the docs
   against the final layout.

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

## Settled in review (2026-11-27)

* **Folders by feature, no tier in the path.** `ui/browse/…`, not `ui/parts/browse/…`. The
  tier is tracked by the list and the tier test. Both reviews agreed.
* **`src/README.md` for the signpost**, rather than `doc/source-layout.md`: it is shown when
  the folder is browsed. Both reviews preferred it; confirmed by the owner on 2026-11-28.
* **No extra library for core's helpers.** Kit links all of `iv_core`; the tier test, not the
  build, keeps kit to `core/util/`.
