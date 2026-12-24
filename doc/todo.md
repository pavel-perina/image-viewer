# To do

Everything open, one line each, with where it is described. Order within a list is rough priority.
Remove a line when it is done.

## Next

- [ ] A memory limit that depends on the machine's memory ([bug 1](known-bugs.md))

## To settle on real photos

- [ ] What Tone reads a pixel's tone from, and its zones ([Adjust](design/adjust-colours.md))
- [ ] Colour by hue, for tungsten light and shadows on snow ([plans](design/plans.md#adjust-colours))

## Small

- [ ] The other [known bugs](known-bugs.md): names not in UTF-8, errors without the reason, attributes lost
      on saving, a test that fails under load
- [ ] File chooser: selecting several files, `~` in a typed name, typing to jump to a name, Move To and
      dropping files on its folder tree
- [ ] Halve levels of 16-bit colour, and straighten it, [in linear light](design/images.md#linear-light-when-and-when-not)
- [ ] [Photo styles](design/viewing.md) of newer Panasonics show no row, as their numbers are not known. Take one
      JPEG in each on a G9 II, in the menu's order, and read tag 0x0089. Missing: L.ClassicNeo, Flat,
      L.Monochrome S, LEICA Monochrome, Cinelike V2, REAL TIME LUT (with the LUT's name, 0x00F1) and MY PHOTO
      STYLE based on another than Standard. One of them, black and white, is 22. To confirm: Landscape is 5,
      our "Scenery". Perhaps show the grain of the monochrome ones too (0x00D2)
- [ ] Annotations: ask before shapes not applied are thrown away
- [ ] Adjust: keep the chosen colour table for the next image
- [ ] Make the file chooser's `OpenWith` only when it is first needed
- [ ] Remove Local tone from the code, [dropped](design/adjust-colours.md#local-tone-and-clarity); Clarity shares its base
- [ ] Icons have one colour: remove the second, green for the accent, from `ThemedIcon`, `IconButton`, their
      test and `assets/icons/README.md`, along with the next change of the style

## Larger, see [plans](design/plans.md)

- [ ] [Previews of camera RAW files](design/images.md#previews-of-camera-raw-files) not tried yet, such as DNG of phones; offer NRW
- [ ] [Batch Export](design/batch-export-draft.md) and batch rename
- [ ] Copy Adjustments, Paste Adjustments to the selected pictures (plans.md, Batch processing)
- [ ] Animation in GIF, WebP, AVIF and JPEG XL
- [ ] Folders in the thumbnail grid
- [ ] Adjust: a histogram that follows the edit, export as .cube, masks
- [ ] Adjust: a [Detail tab](design/adjustments-draft.md) with Sharpen and Texture
- [ ] Plugins

## Undecided

- [ ] A history of notices behind a small bell in the bar, coloured only while something unread
      is in it, once there are more kinds of them (jobs in the background, files that failed)

- [ ] The program's name. Then one folder name for settings and cache in place of
      `ImageViewer/Image Viewer`, moving the old settings or accepting their loss

## Low priority ideas

- [ ] [Compose screenshots for documentation](design/plans.md#compose-screenshots-for-documentation)
