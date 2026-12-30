# The source

Four libraries and the program. Folders are named by feature; C++ and the QML of a feature sit
side by side. Includes keep their path from `src`: `#include "core/formats/jpeg_source.h"`.

| Folder | Library, QML module | What |
| --- | --- | --- |
| `core` | `iv_core` | Pure C++23, **no Qt**: decoders, tiles, colour, edits, writers. |
| `kit` | `iv_kit`, `ImageViewerKit` | Controls and the look, for any Qt program. |
| `ui` | `iv_ui`, `ImageViewer` | The program: browsing, viewing, tools, windows, settings. Re-exports the kit, so its QML imports `ImageViewer` alone. |
| `ui/controls` | `iv_style`, `ImageViewerStyle` | The controls' own look (buttons, check boxes, fields, menus, tool bars), falling back to Fusion for the rest. `ChoiceIndicator` draws the surface and focus ring for check boxes and radio buttons, `FieldBackground` the edge and focus ring for text, combo and spin boxes. |
| `app` | `imageviewer` | Only `main()` and the Windows install rules. |

## What may be reused

| Tier | For | May use | Kept so by |
| --- | --- | --- | --- |
| **kit** | any Qt program | Qt, other kit files, core's `util` | its own library, which does not link `iv_ui`, and the tier test |
| **reusable** | any image program | also all of core and other reusable files | the tier test |
| **app** | this program | anything | nothing needed |

The tier is not in the path. `tests/source_tiers.txt` lists the kit and reusable files by
name, and `tests/core/source_tier_tests.cpp` fails on a listed file that uses anything above
its tier. A file becomes reusable by a line in that list, not by a move. Why: "Three tiers of
reuse" in `doc/design/decisions.md`.

## core

* **`model`:** `image_source.h` (the interface every format implements: subimages, levels,
  tiles), `image_buffer`, `geometry` (also `Matrix3`), `viewport`, `overview_source`,
  `whole_image_source`, `shared_image` (one opened file for all the views showing it), `bands.h`,
  `canvas`, `strip_layout`.
* **`formats`:** `jpeg_source`, `tiff_source`, `png_source`, `webp_source`, `avif_source`,
  `jxl_source`, `raw_preview` (the JPEG a camera stored in its RAW, found in `raw_container`,
  `raw_tiff`, `raw_canon`); `libraries` (the codecs this build has, for About).
  * **`legacy`:** read only, without a library: `bmp_source`, `gif_source`, `tga_source`,
    `netpbm_source`, over `decompress` (LZW, RLE) and `byte_reader.h`.
* **`metadata`:** `exif`, `xmp`, `image_details`, `exif_directories` (read and update TIFF
  directories), `metadata_edit` (update a container without encoding its pixels),
  `gps_track` (a recorded track, where a photo's moment falls on it, and a local plane to
  draw it on, for geotagging).
* **`color`:** `color` (ICC, display transform), `color_edit` (levels, curves, cube tables),
  `local_tone` (Clarity and Local tone: the picture's grid, the base of its tone and what a pixel
  takes from it), `gray_mix` (colours to gray, by how bright each becomes), `haze` (the dark channel prior: the map of haze, the airlight, taking haze away), `shoulder` (light raised past white pressed under it), `white_balance` (temperature and tint, the locus, channel gains), `oklab.h`, `histogram`,
  `pixel_probe` (one pixel, and a patch's mean for Pick gray), `rgba.h`.
* **`edit`:** `document` (the edit list, undo), `batch_edits` (the same edits by one set of rules for
  many pictures), `crop`, `perspective` (straighten),
  `image_ops` (resize, grayscale), `guided_filter` (the edge-keeping filter of Clarity and Local
  tone, as coefficients on a reduced plane; `FloatPlane`, `boxMean`, the log domain), `shapes` (annotation shapes: points, grips, hit-testing),
  `image_layer` (blending a drawn layer into the picture, pixelate), `coverage` (growing,
  moving and blurring what a shape covers, for its dark edge and shadow).
* **`save`:** `image_writer` (every format), `save_image`, `output_pixels` (to sRGB and to 8 bits), `jpeg_transform` (lossless JPEG),
  `jxl_transcode`, `file_io` (reading files so that they can be replaced meanwhile, replacing them safely).
* **`background`:** `work_queue` (priorities, cancelling), `disk_gate`, `thumbnail`,
  `thumbnail_cache` (SQLite; also when each photo was taken).
* **`util`:** small helpers the kit may use. `fuzzy_match` (finding names by a few typed
  letters, fzf style, with its marks `'exact ^start end$ !not`), `font_families` (one entry
  per typeface, without its styles), `palette` (the interface's colours, worked out from a
  hue), `color_choice` (what a colour chooser needs: a colour in Oklab's polar
  form, and what each slider passes through), `file_groups` (which files are one photo: a RAW, its
  JPEG and their sidecars, by name), `memory_limits` (how much memory one picture may take, by
  how much the machine has), `output_names` (names of a batch's files from a pattern, and which of
  them clash).

## kit

* **`look`:** `Theme` (every colour, and the sizes pages share), `theme_palette` (the
  palette's choices and colours, for `Theme`), `themed_icon` (an icon from `assets/icons` in
  the theme's colours). The kit owns the icon resources.
* **`controls`:** `AppDialog` (a dialog inside the window), `DialogWindow` (a large dialog in
  a window of its own), `AppMenu`, `AppMenuItem`, `BarButton`, `IconButton` (a tool bar
  button showing an icon), `AppScrollBar`, `AppScrollArea`, `Caret`, `MessageBox`, `Notice` (a short
  message over the content, framed in the colour of its kind, which goes by itself),
  `NumberRow` (a label with a number to set), `NumberCombo` (a number to type or pick from a list), `DecimalSpinBox`, `ListFrame` (what a list
  stands on: base colour and a frame), `PaneHeader` (a pane's or section's caption, which may
  collapse it), `SelectionBackground`, `SliderGroove` (the track of ordinary and colour sliders, as long as
  the handle's path), `ColorTrack` (a track of colours on it), `SliderRow` (a value: name, number box, slider over
  `slider_scale`, reset, and colours for its track if given), `GradientSlider` (over `color_ramp`), `key_names` (shortcuts as the system writes them,
  for menus), `scroll_feel` (how far a wheel's notch scrolls a Flickable, and its coasting
  after a touchpad swipe, attached as `ScrollFeel.enabled`).
* **`search`:** `SearchCombo` (a combo box with fzf-style search, over `fuzzy_list_model`),
  `command_list` (the commands of a window's menu bar, found by name, then by menu or keyword)
  and `CommandPalette` (the box over it, opened by Ctrl+Shift+P and F1 in `Main`),
  `SuggestField` (a text field suggesting names as it is typed, keeping what is typed otherwise),
  `MatchList` (the marked list of matches both show), `FilterField` (a list's fuzzy filter,
  floating over its corner, over `fuzzy_marks`).
* **`color`:** `ColorChooser`, `ColorChooserDialog`, `ColorField`, `ColorSwatches`, over
  `color_choice_model`.

## ui

* **`browse`:** `browse_context` (one folder, its files, the current image),
  `file_list_model`, `directory_tree_model`, `folder_listing`, `subfolder_list`,
  `folder_lists` (favourite and recent folders), `hidden_folders`, `thumbnail_store`,
  `thumbnail_provider`; QML `FolderTree`, `PathBar`, `FolderButton`, `FolderMenu`,
  `NameDialog`, `TransferDialog` (copies or moves files, asking about names already taken),
  `FileListView`, `ThumbnailCell`, `FileChooser` (reads no preference),
  `ChooserEntryMenu` (its list's menu and keys: Open With, copy, cut, paste, rename, trash,
  new folder, hidden folders), `AppFileChooser` (the chooser on the program's hidden-folder
  switch).
* **`viewer`:** `image_view` (the tiled view item; also the entry point for edits),
  `tile_store` (what the view has of its tiles: what to read, upload and read again, and the
  tiles' textures in each format), `edited_image`, `color_settings` (the display's colour target), `color_lut`, `compare_set`
  (the pictures being compared: the favourite and the candidates),
  `histogram_view`, `histogram_handle`, `graph_axis` (the in and out strips and the numbers under a graph
  of tones, for `histogram_view` and `tone_graph_view`), `qimage_bridge`, `picture_edge` (the line and shadow
  around a rectangle from one small texture in eight parts, and that texture made from them); QML `ImageSurface`, `ResampledView`,
  `ImageScrollBars`, `CompareSplitter`, `ComparisonView` (the picture and the one it is compared with, over each
  other or side by side), `CompareModeButtons` and `SurroundButtons` (the two groups of the bar while
  editing: how to compare, and what the picture is shown on), `ColorPreviewEffect`, `InfoPanel`, `PreviewPanel`.
* **`tools`:** tools drawn on the image. `image_overlay` (the base), `overlay_style` (their
  colours, from `Theme`), `ToolPanel` (the base of every tool's panel: heading, rows, Cancel
  and Apply), `ToolSection` (a folding section of a tool's panel, over `PaneHeader`). One
  folder per tool, its overlay and its panel: `crop`, `straighten`, `probe`, `annotate` (with
  `shape_painter`, which draws annotation shapes for the screen and for burning in), `adjust`
  (the panels of Adjust Colours and of Black and White, and `ToneSection`, which both hold;
  `gray_pick_overlay` for Pick gray, `gray_mix_overlay` for dragging a colour lighter or darker,
  `gray_mixer`, the filters and mixes for QML, `color_table_list`,
  `tone_graph_view`, the graph of exposure and tone with the tones before and after,
  `white_balance_ramps`, the colours under the Temperature and Tint sliders).
* **`window`:** `Main` (window, menus, dialogs), `BrowserPage`, `ViewerPage`, `FileActions`
  (what the file menus do), `AboutDialog`, `JpegMenu`, `PhotoPartMenu`, `Screens`, `ViewSettings`; `app_info`,
  `display_output` (the window's bits per channel, 10 when asked for, and whether the last
  pass dithers), `program_font`, `key_hold`.
* **`files`:** `file_operations`, `file_job_runner`, `batch_convert` (the job of Batch Convert), `batch_plan` (the names it
  would write, as a list, and their clashes), `file_clipboard`, `strip_builder`,
  `open_with` (system application chooser, with Windows Shell and Linux XDG portal implementations),
  `gpx_reader` (the recorded points of a GPX file, for geotagging),
  `track_view` (the shape of a GPS track with the photos placed on it, north up, no map),
  `metadata_jobs` (capture-time and location preview, matching photos to a track, the zones the
  time fields suggest, and file replacement); QML `MetadataDialog`,
  `SaveOptionsDialog`, `SaveOptionsPanel` (the options themselves, for it and Batch Convert),
  `BatchConvertDialog`, `ResizeDialog`, `FrameDialog`, `FrameSettings` (the frame last set), `ThumbnailCacheDialogs`,
  `StripBuilderDialog`.
* **`settings`:** `preferences` (typed, application-wide user choices and their persistence;
  remembered tool and dialog state stays local), `preference_bindings` (feeds the reusable
  parts from the preferences), `settings_draft`, `appearance_draft`, `retired_settings`
  (removes, at start, the settings the program has dropped); QML `SettingsDialog`,
  `SettingsPage` and its pages.
