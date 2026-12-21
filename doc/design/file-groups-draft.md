# File groups and camera RAW previews

Draft for review. A camera set to RAW + JPEG writes `P1010001.JPG` and `P1010001.RW2`, and an
editor may add `P1010001.RW2.pp3` or `P1010001.xmp`. They are one photo. Today the browser shows
only the JPEG: renaming, moving or trashing it leaves the others behind, unseen. Copy and paste
already carry any file, but what arrives beside the pictures is not shown either.

Two steps, in this order. Groups first, or every pair would appear twice once RAW files show.

## Groups

A group has two kinds of member:

* **Pictures:** the JPEG and the RAW, as equals. A RAW is not a sidecar, even while we cannot
  show it.
* **Companions:** files that mean nothing alone, such as `.xmp` and `.pp3`. The program carries
  them along and need not understand them.

**Which picture is shown is worked out, not stored:** the first that this build can read, the JPEG
before the RAW. This is the primary picture of the pair. No file operation depends on it, so nothing
about them changes when RAW previews arrive. A setting can then prefer the RAW.

**Joining RAW and JPEG is a choice,** View > Group RAW and JPEG, on at first. Turned off, each is a
photo of its own, with its own thumbnail, and file operations act on it alone. Companions stay with
their picture either way; one named by the stem only, `photo.xmp`, then goes with the RAW, as
editors write it for that.

### What belongs together

Only files of one folder, compared without regard to case.

| Rule | Beside `photo.RW2` or `file.png` |
| --- | --- |
| stem + extension | `photo.xmp` |
| whole name + extension | `photo.RW2.xmp`, `photo.RW2.pp3` |
| stem, `_` or `-`, the picture's extension + extension | `file_png.hdr`, `file-png.hdr` |

* The first two rules are built in for `.xmp` and `.pp3`. Further companion extensions, and the
  rule they follow, are a setting.
* A companion needs its picture in the folder. One without it is left alone and not shown.
  `.hdr` is also a picture format (Radiance), so the extension alone never decides.
* `photo.xmp` beside both `photo.jpg` and `photo.RW2` belongs to the group, `photo.RW2.xmp` to the
  RAW. The more exact rule wins.
* Pictures pair only as RAW with JPEG, or with JPEG XL when there is no JPEG, as one can be converted
  to the other. `trip.png` and `trip.tif` may be different pictures, and
  `photo_edit.jpg` is one of its own.
* Two RAW files of one stem, such as a DNG made from an RW2, or the ORI with the first of the shots an
  Olympus put together into a high resolution ORF, both join. Of two JPEGs, `photo.jpg` and
  `photo.jpeg`, only the first does, as hiding the other would look as if it was lost.

### What the user sees

* One thumbnail for a group, with a small badge: `RAW`, `XMP`, or `RAW +2`. Its tooltip and the
  details list every file.
* Counts say both when they differ: "12 photos, 31 files".
* A companion that changes or appears updates the badge, not the thumbnail.

### File operations

* **Copy, Cut, Copy To, Move To, Rename, Trash, Delete and dragging out act on the group.** The
  files are listed one by one on the clipboard, so a file manager pastes them all.
* **RAW Only and JPEG Only** are submenus with copy, trash and delete, as removing just the one or the
  other is common. Trash and delete pass over photos that do not have both. A part takes the sidecars
  named after it in full.
* **Pasting or dropping from elsewhere takes exactly what was given.** When the source folder holds
  more of the same group, a notice says how many files stayed behind. Nothing is added unasked.
* **A name is free only if it is free for the whole group.** Camera numbers repeat, and Keep Both
  now names each file by itself, so `P1010001 (1).JPG` can end up beside another photo's
  `P1010001.RW2`. Skip, Replace and Keep Both are to apply to the group.
* **Rename changes the stem only:** `file_png.hdr` becomes `new_png.hdr`. All names are checked
  before the first file is touched. If a picture fails, those already renamed are renamed back. A
  sidecar that fails is only reported.
* A RAW and its JPEG are moved and copied both or neither. A sidecar that fails stays where it is and
  is reported, without undoing the photo. Moving to another disk removes originals only after all
  the copying.
* Changing a JPEG in place (lossless turn, time, location) changes only the JPEG. The dialog says
  so when the group has a RAW.

### Where it fits

* `core/util/file_groups`: names in, groups out. No disk access and no Qt, so the rules are tested
  as tables.
* `BrowseContext` lists every file of the folder instead of filtering by extension, and groups them
  on the worker. `FileEntry` gets its other members.
* `file_operations` takes groups. `BatchExport` and batch rename use the same.

## RAW previews

Cameras store a finished JPEG in the RAW. Show that, without developing anything and without a new
library.

| Format | Structure | Files to try it on |
| --- | --- | --- |
| RW2 (Panasonic) | TIFF with its own magic number, JPEG in a tag; newer cameras have a second one of full size | G5, G80, G9 II, GF1 |
| ARW (Sony) | TIFF; newer cameras have a JPEG of full size | A6000, A7 V, RX10 V |
| RWL (Leica compacts) | an RW2 under another name | D-LUX (Typ 109) |
| RAF (Fujifilm) | own header pointing at the JPEG | X100V |
| NEF (Nikon), CR2 (Canon), PEF (Pentax), SR2 (Sony R1), SRW (Samsung), 3FR (Hasselblad), DNG | TIFF | D70, Z9, Z5 II, 5D, SL2, K-x, K-5 II, NX300, X2D II, GR IV, Leica |
| ORF (Olympus) | TIFF with its own magic number, the larger JPEG behind the maker note | OM-1, OM-5, PEN-F |
| CR3 (Canon) | boxes as in MP4: the full JPEG is a track, the tags three TIFF structures | R1, R8 II |
| CRW (older Canon) | heaps within heaps, without EXIF; only camera and date are taken | G6 |

Others built as a TIFF, such as NRW, go through the same reader, but are offered as readable only
once there are files to check them with.

* **The preview is sharp but smaller,** often 2 to 5 Mpx. The details give both sizes: "Preview
  1920 × 1440 of 4592 × 3448". The largest JPEG in the file is taken.
* **Orientation:** the preview may carry its own EXIF orientation, or only the RAW may. Use the
  preview's if it has one, otherwise the RAW's, never both. Each format is to be checked with an
  upright photo.
* **What was found:** Panasonic's smaller JPEG, 1920 pixels wide, has full EXIF, lens included. The G9 II
  adds one of full size without any, so it is described by the EXIF of the smaller. Sony's, 1616 × 1080,
  has none and takes the RAW's own tags. Fujifilm's, 4416 × 2944, has its
  own EXIF. None has black bars, so nothing is cropped.
* Directories may be anywhere: a Ricoh DNG has them after the picture data, 31 MB into the file. Only they
  and the values they point to are read, and put together into a block of EXIF.
* Some have no JPEG at all, as the RAW of a Leica Digilux 2, V-LUX 1 and D-LUX 3, and the DNG of a
  Blackmagic cinema camera. Only the JPEG beside them can be shown.
* The size of the photo is the one inside the sensor's borders, or DNG's crop, where the file tells it.
* The largest JPEG is told by its frame, not its length, and only a frame that can be shown counts: a DNG
  keeps the RAW data itself as a lossless JPEG.
* EXIF comes from the RAW, so Date Taken and the details work as for a JPEG.
* Reading is bounded: offsets and lengths are checked against the file, and only the preview is
  read, not the 20 to 60 MB around it.
* Editing starts from the preview. Save is not offered, as no RAW is ever written; Save As is.
* `core/formats/raw_preview` finds the JPEG and hands it to the JPEG source.

## Questions for review

* Should a RAW without a JPEG show before previews work, as a plain tile with its extension? It
  would make such files visible at once.
* When only the JPEG can be shown, should Trash name the RAW in a question, or is the badge and a
  notice enough? The trash can be undone, so this draft asks nothing.
* Is `.pp3` enough to start with, or are there other editors' files to list?

## Checks

Tables of names for every rule, including case, two RAW files and a companion without its picture.
In a temporary folder: a name taken by one member only, a rename that fails half way, a paste of
half a group. Previews are tested on small files the tests write themselves, upright and turned,
also cut short and with offsets outside the file. Real files stay out of the repository.

## Commits

1. Group rules in core, with their tests
2. Copy, move, rename and trash act on groups
3. The badge, the list of files, RAW Only and JPEG Only
4. Notice when a paste leaves part of a group behind
5. Reader of RW2 and ARW previews, with orientation and details
6. RAF
