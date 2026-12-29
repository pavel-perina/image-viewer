# Known bugs

Found by running the program on made-up images (good, truncated, bit-flipped, lying headers, a
very large PNG, odd file names and file kinds) under Xvfb, with the release and the
sanitizer builds, on 2026-12-03. Most serious first. Remove an entry when it is fixed.

## 1. A replaced file keeps only its permissions

`writeFileSafely` (`src/core/save/file_io.cpp`) puts a new file in place of the old one, which loses
the old one's owner, extended attributes and ACLs.

## 2. Files whose names are not UTF-8 are not listed

A file named with bytes that are not UTF-8 (`bad_utf8_\xff\xfe.jpg`, as from old archives or
Latin-1 disks) is missing from the thumbnails. `FolderListing` lists through `QDir`; the name
does not survive the round trip through `QString`, so the entry no longer matches a file and
is dropped. A Qt limit; showing such files greyed out would be better than hiding them.

## 3. The large view may stay loading for ever (not reproduced)

Twice, opening the 30000 × 30000 PNG left the spinner turning for good, with the processor
idle and the memory taken; the status bar knew the size. Four later tries, with the same
timing and with an empty home, drew it after about 13 seconds. Perhaps a race between the
preview and the large view decoding the same file; since 2026-12-07 they share one decoding,
so it may be gone.

## 4. Error messages without the reason

* An unreadable file shows "cannot open file", not that permission was refused.
* Starting with a path that does not exist (`/no/such/place`) shows "Cannot open place:
  cannot open file" rather than that it does not exist.
* The error is shown in a black frame of the previous image's size.

## 5. A test that fails under load

`BrowserPage.DoubleClickingAFolderLeavesItExpanded` failed once in five runs while the machine
was busy (load around 13), with the folder shown being `/dev` rather than the test's `inner`;
it passed in 18 later runs. It takes the folder's place in the tree once and clicks there
twice, while the tree may still be filling in the folders around it and moving rows.

## 6. Haze at full strength is generous with sunsets (a feature, mostly)

On a hazy sunset through a long lens, Haze near 100 can make the sky too bright, and Spare sky makes
it brighter still. The likely cause, from reading the code: the gain that keeps the picture's brightness
(`hazeGain`, `src/core/color/haze.cpp`) lifts the sky as much as the rest, though a sky near the
haze's colour was hardly darkened. Lower Exposure, or use less Haze. Bending that gain towards white,
as Area contrast does, may cure it.

## Fixed

* The memory limit was 8 GB of decoded pixels on every machine, so one large PNG made a machine
  with 8 GB swap. It now follows the physical memory (`src/core/util/memory_limits.h`).
* A geotagged TIFF showed no position, and saving to TIFF, as after a resize, dropped the EXIF.
  A TIFF page's EXIF is now read as one block, as a JPEG's, and written into a saved TIFF,
  without the MakerNote (`ExifDirectories::pageExif` and `addToTiff`).
* The colour table's texture called its window while the window was being destroyed, at quit
  (UBSan: member call on an object of type `QObject`, `src/ui/viewer/color_lut.cpp`). It now
  follows the window with a `QPointer`.
* A palette PNG with transparency was summed up as "16bit"; a palette now counts its index
  alone (`bitsPerPixel`, `src/core/metadata/image_details.cpp`).
* An image refused for its size read "Cannot read" under its thumbnail, as a damaged file
  does. Every refusal for size now gives `kTooLargeError` (`src/core/model/image_source.h`);
  the thumbnail provider remembers which thumbnails failed so, and the cell says "File too
  big" or "Invalid image file".
* Saving over a symbolic link replaced the link, not the file it led to, and a power cut just after
  saving could leave an empty file. The file behind the link is now replaced, once the new data is
  on the disk, and each save has a temporary file of its own.
* The original kept beside a symbolic link was a link to the same file, so a metadata edit, which
  wrote through the link, lost it. `keepOriginal` now keeps the file itself.
