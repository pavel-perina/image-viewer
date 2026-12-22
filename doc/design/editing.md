# Editing

The edit list and each tool that changes a picture. What tools share is in [tools.md](tools.md), and
Adjust Colours in [a file of its own](adjust-colours.md).

## The edit list

* `Document` in core holds one page of an opened file and its edits. The page is decoded once
  at full size and turned upright, and edits apply to that, in coordinates of the upright
  picture. A crop is a view of it, so it costs no copy. Each change hands the view a new source
  of one upright page, with the original's metadata saying it is upright, so the view, the
  histogram and Save As work unchanged.
* Editing is allowed wherever Save As is: images small enough to be saved whole. What a palette or
  alpha image loses is what Save As loses anyway.
* The view keeps the edits of the page shown. Moving to another image, page or folder, back to
  the browser, quitting, and the file operations that change the file on show (rename, trash,
  delete, move, the lossless JPEG tools) ask first: Save (as), Discard or Cancel. Saving to the
  same name replaces the file, after the file chooser's question, and the view reloads it.
* After a crop the view fits the image again, as the old zoom and position mean little for the
  new picture.

## Crop

* A mode of the large view rather than a window of its own, so zoom, panning and full screen
  stay as they are. Its panel takes the place of the info panel, and at full screen it comes
  and goes with the mouse at the right edge in the same way, over the image.
* The rectangle is in whole pixels of the upright image, and dragging puts edges on the nearest
  pixel boundary, so at a high zoom they sit exactly between pixels, as screenshots need. The
  fields set the same numbers.
* Ratios: free, the image's own, 1:1, 5:4, 4:3, 3:2, 16:10, 16:9, each screen connected by its size
  in pixels, A4, Letter and a custom one, each in landscape or portrait. Wide screens are rarely
  the 21:9 they are sold as (3440 x 1440 is 43:18, 3840 x 1600 is 12:5), so for wallpapers the
  screen's own size is the ratio that fits. A screen starts the way it stands. The choice is kept
  by name, so screens coming and going do not shift it. Whole pixels rarely allow an exact ratio,
  so the side that is dragged follows the mouse and the other is rounded to the nearest pixel.
  Changing the ratio fits the largest rectangle of it inside the current one.
* With a ratio, an edge sets the size and keeps the rectangle centred across it; a corner keeps
  the opposite corner. Dragging past the opposite edge turns the rectangle over. A handle keeps
  the offset at which it was grabbed. Dragging on the image outside the rectangle draws a new
  one, once the mouse has moved a few pixels, so a click changes nothing. A press outside the
  image takes the edge or corner on that side, as aiming just past an edge is common.
* The wheel zooms. The right or middle button, or the left one with Space held, pans, as the left
  button belongs to the rectangle; not every mouse has a middle button. Enter applies, Esc cancels.
  Enter in a field takes its value and gives the keys back to the image, so a second Enter applies.
* Handles stay a fixed size on screen and are computed per shape from a few stored values,
  rather than solving constraints, which is also how measuring tools would work.
* Free rotation is part of Straighten, below.

## Resize

* A dialog, as there is nothing to drag on the image. Width and height keep the image's ratio
  by default; presets are the screens, long edges of 3840, 2560, 1920 and 1280, 50% and 25%.
* The size typed is the size made. Keeping a ratio by rounding the other side gives sizes such
  as 1558 x 1200, so a target such as a screen is taken exactly: within a pixel of the image's
  ratio it stretches by less than that pixel; beyond it the dialog asks whether to fit inside,
  crop the middle to fill it, or stretch, and remembers the answer.
* Wallpaper is two steps: crop at the screen's ratio where the picture should be, then resize
  to the screen's size, which is then within a pixel.
* It uses the Magic Kernel Sharp resize of thumbnails on the full-size picture: 8-bit images and
  16-bit colour are reduced in linear light and sharpened on display values, deeper gray and
  floats filtered as stored ([why](images.md#linear-light-when-and-when-not)). The edit keeps the
  size, whether to fill and the sharpening, so undo and replay give the same result. Sizes are
  limited to what can still be saved whole.
* **Sharpening** is None, Standard or High: the weights -s/4, 1 + s/2, -s/4 with s of 0, 1 and 1.32.
  Standard is the kernel as published and as the screen shows; with it the kernel is exactly zero
  one pixel from its centre. None is for pictures edited further, High for small ones on the web;
  its 1.32 is what [the kernel's author](https://johncostella.com/magic/) set for Instagram. The
  choice is remembered, and unavailable when nothing is reduced.
* There is no choice of the filter or of linear light, though either has its uses, nor presets by
  content: each would need explaining in the dialog, for a difference few pictures show.
* The density in the EXIF is scaled with the pixels (`scaleExifResolution`), so that a pixel
  still spans what it did: halving a 600 dpi scan gives 300 dpi, not a print twice as small at
  600. A crop or a frame keeps it. Turning by a quarter does not swap a density that differs
  across and down; such files are rare.

## Straighten

* Edit > Straighten (S) treats a crooked or keystoned picture as if the camera had been turned:
  roll around the lens axis, pitch up or down, yaw left or right. The picture is redrawn as the
  turned camera would have taken it, a homography K R K^-1 with R = Rz(roll) Rx(pitch) Ry(yaw),
  scaled so that the centre keeps its size. One model covers a level horizon, converging
  verticals of buildings and a board photographed from a little off to the side.
* Typing angles is the fallback, not the way in. Lines along edges that should be vertical or
  horizontal set them: one line levels the picture, two verticals set pitch, two horizontals set
  yaw. Each line becomes vertical or horizontal by whichever it is closer to. The fit is
  Levenberg-Marquardt over the free angles, minimising the sine of each line's lean after the
  transform, weighted by the square root of its length. A mode limits the lines to rotation, or
  to rotation and verticals, for pictures whose horizontals should keep converging.
* Detect finds long straight edges on a reduced copy of about 1200 pixels: region growing over
  pixels of similar gradient direction and a line fitted to each region. It is our own code,
  written for this, not a port of an existing detector. Lines leaning more than 15 degrees from
  both axes are dropped, as diagonal edges such as traces on a board would come in otherwise.
  Found lines are fitted robustly: those that lean much more than the rest after the fit are
  removed. Two of a kind always stay if there were two, since leaving out one of two horizontals
  stops yaw being fitted, which made the other lean too and go as well. Lines drawn or moved by
  hand are always used; when a later fit leaves out a found one, it is drawn dashed.
* Perspective needs the focal length. It comes from the camera data as the 35mm equivalent,
  converted to pixels through the picture's diagonal, and is assumed to be 28 mm otherwise. The
  field can be changed. After a resize the conversion uses the scale of the edits before, so the
  angles mean the same thing.
* Applying keeps the largest rectangle with no empty corners, of the image's ratio or of any.
  The largest rectangle inside the turned picture's outline is solved exactly, as a small linear
  program over its four edges, rather than searched.
* The outline of what will be kept follows the angles as they change. V shows the result,
  warped from the reduced copy, with a grid to judge right angles; the full image is warped only
  on Apply, with cubic interpolation in linear light for 8-bit images, in bands on several
  threads.
* The edit keeps the angles, the focal length in pixels and the ratio choice, so replay gives
  the same result.

## Rotate and flip

* Quarter turns, a half turn and flips both ways are edits like the others, from Edit > Rotate and
  Flip, with the two quarter turns also on the tool bar. They apply at once, with no panel, since
  undo is the way back.
* They move pixels exactly, through the `applyOrientation` that already turns EXIF-oriented
  pictures upright, so depth, alpha and the colour profile stay. One edit holds an orientation,
  so any of the eight would work; the editor offers five.
* They apply to the picture after the edits before them, and the tools after them work in the
  turned picture's coordinates. A saved picture is upright, with its EXIF orientation reset.
* JPEG is saved through the encoder, as after any edit. The lossless JPEG tools stay what they
  are: file operations on the coefficients.
* An edit is a value with no reference to the picture, so the same turn or flip can be applied
  to many pictures by the batch operations planned later; for JPEGs a batch could choose the
  lossless tools instead.
* The menu says "Anticlockwise", as the interface's English is British. No shortcuts yet: they
  wait for the wider scheme, and Ctrl+R stays Resize.

## Grayscale

* Two ways, as a submenu that applies at once, since undo makes comparing them cheap. Luma
  weighs R, G and B as stored by Rec. 601, as JPEG does for Y. Perceptual lightness keeps the
  L of Oklab and sets the chroma to zero; with a and b at zero Oklab returns equal linear R, G
  and B of L cubed, so the gray is that value encoded, and grays stay exactly as they were. It
  follows how bright colours look: saturated blue comes out dark and yellow light.
* Lightness reads colours by the picture's primaries, from its matrix profile as Adjust does,
  else sRGB's, and carries them to linear sRGB for Oklab; one colour so gives one gray whether
  it is stored in sRGB, Adobe RGB or Display P3. Samples are decoded by the sRGB curve, as
  everywhere in editing, so a profile with another curve is still an approximation. Luma stays
  the formula on samples as stored, whatever the primaries, as JPEG defines it.
* The result keeps its format with R, G and B equal, so the other edits and the view work as
  before. Saving writes it as one gray channel where the format allows, as for any gray pixels;
  see [saving.md](saving.md).

## Annotations

* Annotations are burned into the pixels when applied, as one edit in the edit list, so undo,
  Save and Save As treat them like any other edit and every format can hold them. Keeping
  them editable after saving would need a sidecar or a metadata block, and is left open.
* While being made, a shape is a kind, a list of points in image pixels and a style
  (`core/edit/shapes.h`). Moving, selecting and removing are written once for all kinds. A kind
  decides where it is grabbed and what moving a grip does, since grips are not always points:
  a rectangle has four corners from two points, and a freehand stroke the corners of the box
  around it. Measurement is to reuse this, with rules such as lines kept parallel in the
  same place.
* Sizes are in image pixels, so a shape looks the same at any zoom and in the saved file.
* A highlighter is a style, not a kind, so rectangles and polygons can both be one. It
  multiplies, as ink does: white paper turns yellow and black text stays black. On dark
  pictures it barely shows; replacing the hue would suit those and may be added as a mode.
* Shapes are drawn by Qt, which has the fonts and curves, into an 8-bit layer, and the core
  blends the layer into the picture (`core/edit/image_layer.h`), so a 16-bit picture stays 16-bit.
  Pixelating changes what is under it, so it is done on the picture first, not in the layer.
* The layer's black and white are the ends of the range the picture is shown in. On a 12-bit
  picture in a 16-bit file, white drawn at 65535 would be far above everything shown.
* Colours drawn are taken as values of the picture's own colour space, not converted from
  sRGB. On a wide-gamut picture a red is therefore that space's red.
* Drawing in colour on a gray picture turns it into a colour one, so a red arrow stays red.
  A gray colour profile then no longer fits and is dropped.
* Edit > Annotate (D) has Select, Line, Arrow, Rectangle, Ellipse, Marker, Pixelate, Text and
  Number. With a drawing tool a drag draws and a click selects; with Select a drag moves.
  Grips reshape the shape selected, Delete removes it, and Esc lets go of it before it leaves
  the tool. Nothing is in the picture or the edit list until Apply.
* The style shown is that of the shape selected, or else of the tool. Each tool remembers
  its own between runs, so the marker stays yellow while arrows stay red. Until a width is
  set, lines start at 1/500 of the picture's long edge and blocks at 1/60.
* Rectangles and boxes keep their corners on whole pixels and draw their line inside them, so
  every edge lies between pixels and stays sharp.
* A marker and a pixelated box depend on the picture under them, so they are previewed from
  its real pixels with the code that applies them: the view reads the picture at full size
  when the tool starts and hands out the changed part for each such shape. Parts above 1.5
  megapixels are reduced first, to keep up with the mouse.
* Text is a box, drawn or placed with a click, whose words are typed in the panel, not on
  the picture: typing in place would need a caret and selection drawn by hand. The box gives
  the place and the width to wrap at, and longer text runs on below it. The typeface and bold
  are chosen from those installed; the size is that of the typeface in image pixels, which
  is taller than its capitals, and starts at 1/50 of the long edge.
* Letters are drawn by Qt's text renderer, fitted to the pixel grid, which keeps small text
  sharp. Drawing the letters from their outlines made small text thin and soft, and with the
  even-odd fill rule left dark dots where the strokes of a letter overlap.
* A shape is drawn as one flat area for the whole shape. Drawn in overlapping pieces, a
  colour that lets the picture through came out darker where they met.
* The dark edge and the shadow are made from the pixels the shape covers (`core/edit/coverage.h`),
  not by growing each kind's geometry: the coverage is grown for the edge, and that is moved
  and blurred for the shadow. It is one piece of code for every kind, it fits what is really
  drawn, hinted letters included, and it allows soft shadows. Growing geometry needed a rule
  per kind and gave text an edge that did not match its letters.
* Growing is by distance from the shape's edge, taking a partly covered pixel as having the
  edge inside it, so the width need not be whole and the edge can fade over more than one
  pixel. Only pixels on the shape's edge are worked from, so the cost follows the length of
  the edge and not the area.
* Unless set, the dark edge is a quarter of the line (4% of a text's size) and at least two
  pixels, fading over one and a half: thinner did not show on small text. The shadow lies
  right and down by a little over half the line and is blurred by 0.4 of that distance.
* The edge's width, the shadow's distance and its blur can be set, per tool like the rest of
  the style. A shape's shadow has a distance each way; the panel sets both from one number,
  which is enough until a direction is wanted.
* The view works these out only for what it shows, and for a reduced picture at the size
  shown. A shape as large as a 4K screen with edge and shadow takes about a tenth of a
  second, an ordinary one a few milliseconds; they are not kept between paints yet.
* While the picture is shown at its own size or enlarged, shapes are drawn as pixels of the
  image, only where they are in view, and those pixels are shown enlarged like the picture's.
  So the preview is the burned-in result at any zoom, and small text can be judged at 200%.
  Drawing them scaled to the screen instead showed letters smoother than they would be saved.
  Reduced, they are drawn at the size shown, which is close enough and far less work.
* An ellipse is a box kind like the rectangle: two corners, four grips, its line inside the
  box. Shift while dragging keeps a box's sides equal, for a square or a circle, and turns a
  line or an arrow to the nearest 15 degrees about its other end, so level and upright are
  exact. The rules are in the shape model with the other rules of grips, so measurement can
  use them too.
* A number is one point with a disc around it, sized by its text size, and says one more than
  the highest number on the picture. What it says is ordinary text and can be changed, to a
  letter for instance; changed ones are passed over when counting. Its text is black or
  white, whichever reads on the disc's colour.
* The colours offered are the nine of ColorBrewer's Set1, then white and black. Set1 is a known set
  of colours that stay apart from one another, which is what marks on a picture need; white and
  black are added as the two that show on almost any photograph. Using the values asks for no
  credit in the program; the source is named in `Theme.qml`.

## Frame and shadow

* Up to three frames around the picture (outer, middle, inner), each a colour and a width in
  pixels, 0 leaving it out, so that they can make a bevel; then the shadow of the strip
  builder, on white or transparency. It is an edit in the viewer (`FrameEdit`, applied by
  `framed` in `core/model/canvas.h`), not a tool of its own, so that it can be undone and chained
  with others, such as resize, frame, save.
* The picture keeps its format, as with every edit: the frames and shadow are made in 8 bits
  by `composeCanvas` and blended on as annotations are, their colours values of the format's
  full range. A gray picture becomes colour only for a coloured frame or a transparent shadow.
* A picture with alpha is put on white first, as a frame stands for a print; the result has
  alpha only from a shadow on transparency.
* Room is kept for the whole shadow, its faint edge above and left included, so none of it is
  cut off.
* Edit > Frame... is a dialog, as Resize is: Outer, Middle and Inner, each a width (0 for
  none) and a colour; Shadow; Background, white or transparent, offered only with a shadow;
  and the size it gives. OK applies it as an edit, seen at once and undone as any other. At
  first outer 1 px dark gray, middle 12 px white, inner 1 px gray, no shadow, then what was
  used last. No preview inside the dialog, as the image shows it once applied.
* A colour is a `ColorField`: hex typed, with a swatch of it; clicking the swatch opens the
  colour chooser. The annotation panel uses it too.

## Image strip builder

Several pictures side by side in one, for a web page or a manual: a contact sheet of one row
or one column.

* **Input:** the selection in the browser, at most 50 pictures, from the Tools menu. The dialog
  lists them as thumbnails, smaller than the browser's, in a list that scrolls, and they are put in
  order by dragging. It is a dialog of its own (`DialogWindow`), as previews do not fit a side
  panel.
* **Layout:** horizontal or vertical. The pictures share one height (horizontal) or one
  width (vertical), typed by the user; the other side follows each picture's ratio. Or only
  pictures larger than that are reduced, or none is resized: a picture that keeps its size
  is centred in its row or column. A space between pictures, in pixels, and a margin around
  the whole.
* **Shadow:** optional, 5 to 10 pixels: what the picture covers, moved and blurred with a separable
  Gaussian (`core/edit/coverage.h`), black. It is worked out from the picture's rectangle, or its alpha
  where it has some, never by scanning for edges. One number, how far it reaches: it is moved by a
  third of it and blurred with a sigma of two ninths, so that it reaches that far (the offset and
  three sigmas). A faint edge shows above and left of the picture: moved by half and blurred by a
  sixth, which kept it all right and below, looked too hard. It is 75% black under the picture; 60%
  looked too light once softer. `composeCanvas` (`core/model/canvas.h`) puts pictures and shadows on the
  canvas, for the frame tool too, through the same blending as annotations (`blendLayerInto`, in
  place, as a strip of fifty pictures would otherwise copy the canvas fifty times).
* **Background:** white or transparent, nothing else, as that is what pages and manuals
  need. On a transparent background the shadow is in the alpha.
* **Size first:** the dialog shows the size of the result, worked out from the sizes of the
  pictures and the options before anything is decoded, as the long side often matters.
* **Building:** each picture is decoded, turned upright, reduced with Magic Kernel Sharp (keeping
  alpha), converted to sRGB 8-bit, as the result is meant for the web or for print in a manual, and
  placed on the canvas over its shadow. `makeSrgbCopy`, beside `makeThumbnail` and sharing its
  choice of level and its conversion to 8 bits, makes each picture; unlike a thumbnail it keeps
  alpha, takes an exact size, may enlarge, and always converts to sRGB, whether colour management
  is on for the screen or not. It runs on the work queue with progress, and can be cancelled, as 50
  pictures of 40 megapixels take a while. The result must be small enough to be saved whole.
* **Saving:** the result goes to Save As at once, named by the time, such as
  `2026-11-16_234516.webp`; it is not opened in the viewer first. `StripBuilder`
  (`ui/files/strip_builder.h`) hands Save As the strip as an image source that is made only when
  read, as an edited image is, so it is built in the save job, with its progress and Cancel.
* **In core, for a contact sheet later:** the layout and the filters are in core, without Qt,
  so that a contact sheet (a grid of previews, such as one picture through several filters)
  can be built on them. The layout can already wrap after a number of pictures, which makes
  a grid; the first dialog offers one row or column.
