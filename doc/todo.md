# To do

Everything open, one line each, with where it is described. Order within a list is rough priority.
Remove a line when it is done.

## Next

- [ ] A memory limit that depends on the machine's memory ([bug 1](known-bugs.md))
- [ ] Try file operations, drag and drop and the rest [never run on Windows](building-windows.md)

## To settle on real photos

- [ ] What Tone reads a pixel's tone from, and its zones ([Adjust](design/adjust-colours.md))
- [ ] Try the hidden Local slider of Adjust on photos, find it a clearer name, and show it
- [ ] Colour by hue, for tungsten light and shadows on snow ([plans](design/plans.md#adjust-colours))

## Small

- [ ] The other [known bugs](known-bugs.md): names not in UTF-8, errors without the reason, attributes lost
      on saving, a test that fails under load
- [ ] File chooser: selecting several files, `~` in a typed name, typing to jump to a name, Move To and
      dropping files on its folder tree
- [ ] Annotations: ask before shapes not applied are thrown away
- [ ] Adjust: keep the chosen colour table for the next image
- [ ] Make the file chooser's `OpenWith` only when it is first needed
- [ ] `doc/images/adjust.webp` is not used
- [ ] Icons have one colour: remove the second, green for the accent, from `ThemedIcon`, `IconButton`, their
      test and `assets/icons/README.md`, along with the next change of the style

## Larger, see [plans](design/plans.md)

- [ ] Previews of camera RAW files not tried yet, such as SRW and DNG of phones
- [ ] [Batch Export](design/batch-export-draft.md) and batch rename
- [ ] Copy Adjustments, Paste Adjustments to the selected pictures (plans.md, Batch processing)
- [ ] Animation in GIF, WebP, AVIF and JPEG XL
- [ ] The view while editing: its own tool bar, side by side by shape, a surround to choose (plans.md)
- [ ] Folders in the thumbnail grid
- [ ] Adjust: a histogram that follows the edit, export as .cube, local tone, masks
- [ ] Add a [Detail tab](design/adjustments-draft.md) for sharpening and local contrast
- [ ] Plugins

## Undecided

- [ ] A history of notices behind a small bell in the bar, coloured only while something unread
      is in it, once there are more kinds of them (jobs in the background, files that failed)

- [ ] The program's name. Then one folder name for settings and cache in place of
      `ImageViewer/Image Viewer`, moving the old settings or accepting their loss

## Low priority ideas

- [ ] [Compose screenshots for documentation](design/plans.md#compose-screenshots-for-documentation)
