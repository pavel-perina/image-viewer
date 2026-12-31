# Changelog

What each version brought to the person using the program. Smaller fixes, tests and work inside the
code are left to the git history.

## 0.8.0 (2026-12-30)

**Black and White**

* A panel of its own, with Shift+A: colour filters, or eight colours made lighter or darker, also by
  dragging on the picture, with exposure and tone, Clarity and Haze.
* Area contrast brings hills out of fog and clouds out of the sky. Dark areas and Light areas make
  whole parts of a picture lighter or darker, such as a street under a bright sky.

**Batch Convert**

* Writes copies of the selected photos by one set of rules: name pattern, size, sharpening, grayscale,
  frame and format. Names that clash are shown before anything is written, and nothing is replaced.

**Graphs and colours**

* The histogram and the graph of exposure and tone have numbers, and under them two strips of gray: what
  goes in, over what comes out.
* The histogram's blue looks blue.
* The probe gives OKLCH too, as CSS writes it.
* Clarity, Area contrast and Haze follow their sliders about three times faster on large photos.

**Saving**

* Save As can convert to sRGB, and reduce PNG, TIFF and lossless JPEG XL to 8 bits.
* You can go on to another picture while an edited one is being saved, and Cancel now stops a save.
* Fixes edits that were lost when made during a save, and on Windows a save that failed while the
  picture's thumbnail was being read.

**The rest**

* The mouse wheel scrolls thumbnails by whole rows, in a short glide.
* Fill Window in the View menu fits the short side of the picture.
* The status bar tells how many files in the folder are not shown.
* The RAW of a photo can be opened with another program.
* Enter saves in the options of Save As, and presses OK in Resize and About.
* The largest picture that opens depends on the computer's memory, rather than being the same everywhere.
* The info panel shows the white balance mode and temperature of Panasonic cameras, and names more of
  their photo styles.
* Fixes a crash that could happen when a picture was closed while Clarity or Haze was being prepared, and
  the load on the processor while the folder tree showed a folder that changes often.

## 0.7.0 (2026-12-24)

**Camera RAW and groups of files**

* RAW files show the JPEG the camera stored in them: Canon, Nikon, Sony, Fujifilm, Panasonic, Olympus,
  Pentax, Leica, Samsung and others. The size is marked when the preview is smaller than the photo.
* A photo's RAW, JPEG and sidecars are shown as one, and copied, moved, renamed and trashed together.
  The RAW or the JPEG can still be handled alone, and grouping can be turned off.

**Judging a picture**

* While colours are adjusted or pictures compared, the picture can lie on black, gray or white, with
  a margin, a line and a soft shadow around it.
* Selected files are compared in the same three ways as before and after: one picture, split by a
  line, or side by side, which stacks the pictures where that shows them larger.

**Sharper and truer colours**

* Reduced pictures have lighter halos around strong edges in the dark. Resize offers no, standard or
  high sharpening, and reduces 16-bit colour in linear light.
* Fixes a picture that could be shown lighter than it is after a 16-bit or HDR one.

**The rest**

* Sort by the date taken, and set a file's date to it.
* The info panel names the look a Fujifilm or Panasonic camera gave its JPEG.
* Thumbnails of JPEGs from cameras are made about twice as fast. Those stored by earlier versions
  are made again when their folder is next opened.

## 0.6.0 (2026-12-19)

**Adjust Colours**

* Clarity strengthens or softens local contrast, without halos along edges.
* Haze takes haze away, or adds it, and can spare the sky.
* Raising Exposure rolls the lights off into white instead of cutting them off.
* Strong colours always keep their hue at the end of the range; the option to clip them is gone.
* 16-bit, HDR and wide-gamut pictures are previewed as applying will make them, and lowering
  Exposure brings back detail past white where the file holds it.

**Viewing and the rest**

* HDR pictures with a colour profile open at their own brightness, without Auto Contrast.
* Zoom and place stay while stepping through compared pictures.
* Interface brightness in the Appearance settings; refreshed sliders, check boxes and fields.

## 0.5.1 (2026-12-14)

* Fixes the build of the AppImage. Otherwise the same as 0.5.0.

## 0.5.0 (2026-12-14)

* Compare several pictures with a favourite, split by a line or side by side, lined up by hand where
  they differ, with the focal length and exposure of each.
* Before and After can be shown side by side too.
* Transparency is shown in TIFFs and thumbnails, and saved in TIFFs.
* TIFFs keep their EXIF and pixel density when saved.
* Copy, cut and paste files in the file chooser.

## 0.4.0 (2026-12-05)

* Exposure and tone are set in stops, under a graph of the curve they make. They replace brightness,
  contrast, midtones and Levels.
* A command palette, with Ctrl+Shift+P or F1.
* Touchpad swipes coast on, as in a browser.
* The file chooser's list has a menu: Open With, rename, trash, new folder, hidden folders.
* The program asks before closing while files are being worked on.

## 0.3.0 (2026-11-29)

* Edit the metadata of photos without touching the picture: capture time, time zone and position.
* Add positions to photos from a GPX track, drawn beside them.
* Open With, to choose another program.
* The original of a file edited in place is kept.
* The capture time is shown in the browser's preview, and the software and white balance in the details.

## 0.2.0 (2026-11-25)

* Filter thumbnails and the file chooser's list by typing, with fzf's marks.
* Pick colour tables by name from a folder.
* Make, rename and trash folders in the file chooser.
* Square thumbnail sizes, and a setting for what Esc does in the viewer.
* On Windows, the program is offered in Open with and Default apps.

## 0.1.0 (2026-11-21)

The first public release, for Linux (AppImage) and Windows.

* Browser with a folder tree, thumbnails kept on disk, and file operations.
* Viewer for JPEG, PNG, TIFF, WebP, AVIF, JPEG XL, BMP, GIF, TGA and Netpbm, colour managed, with sharp
  resampling and high bit depths.
* Crop, resize, rotate, straighten, frame and grayscale, with undo; lossless rotation of JPEGs.
* Adjust Colours with white balance, vibrance and `.cube` colour tables, previewed on the GPU.
* Annotations: lines, arrows, shapes, text, numbered points and pixelated boxes.
* Image strips, Before and After, histogram, and a colour probe.
