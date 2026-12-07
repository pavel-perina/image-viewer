# Known bugs

Found by running the program on made-up images (good, truncated, bit-flipped, lying headers, a
very large PNG, odd file names and file kinds) under Xvfb, with the release and the
sanitizer builds, on 2026-12-03. Most serious first. Remove an entry when it is fixed.

## 1. The memory limit does not know the machine

A 2.7 MB PNG of 30000 × 30000 pixels decodes to 3.6 GB, and the overviews add 1.2 GB. Such
pictures are real and should open, and the memory stays taken on going back to the thumbnails
because the preview shows the same picture. But the limit of 8 GB of decoded pixels
(`kMaxDecodedBytes`, `src/core/model/whole_image_source.cpp`, and the JPEG and TIFF sources)
is the same on every machine: with 8 GB of memory one such file is enough to swap or be killed,
while a machine with 64 GB refuses what it could hold.

Likely fix: a limit that depends on the physical memory.

## 2. Saving over a symbolic link replaces the link

`writeFileSafely` (`src/core/save/file_io.cpp`) writes a temporary file and renames it over
the path. When the path is a symbolic link, the link becomes a regular file and the file it
pointed to is not changed. From reading the same function:

* The temporary file is not flushed to disk (`fsync`) before the rename, nor is the folder
  after it. After a power cut just after saving, file systems other than ext4 (exFAT on
  memory cards, btrfs, xfs) may leave an empty file in place of the picture.
* The temporary name `.<name>.part` is fixed, so two saves of the same file at once (two
  tabs) would write the same temporary file.
* Only the permissions are kept, not the owner, extended attributes or ACLs.

## 3. Files whose names are not UTF-8 are not listed

A file named with bytes that are not UTF-8 (`bad_utf8_\xff\xfe.jpg`, as from old archives or
Latin-1 disks) is missing from the thumbnails. `FolderListing` lists through `QDir`; the name
does not survive the round trip through `QString`, so the entry no longer matches a file and
is dropped. A Qt limit; showing such files greyed out would be better than hiding them.

## 4. The large view may stay loading for ever (not reproduced)

Twice, opening the 30000 × 30000 PNG left the spinner turning for good, with the processor
idle and the memory taken; the status bar knew the size. Four later tries, with the same
timing and with an empty home, drew it after about 13 seconds. Perhaps a race between the
preview and the large view decoding the same file; since 2026-12-07 they share one decoding,
so it may be gone.

## 5. Error messages without the reason

* An unreadable file shows "cannot open file", not that permission was refused.
* Starting with a path that does not exist (`/no/such/place`) shows "Cannot open place:
  cannot open file" rather than that it does not exist.
* The error is shown in a black frame of the previous image's size.

## 6. A test that fails under load

`BrowserPage.DoubleClickingAFolderLeavesItExpanded` failed once in five runs while the machine
was busy (load around 13), with the folder shown being `/dev` rather than the test's `inner`;
it passed in 18 later runs. It takes the folder's place in the tree once and clicks there
twice, while the tree may still be filling in the folders around it and moving rows.

## Fixed

* The colour table's texture called its window while the window was being destroyed, at quit
  (UBSan: member call on an object of type `QObject`, `src/ui/viewer/color_lut.cpp`). It now
  follows the window with a `QPointer`.
* A palette PNG with transparency was summed up as "16bit"; a palette now counts its index
  alone (`bitsPerPixel`, `src/core/metadata/image_details.cpp`).
* An image refused for its size read "Cannot read" under its thumbnail, as a damaged file
  does. Every refusal for size now gives `kTooLargeError` (`src/core/model/image_source.h`);
  the thumbnail provider remembers which thumbnails failed so, and the cell says "File too
  big" or "Invalid image file".
