# Changelog

What each version brought to the person using the program. Smaller fixes, tests and work inside the
code are left to the git history.

## 0.6.0 (2026-12-19)

**Adjust Colours**

* Clarity strengthens or softens local contrast, without halos along edges.
* Local makes the tone sliders follow the surroundings, so shadows can be lifted while texture stays.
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
