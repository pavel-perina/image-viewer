# Batch Convert

Names and collisions are in `core/util/output_names.h` and `ui/files/batch_plan.h`, the job in
`core/edit/batch_edits.h` and `ui/files/batch_convert.h`, the dialog in `BatchConvertDialog.qml`.

Select photos in the browser and choose **Batch Convert…** in the Tools menu to write copies made with one set of
rules: size, grayscale, frame, format and name. The originals are only read. The dialog starts with
what was chosen last; named presets may come later.

| Choice | What it does |
| --- | --- |
| Folder | One field: a name is a subfolder beside the originals, `export` at first; a full path, or one from `~`, is any folder. Made if missing. |
| Name | A pattern, see below. |
| Resize | Off, long edge, short edge, fit in a box, or percent, each typed or picked from usual sizes. The ratio is kept, and **Don't enlarge** starts on. Sharpening as in Resize: none, standard or high. **Round to an exact ratio** starts on, see below. |
| Grayscale | Off at first. |
| Frame | Off at first; uses what [Frame](editing.md#frame-and-shadow) was last set to. |
| Format | Those of [Save As](saving.md#save-as) with their options, metadata and GPS included. |
| Convert to sRGB | On at first, unlike in Save As: the copies are mostly to share, and some sites and programs ignore profiles. |

Exposure, temperature and other adjustments are not here, as one value does not suit a mixed set.
Copying them between photos of one scene is [a thing of its own](plans.md#batch-processing).

A frame's shadow set to a transparent background gets white in JPEG, which has no transparency.
Elsewhere such pictures are put on mid gray, which nobody wants around a photo.

## Names

* The pattern is text with parts in braces: `{name}` (the original's, without extension), `{year}`,
  `{month}`, `{day}`, `{hour}`, `{minute}`, `{second}` and `{counter}`. Buttons insert them.
* The time is when the photo was taken, or the file's own time without EXIF, which the preview marks.
* The counter goes in the order of the browser, with a start and a least number of digits. A photo
  that cannot be named keeps its number, so that the rest do not move once it is mended.
* What Windows and memory cards refuse in names is refused on every system, as exports often go there.
  In the name of an original it becomes `_`.

## Collisions

* The dialog shows every new name before anything is written, and marks those that clash: with
  another of the batch (`a.png` and `a.tif` both becoming `a.jpg`, or two photos of one second), with
  a file in the folder, or with an original.
* Convert is disabled while any clash is left. A warning to click through would lose a photo sooner
  or later. **Add a number to names already taken** settles them all, as `name (1).jpg`.
* There is no way to replace files. One that appears while the job runs is left alone, and the
  picture is skipped and reported.
* Names that differ only in case clash on every system.

## How one picture is made

1. Its pixels are turned upright, always, by the EXIF orientation. Sizes are of the upright picture.
2. Resized once, as [Resize](editing.md#resize) does it, unless the size is the same already.
3. Turned gray, then framed at the final size, so a border of 10 pixels stays 10. The size chosen is
   that of the picture inside the frame.
4. Written once, by the rules of Save As for depth, transparency, profile and metadata.

## Exact ratios

Some cameras are a few pixels off their ratio: 5776 × 4336 is 0.09 % off 4:3, and gives 1440 × 1081.
A picture within 0.15 % of 4:3, 3:2, 5:4, 16:9 or 1:1, either way up, is resized to exactly that ratio.
A few rows or columns at the edges are cut off for it rather than the picture stretched. Wide screen
ratios are not in the list: no camera has them, and a crop made for one is right to the pixel already.
A picture not resized keeps all its pixels.

## The job

* One picture at a time, to bound memory. Progress and Cancel are those of every file job; Cancel
  keeps the files finished and leaves no half of the one stopped.
* A picture that fails is reported with the reason and the rest go on.
* The first page is converted of files with several, as in Save As, and the dialog says so.

## Left for later

Named presets, a frame in percent, a size that includes the frame, and renaming
files in place, which could use the same patterns.
