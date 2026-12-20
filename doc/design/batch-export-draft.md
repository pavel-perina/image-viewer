# Batch Export

Draft for review. Select a folder's worth of photos, choose **File > Batch Export…** and
make copies ready to share. For example, save a preset called **Web 2048** that fits each
photo within 2048 × 2048, leaves smaller pictures alone, writes JPEG at quality 90 and
removes GPS coordinates. Next time, choose the preset and check the destination.

Export reads the selected files on disk and leaves the originals alone. Start in the
browser, where the selection is visible. Keep [Copy and Paste Adjustments](plans.md#batch-processing)
separate so a preset for sharing photos cannot accidentally change their exposure or colour grade.

## What the user sees

One dialog shows the number selected, the preset, the destination and a preview of the
output list. Each row pairs the original name and dimensions with the proposed name, final
dimensions and any reason the file would be skipped. Let the user check a portrait, a
landscape and a small picture without leaving the dialog. Show how many files **Export**
will write. No questions halfway through a job.

| Choice | Proposed behaviour |
| --- | --- |
| Destination | A subfolder such as `export` beside the originals, or a folder picked once for this run. |
| Name | Keep the stem by default. Allow a prefix, suffix and padded counter in browser order. The writer supplies the extension. |
| Existing files | Skip by default, or find a free name by adding a number. |
| Resize | Off, long edge, short edge, fit inside a box, or percentage. Keep proportions. **Don't enlarge** starts on. |
| Frame | Off by default. Reuse the borders and shadow from [Frame](editing.md#frame-and-shadow). |
| Format | Any writer available in [Save As](saving.md#save-as), with its usual options, or keep each file's format where writable. |
| Metadata | Keep EXIF and XMP, remove GPS coordinates from both, or omit both. Keep the colour profile independently. |

Save named presets with the sizing, frame, naming, format, encoder and metadata choices.
A relative subfolder can travel with a preset. Leave an absolute destination out so a new
set of photos cannot end up in the previous customer's folder. Show missing codecs when
loading a preset on another build and let the user choose a replacement.

## How one picture is made

1. Read the full image and apply its orientation as Save As does. Resolve dimensions on
   the upright picture. A 6000 × 4000 image rotated by 90° becomes 1365 × 2048 under
   **Web 2048**. An 800 × 600 image stays 800 × 600.
2. Resize once with the same Magic Kernel Sharp 2013 path as [Resize](editing.md#resize).
   The kernel already sharpens during resampling. Skip this step when dimensions match.
   There is no separate sharpening pass or control.
3. If enabled, add the frame at output resolution so a 10 px border stays 10 px on
   every photo. The size above applies to the picture inside the frame. A 2048 × 1365
   photo with that border on all sides and no shadow produces **2068 × 1385**. Include
   any shadow in the dimensions shown before export.
4. Write once using the same depth, transparency, profile and metadata rules as Save As.
   Removing GPS leaves place names in text fields. Keeping the format can still recompress
   a JPEG. Point users who need reversible JPEG to JPEG XL conversion to the existing
   lossless tool.

## Running the job

* Snapshot the paths in browser order. Reserve output names in that order, including
  collisions within the selection such as `trip.png` and `trip.tif` both becoming
  `trip.jpg`. Never replace an input. If a file appears after the preview, skip that
  output and report it. Keep the numbering stable across failures.
* Check headers and destinations on the work queue. Flag unreadable files, formats with
  no writer in keep-format mode and pictures beyond the whole-image save limit. Skip
  known multipage or animated inputs to avoid silently discarding pages or frames.
* Use the browser's file job progress and cancellation. Process one file at a time to
  bound memory. Share the core save path and write through a temporary file with
  replacement disabled. Cancel keeps finished copies and discards the unfinished one.
* Report written, skipped and failed counts with reasons per file. Leave the sources
  that still need attention selected. Offer to open the destination.

## Questions for review

* Should a size limit include the frame and shadow? That would suit sites with a hard
  limit. It would also require fitting the photo into the space left by the frame.
* Should the first version offer conversion to sRGB for sharing? Save As currently
  preserves the source space. Conversion would need to transform the pixels and embed
  the matching profile, including when camera metadata is removed.
* Are pixel widths enough for Frame, or should a border also scale with the short edge?

## Checks

Compare decoded outputs with individual Resize, Frame and Save As operations on the same
synthetic photos. Cover orientation, rounding, a skipped enlargement, transparency, ICC
and GPS removal. In a temporary folder, exercise duplicate stems, a destination created
after preview, a failed write and cancellation. Verify that every original is byte-for-byte
unchanged and that the report accounts for every selected file.
