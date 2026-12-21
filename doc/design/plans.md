# Plans

Thought through, not built, and none of it promised. The short list of everything open is
[todo.md](../todo.md). When something is built, what holds moves to the file of its area and goes from
here.

## Appearance

* A dark and a less dark look, and perhaps the system's accent colour.
* **The surround of the picture:** either the whole room for the picture on the dark gray of now, or a
  margin of about a centimetre around it, from the screen's real size, in black, middle gray or
  white, so that enough of the surround lies around the picture to judge it against. Middle gray is
  the one for editing. Against black a picture looks lighter and more contrasty than it is (ISO 3664
  and ISO 12646 answer with a neutral gray), so exposure set there comes out too dark and flat. The panels stay dark, not lighter than the surround.

## Formats

* **Camera RAW,** first only the embedded preview and EXIF. Most (DNG, CR2, NEF, ARW, ORF, PEF, SRW, RW2)
  are TIFF structures with a large JPEG, which our readers can mostly reach, though some keep it in a
  maker note. CR3 and RAF need small readers of their own. The preview is often smaller than the
  sensor, and the details should say so. Developing the raw data would need LibRaw (LGPL or CDDL) and
  colour work of its own: much later, if at all.
* Animation in GIF, WebP, AVIF, JPEG XL. Now the first frame is shown.
* PCX, on the decompression the other old formats share.
* HEIF/HEIC via WIC on Windows
* SVG support

## Browser

* Folders in the grid too, each drawn with a few thumbnails of what is in it.
* Options to show more than images: video, raw and all files.
* Sorting by rating, which needs it read in the background, as the date taken is.
* Possibly two panels side by side, as file managers have. File icons depend on the system, so they
  belong in an optional layer, as would finding the monitor's profile.
* Possibly tabs for browsing multiple folders

## Batch processing

* [Batch Export](batch-export-draft.md) makes copies of the selection with one set of rules for
  size, optional frame, format, metadata and naming. Renaming originals is a separate file operation.
* **Copy Adjustments and Paste Adjustments.** Copy takes the adjustments of the picture
  shown; Paste applies them to the selected thumbnails and saves each by a rule chosen once:
  overwrite, or a suffix, or another folder. A series shot together then looks alike.
* **Copy Adjustments carries resolved values only.** Whatever is measured from a picture is measured once and
  kept, never measured again per picture, or pictures of one series would drift apart: the display
  range of Auto contrast, a white balance from Pick gray, the radius found by Sharpen's Auto, the
  airlight of Haze. Per-pixel adjustments then give the same output for the same input in every
  picture.
* Local filters (Clarity, Local tone, Haze's transmission) still depend on each picture's content,
  so where two pictures overlap they differ slightly even with the same values. Paste says so when
  the copied adjustments include them.

## Adjust Colours

The [Adjustments draft](adjustments-draft.md) keeps the current panel as the Colour tab and
adds a Detail tab for sharpening and local contrast. Both share one preview and one undo step.

Each can be built alone, in about this order. What exists is in [adjust-colours.md](adjust-colours.md).

* **The info panel's histogram follows the edit,** and shows the original while Original is held. The
  preview is on the GPU and gives none, so `ColorEdit` runs on the histogram's reduced level through
  the work queue, on about a quarter of a megapixel while a slider is dragged.
* **Colour by hue,** for light that one white balance cannot suit, such as tungsten, which lacks blue, or
  shadows on snow, which have too much: an adjustment for a range of hues, perhaps limited by chroma
  too, or a separate balance for shadows and highlights. To be tried on photos first.
* **Export as .cube:** the edit as a 33-point table, computed in floats. It expects the RGB of the
  picture it was made on, and says so in its title. Parts that depend on the place are left out.
* **Automatic white balance,** as a suggestion that sets the controls, never applied unasked. To try
  first: a power mean over pixels already nearly neutral in Oklab.
* **A free curve,** when something is missing that Tone does not do: an output range, or data in a small
  part of its range. One curve on R, G and B as stored, after Tone, where the stage already is; a
  monotonic spline; points that can be typed; behind it the histogram of its input.
* **Local tone:** Highlights and Shadows that keep the texture inside their zone, by reading the gain from
  the pixel's surroundings. An edge-keeping guided filter on log luminance (He, Sun and Tang, 2010) at
  a working size set by the radius, the same in the preview and in Apply; radius 0 gives the global
  curve. Adjust would then no longer change each pixel alone, which is to be decided first.
* **Masks and a second set of adjustments,** applied to what the first set gave and mixed by the mask in
  linear light, in one pass. Geometric masks are signed distances (a line, an ellipse) with a feather,
  in numbers relative to the picture's size, so a gradient filter and a vignette need no tools of
  their own. Later masks: by luminance or colour, refined along edges, painted.
* **Control points,** a kind of mask that needs no drawing: a point with a radius and a feather acts on
  the pixels around it that resemble, in Oklab, the colour and light under it, so sky around a tree is
  changed and the tree is not. The mask is refined along edges by the guided filter of Clarity, made on
  the grid in Restore, and each point carries its own exposure, contrast, Clarity and saturation,
  mixed in linear light by its weight. Behaviour taken from black-and-white plugins; ours throughout.

## Editing

* **Straighten:** an amount below 100 % for verticals; mapping a chosen quadrilateral to a rectangle; the
  level some cameras store as a starting point.
* **Annotations:** polygons and freehand strokes, which the shape model already has; a marker for dark
  pictures; asking before shapes not applied are thrown away; a direction for the shadow.
* **Measurement,** on the shapes of annotations.
* **The strip builder:** names under the pictures, and a contact sheet, which its layout can already wrap.
* **The edit list:** results kept as checkpoints under a memory limit, so that undo need not replay all;
  repeating the last edit; saving a JPEG without loss when its edits are only turns, flips and crops.
* **The view while editing:** while a tool is open, the tool bar holds only what helps to judge the
  result, as the other tools cannot be started then anyway, in two groups of their own, each with
  its actions: how to compare (one picture, the line between before and after, side by side,
  Original while held, with one picture only) and how the picture is shown (the surround, the
  frame). Fit and 1:1 stay. The menus stay as they are. The bar stays where the tool bar is, so it
  covers nothing and the window keeps its layout. Later the second group may go to a menu that slides
  out, and the buttons over a comparison of files, which now cover the picture, to the bar.
* **Made to be reused:** the comparison is one component for before and after and for files, and the
  stage of one picture another; in the end the viewer too, once its surface takes its settings from
  outside.
* **A fainter line between before and after,** to try: more transparent, so that it hides less of the
  picture where both meet, while its handle stays easy to find.
* **Side by side by shape:** the two pictures next to each other or one over the other, whichever shows
  them larger. A rule in C++, for comparing files too.
* **The frame,** with the margin only: a line of 0 to a few pixels right around the picture, white,
  or black on white, as a white to compare with; and a faint shadow, or none, as the strip builder
  draws one. In the code both are numbers; what the panel offers is to be seen.
* **Open: transparency with a margin.** The squares of Viewing, or the chosen surround showing through
  where the picture is transparent, as an icon will look on a page of that colour.
* **Photos against small pictures:** the margin, the surround and the frame are for editing photos,
  and viewing stays as it is, so that icons and parts of screenshots are not framed. Chosen by the mode,
  not guessed from the picture, which would sometimes guess wrong.
* Images too large to be held whole can only be viewed until editing works tile by tile. Saving over a
  file with more pages or levels would have to keep them; now it goes to Save As.

## Metadata blocks

* Metadata kept as blocks: a schema name, the original bytes, and entries for display with tree paths as
  keys, such as `ome:Pixels/PhysicalSizeX`. XMP, OME-TIFF and others are then added without changes
  elsewhere. Blocks attach to the file and to each page. XML could use pugixml (MIT).
* Saving writes the original bytes back, so what the program cannot interpret survives. Decoders would
  have to keep it: now TIFF reads only the tags it names, JPEG keeps APP1 and APP2, PNG the EXIF chunk
  and the XMP text.
* A normalised layer answers what several blocks may hold (rating, capture time, physical pixel size),
  with fixed rules for which wins. It is read in the background without decoding pixels.

## TIFFs

* Open/extract OME-TIFF XML as a text
* Extract images from multipage tiff
* Shift+wheel/arrows for prev-next page.
* Possibly extract metadata such as Physical pixel size (derived field of view), z, channel, time
* For OME-TIFF (also webp, jxl, ...) add slider(s) with channel, time, z-index

## Images without a file

* Screenshots and scans as documents with no path, named "Untitled 1" and unsaved until saved, outside
  the folder's grid. The picture is written to the cache folder on arrival, so that the next start can
  recover it. Pasting stays as it is: it writes a file at once.
* Screenshots come from the XDG portal or Windows, scans from SANE or WIA. Check SANE's licence first.

## Plugins

For extensibility, and so that filters and formats can be prototyped without rebuilding the program.

* A versioned C API loaded at run time, with no C++ library or Qt types across it. Each plugin exports
  one init function that checks the version and registers what it provides. They load once, on a
  worker, only from folders the user sets, and run inside the process.
* **Filters** declare their parameters, one pixel format and how many neighbouring pixels they need. The
  host builds the interface, converts the pixels, and the edit list stores the values. A filter may say
  whether it applies to an image, and read metadata by key. Built-in filters use the same API, so it
  stays honest. Tools that change the size or draw on the image are not filters.
* **Metadata interpreters** explain blocks the program keeps but cannot read: they name a TIFF tag, XMP
  namespace, PNG chunk or JPEG marker, get its bytes and return entries. They only read.
* **Decoders** map onto `ImageSource`, and add extensions and metadata blocks.
* Commands on a selection of files are built in first; an API can be cut from them once several exist.

## Low priority ideas

### Shadows with texture and colour

For the Detail tab, if it turns out to be missing on photos:

* **Local contrast by zone:** detail raised in the shadows, midtones or lights alone, so that shadows
  get texture back while a sky stays smooth. Clarity's base, weighted by the zones of Tone.
* **Saturation by tone:** dark colours look less saturated than they are, so lifted shadows can look
  dull though their RGB ratios are kept. A gain on chroma weighted by the tone, apart from Vibrance
  and Saturation, which act on all tones alike.

### Compose screenshots for documentation

A manual often needs one illustration showing a window, a detail from another screenshot
and a line connecting the two. Image Strip handles a row or column. Placing the detail over
an unused corner of the window and lining up two controls to the pixel still takes a trip
to a drawing program. Even a small rescale blurs the text and one-pixel rules.

* Paste a screen region or a captured window onto a canvas, or drop in files. Keep each
  picture movable and separately croppable until applied. Use the existing annotations
  for lines, arrows and labels. Fit the canvas to the result and copy it or save as PNG.
* Keep original pixels at integer positions. Nudge by one pixel with the arrow keys or
  ten with Shift, snap to edges and centres, and show a pixel grid at high zoom.
* A Windows screenshot can carry bits of the desktop around rounded corners and through
  a translucent one-pixel side border. They show up as a fringe on a different background.
  Let the user crop away the old shadow, set a corner radius to make an antialiased alpha
  mask and redraw the thin border in a sampled colour. Frame can then give all the windows
  in a manual the same shadow.
