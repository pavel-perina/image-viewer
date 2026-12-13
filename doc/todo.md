# To do

Everything open, one line each, with where it is described. Order within a list is rough priority.
Remove a line when it is done.

## Next

- [ ] A memory limit that depends on the machine's memory ([bug 1](known-bugs.md))
- [ ] Leave the Qt Quick styles that are not used (FluentWinUI3, Imagine, Material, Universal) out of the
      AppImage and the Windows installer: about 22 MB unpacked in the AppImage
- [ ] Try the Windows build with zlib-ng, from clean build folders ([building](building-windows.md))
- [ ] Try file operations, drag and drop and the rest [never run on Windows](building-windows.md)

## To settle on real photos

- [ ] What Tone reads a pixel's tone from, and its zones ([Adjust](design/adjust-colours.md))
- [ ] Colour by hue, for tungsten light and shadows on snow ([plans](design/plans.md#adjust-colours))

## Small

- [ ] The other [known bugs](known-bugs.md): names not in UTF-8, errors without the reason, attributes lost
      on saving, a test that fails under load
- [ ] Saved TIFFs lack XResolution and YResolution, and exiftool counts Deflate as not baseline TIFF
- [ ] File chooser: selecting several files, `~` in a typed name, typing to jump to a name, Move To and
      dropping files on its folder tree
- [ ] Annotations: ask before shapes not applied are thrown away
- [ ] Adjust: keep the chosen colour table for the next image
- [ ] Make the file chooser's `OpenWith` only when it is first needed
- [ ] `doc/images/adjust.webp` is not used
- [ ] Icons have one colour: remove the second, green for the accent, from `ThemedIcon`, `IconButton`, their
      test and `assets/icons/README.md`, along with the next change of the style

## Larger, see [plans](design/plans.md)

- [ ] Previews of camera RAW files
- [ ] Batch processing: resize, convert, rename
- [ ] Animation in GIF, WebP, AVIF and JPEG XL
- [ ] A neutral gray surround for editing, and the final appearance
- [ ] Sorting by the date taken; folders in the thumbnail grid
- [ ] Adjust: a histogram that follows the edit, export as .cube, local tone, masks
- [ ] Plugins

## Undecided

- [ ] The program's name. Then one folder name for settings and cache in place of
      `ImageViewer/Image Viewer`, moving the old settings or accepting their loss
