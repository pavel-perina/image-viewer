# Looking at a picture

The large view and the preview, and what they show beside the picture.

## The large view and the preview

* The browser and large view are two pages sharing one `BrowseContext`, each with its own
  `ImageView`. A page's view loads only while the page is active.
* The two views share the opened file (`SharedImage`, 2026-12-07), so going from one to the other
  takes the decoded picture and its smaller levels along: a PNG of 12000 x 12000 took 2 s to
  decode again at each switch, and now 2 ms. It is shared for as long as some view wants the
  file, so no more than the picture shown is kept; with the preview collapsed nothing wants it
  while browsing, and it is decoded again. A view opens the file anew when its time or size
  changed, so what was decoded is never shown stale.
* Decoding that the views share stops when no view wants the file, not when the view that
  started it leaves: switching half way waits for the rest. A view lets go of its file only
  after the event being handled, as the two views change in either order. Whoever reads on after
  that, such as a save, decodes on its own. A view being destroyed interrupts shared decoding,
  as it has to wait for its tasks, and closing the program must not wait for a large picture.

## Wheel and zoom

* In the large view the wheel moves between images and Ctrl+wheel zooms. The preview has no other
  use for the wheel, so there it keeps zooming, which also works with Ctrl.
* Zoom goes by steps on one ladder, three to a doubling (2^(k/3), x1.26 each), through 25, 50,
  100, 200 and 400% exactly: + and - and a wheel's notch (`zoomStep` in core). From a zoom
  between rungs, as fitting leaves it, a step goes to the next rung.
* **Fill Window,** in the View menu without a key, fits the short side and lets the long one run over the
  edge, enlarging a small picture as Fit does. It is a mode, as Fit is: it holds on resizing the window
  and for the next pictures, each starting in its middle, until the zoom is changed.
* A touchpad zooms smoothly, a doubling for a swipe of three notches' worth, and holds at 25,
  50, 100, 200 and 400% for a tenth of a doubling on each side (`detentZoom`), with the rest of
  the way stretched so that the zoom never jumps. Steps made it easy to land on those but lost
  the smoothness; smooth alone made them hard to land on. It is told from a wheel by the device
  the system names, or by the phases and pixel distances of its scrolls, which wheels do not
  send.

## Viewer handles

* Handles over a zoomed image show the part in view as fractions of the image, so pixels
  1000-2000 of 4000 give a handle from 25% to 50%. They are at least 32 pixels long.
* They are light with a dark edge rather than from the colour scheme, as they lie on the image.
* They show while the image pans or zooms and fade about half a second after it stops, so that a
  static image has nothing over it.
* They only indicate and take no mouse input. The image itself can be dragged, and a draggable
  strip at the right edge would conflict with the panel that appears there in full screen.

Holding the left button on an image that is shown whole and reduced shows that place at 100%, and
releasing returns to the view as it was: a fitted image fits the window as it is by then, and an
image that has changed in the meantime keeps its own view. Otherwise the cursor is a hand if there
is anything to pan to. An image enlarged or at 100% and shown whole has neither, as holding would
change nothing useful. The first press of a double click does this too, for that moment.

## Histogram and details

* A histogram measures the file's values, not what is on screen, with 256 or 65536 bins,
  or 4096 for float. Gray or RGB is decided from the pixels, so a gray image stored as RGB
  gets a gray histogram.
* It is measured on the smallest level with at least a megapixel, staying below 16
  megapixels if it can, so its cost does not grow with the image. Reduced levels soften
  extremes, so clipping can look slightly lower than it is. The panel says which level.
* Its colours are chosen in Helmlab's GenSpace: the three channels share one lightness and chroma, the overlaps a
  lighter one, each with the hue of its pure colour. A blue with equal red and green looked purple.
  `tools/histogram_colours.py` shows them.
* The axis is in the file's values, not in EV as Tone's graph is: here one asks what is stored. The two
  strips under it (`graph_axis`, shared with that graph) are the value as stored over how it is shown, which
  differ with Auto Contrast; the colour profile is left out of them. With Fit range, strips and numbers cover
  only the part shown. Whole numbers are marked at powers of two, floats at round decimals.
* `HistogramView` is a plain item with no knowledge of images, so other views can reuse it.
* `SubimageInfo` carries how a page is stored and its EXIF, because both can differ per page.
  `describeImage` turns them into text in core, so it needs no Qt and is easy to test.
* The dimensions of a camera RAW's preview are in the colour of warnings when it is smaller than the
  photo, as its sharpness then says nothing of the photo's. Only the colour: it is not a fault.
* EXIF comes from our own small reader for JPEG and from libtiff for TIFF.
* The white-balance row prefers a recognised EXIF LightSource name (such as Cloudy),
  falling back to Auto or Manual when the source is absent, unknown or unrecognised.
  The named source is more useful than repeating Manual beside a preset. Software appears
  under Image, since it can name camera firmware or an editor. Both come from EXIF/TIFF;
  absent software and white-balance information leave no empty rows (2026-11-28).
* White balance is the camera's own name for it where a Panasonic's maker note gives one, with the
  temperature it settled on: "Auto (warm), 3100 K". EXIF itself knows only auto and manual. AWBc and
  AWBw are 19 and 20 there; 20 was found with three shots of one scene on a G9 II. Cameras up to about
  2013 keep one temperature whatever the light, so it is shown from version 0145 of the maker note on
  (GX7; a G6 has 0144), or when set by hand for the photo. The green gain does not tell them apart.
* Film simulation is the look a Fujifilm camera gave its JPEG, under the camera's own name for it, read
  from the maker note. It only says what the file holds: the program has no such looks to apply, and
  a RAW keeps its colours whatever it says. The standard one, Provia, and a number not known give
  no row.
* Photo style is the same of a Panasonic, whose older cameras call it film mode. The standard one
  gives no row. One of the user's own is named as in the camera (tag 0x00D5, found on a G9 II; older
  ones do not tell it from the standard one), followed by the look it is made from, unless standard.
  V-Log with a colour table is shown as Real Time LUT, as in the camera's menu, with the table's name.
* The GPS position, from our reader only, so not yet for TIFF, shows under Location as
  degrees with five decimals, about a metre. It is kept only when latitude, longitude and
  their hemispheres are all present and in range. The coordinates open GeoHack, the page
  Wikipedia uses for coordinates, which lists OpenStreetMap, Mapy.com, Google Maps,
  topographic and national maps to choose from, instead of the viewer picking one service.
  Opening a link sends the position to that site, and only on a click.

## The surround

* Where the look of a picture is judged, in Adjust and while pictures are compared, it can be shown
  on black, middle gray (L* 50) or white with a margin of about a centimetre, from the screen's real
  size, so that enough of the surround lies around it to judge it against; or on the whole room, the
  first choice. View > Surround chooses, remembered. Viewing has it only with View > Surround > Also
  While Viewing, as icons and parts of screenshots are better without a frame, and the choice is by
  mode, not guessed from the picture. The tools of shape (Crop, Straighten, Annotate, Resize) and
  Probe never have it: they judge no colour, and the margin would take their room and push the grips
  at the picture's edge inward. Against black a picture
  looks lighter and more contrasty than it is (ISO 3664 and ISO 12646 answer with a neutral gray), so
  exposure set there comes out too dark and flat.
* The margin is kept only while the picture is fitted (`Viewport::setFitMargin`): zoomed in, it
  still uses the whole view. Around it a line of so many pixels, white or black on white, as a white
  to compare with, and a light shadow outside the line, a quarter dark next to it and gone in 7
  pixels, lighter at the corners as a blurred rectangle is (`Theme.pictureShadowDarkness`), so that it
  lifts the picture without a dark band around it. Both are one small texture drawn in eight parts,
  the sides stretched (`PictureEdge`), and both are drawn from where the view says the picture is
  (`ImageView.imageRect`). The panel will offer what turns out to be liked.

* **The bar while editing:** while a tool is open, the window's bar holds no other tools, which
  cannot be started then anyway, only the zoom. In Adjust it holds what helps to judge the
  result: how before and after are compared
  (one picture, over each other, side by side, of which one always holds, and Original while held,
  with one picture), and what
  the picture is shown on (the surround from a menu, the line and the shadow, offered with a margin).
  Zoom and full screen stay. They are two groups apart, `CompareModeButtons` and `SurroundButtons`,
  each knowing only what it acts on, so that either can go elsewhere, such as a menu that slides out.
  The buttons over the picture for before and after are not shown then, as the bar has them.

## Comparing

* Two pictures of the same size are shown one each side of a vertical line that can be
  dragged: Before and After (B, a button of the tool bar) for an edited image, and View > Compare
  Selected for two or more images chosen in the browser, its name saying that they are to be
  selected first. Holding O, or the toolbar's Original, shows the picture before editing alone
  while held.
* How to compare is the same three buttons everywhere (`CompareModeButtons`): one picture, over
  each other, side by side, of which one always holds. In Adjust they are in the bar, over a
  comparison in the buttons over the right picture. One for before and after ends it; for files it
  shows the candidate alone, named, to step through the candidates at full size, the comparison
  going on, and holding O or the eye beside the buttons shows the favourite instead, as Original
  does for an edit: flipping between two at one place shows small differences best. It is the line
  at the left edge (`CompareSplitter.secondOnly`), so the favourite stays loaded under it.
  The menu has none of it, nor Make Favourite and Leave Out, as they mean nothing outside a
  comparison and would sit greyed out there. Before and After is not in the menu either, so not in the command
  palette, which reads the menu: it means something in one place only, by an edited picture, where
  its key and buttons are.
* Side by side puts each picture in
  half the room instead, the favourite or Before on the left, still zooming and scrolling
  together; the choice is remembered. It is an alternative, as over each other shows small
  differences at one place best and side by side the whole of both. It still asks for pictures of
  one size, so that the views can stay linked pixel for pixel. Where the two come out larger one over the other,
  as panoramas do, they are stacked, the first on top (`stackedIsLarger`, which keeps them next to
  each other on a tie).
* A drag with Shift moves one picture alone, to line up two taken a little apart, as a series
  from the hand is. The two then move together again, that far apart, kept in image pixels so
  that it holds at any zoom. Line Up Again among the buttons, another candidate or the end of the
  comparison undoes it; 1:1 and Fit do not. The shift is the viewport's, apart from the place both
  views share, so it holds past where panning stops: fitted whole, and after the loupe of a click
  lets go, where it is most often made.
* Under each file's name is its focal length and exposure, the camera line of the preview panel,
  as frames of a series differ mostly there; more would be the info panel's job. Not for Before
  and After, which is one picture.
* Make Favourite is hidden with one candidate, where it would only swap the sides.
* The line is half transparent, so that it hides little of the pictures where they meet; its grip
  stays solid. Side by side on a surround there is no line, as the surround parts the pictures.
* The line is a fraction of the view's width, so it stays where it is while zooming and
  scrolling. Both views zoom and scroll together whichever one is used: `ImageView.linkedView`
  copies the viewport each way while both show pictures of the same size, and a view that
  loads takes its partner's zoom and place instead of fitting. The views stay linked for the
  whole comparison, also while a candidate loads, and a partner still loading lends the zoom of
  the picture it shows; so stepping through candidates, or both changing places on Make
  Favourite, keeps the zoom and the part shown, to look at the same detail in each.
* Each side is a whole `ImageSurface`: the second is clipped left of the line
  (`ImageSurface.clipLeft`) but keeps its full size, so its geometry, resampling and colour
  preview are unchanged, and the mouse left of the line reaches the picture under it.
  `CompareSplitter` does the linking, clipping, handle and labels for any two surfaces.
  `ComparisonView` holds both surfaces and the splitter, for before and after and for files alike;
  the page says what the second one shows and when.
* Before is the file's page without edits, read from the same decoded source as the view
  (`ImageView.showPictureOf`), so nothing is read again. While adjusting colours it is the
  picture without the preview instead, which is always the same size and is what the sliders
  change. Applying ends it, as cancelling does.
* Comparing selected files is choosing the best of them: a favourite left of the line against
  each of the others in turn, the candidates, right of it. The image shown is the first candidate,
  so it stays where it is. Next and Previous, the wheel and the buttons over the candidate step
  through the candidates in a ring; Make Favourite (K) swaps the two, so the old favourite is the
  next to beat; Leave Out (N) drops the candidate, until one is left. Two images are the same with
  one candidate. Buttons are there, not keys alone, as keys would not be found.
* The candidate is the current file of the browsing context, made current without changing the
  selection (`showKeepingSelection`), so the info panel, edits and saving work on it as on any
  image, and stepping on asks about unsaved edits first. Ending, by Esc or the menu, shows the
  favourite and selects it alone, so that what to do with the choice, or with the others, is a
  command away. Nothing is rated or moved: that waits for ratings in the metadata.
* `CompareSet` (`ui/viewer/compare_set.h`) holds the list, the favourite and the candidate, and
  knows nothing of views.
* Pictures of different sizes are refused with a message, as cropping, resizing or
  straightening make them, and so are two files of different sizes. Of more than two, one of
  another size is left out with a message and the rest go on. Comparing ends on another
  image, and when Crop or Straighten starts. It is not a tool, so it works with Adjust Colours.
* Holding a key needs its release, which `Shortcut` does not give, so `KeyHold` watches the
  window's key events without taking them.

## Probe

* A mode of the large view, like crop, with its panel in the same place. It reads one pixel at
  a time; averaging an area can come later if it is missed.
* The pixel is read from the full-size level of the file, never from what is on screen, so a
  zoomed-out view, a rough preview or the display's colour conversion do not change the numbers.
  The view maps the pixel shown back to the stored one, through the orientation.
* Values are shown as stored: 0 to 255, 0 to 65535, or floats as they are, which may lie outside
  0 to 1. Fractions divide by the format's range, with five decimals for 16 bits, where three
  would hide the difference. The hex is always 8-bit, as that is what other programs take.
* With a colour profile that is not sRGB, the sRGB hex and values are added, converted through
  the profile. The swatch shows the sRGB colour then. Raw values stay first, because they are
  what the file holds.
* OKLCH is given as CSS writes it. It is worked out from the values as stored, through the profile and
  without cutting to sRGB, so it keeps 16 bits and colours a hex value cannot hold.
* A click or drag reads; releasing remembers the pixel read last. Arrows move by one pixel and
  only read; Enter remembers. The right button pans and the wheel zooms, as in crop.
* Remembered colours are kept in the settings, newest first, up to 48, without repeating the
  same pixel twice in a row. Clicking one shows its values and copies its hex.

## Known limitations

* An image that changes on disk while shown is not reloaded, including one replaced by a copy.
  Its thumbnail does update. The lossless JPEG tools are the exception, as they say which files
  they changed.
