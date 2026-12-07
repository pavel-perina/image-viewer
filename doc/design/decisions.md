# Decisions

What was decided while building the program, and why; the main window's layout is in
`main-window.md`.

## Settings: Appearance first (2026-11-17)

* Keep the application's menus text-only. Use icons inside Settings: the requested
  Tabler brush for Appearance, image for Viewing and grid for Thumbnails. Keep their
  SVGs under the existing Tabler MIT licence and tint them through the shared controls.
* Build Settings page by page, beginning with the existing three palette inputs. Keep
  layout in QML and editing/persistence rules in C++. A temporary palette previews
  colours throughout the application; Apply saves a checkpoint, OK saves and closes,
  and Cancel, Escape or closing the window restores the saved palette. Reset appearance
  changes only this section's draft, making experimentation reversible.
* Share the runtime palette across windows and QML engines. A second Settings request
  activates the current editor, avoiding competing previews. External saved changes
  merge into untouched fields and survive cancellation.
* Omit Info panel settings: its existing window/fullscreen and preview/view behaviour
  is intentional; histogram controls stay beside the histogram. Sharp resampling and
  final-pass dithering stay enabled without preferences for their debugging switches.
* Future thumbnail dimensions can coexist in the existing cache, whose key includes
  requested edge size. Changing size therefore needs no global invalidation.

## Settings: Behaviour, and what Esc does (2026-11-25)

* Habits that are neither looks nor viewing go on a Behaviour page, under the same draft
  (Apply, Cancel, Reset of its own section). It is not called Personalization, which on
  Windows means themes and colours, as Appearance does here.
* Esc in the viewer first ends a tool or comparison, then full screen, as before. What it does
  then is a setting: by default it closes the window when the program was started on a
  picture (from a file manager) and the browser has not been shown since, as quick viewers
  do, and otherwise goes back to the browser; or always back; or always closes. Once the
  browser has been shown, the program is being browsed, so Esc returns there. Closing asks
  about unsaved edits as it always has; no other confirmation, which would defeat Esc. Esc
  in the browser does nothing, so a stray press never closes the program.
* Starting on a file already opened the viewer at once (the current image is known before
  the folder's scan ends); a test now holds that.

## Settings: Thumbnails and Viewing (2026-11-17)

* Keep sorting and hidden-folder controls directly in the browsing interface. Do not
  add a Browser Settings page: these controls should remain easy to reach while browsing.
* Continue the accepted Appearance layout with separate Thumbnails and Viewing pages.
  One C++ Settings draft owns their Apply/OK/Cancel checkpoint; switching pages keeps
  edits, and Reset touches only its section. Appearance alone previews before Apply.
  Settings and tool panels share AppScrollArea, a Flickable with explicit content extent,
  a fixed right-hand gutter and keyboard-focus scrolling. Settings keeps its vertical
  scrollbar visible while content overflows and hides it when content fits; tool panels
  retain hover fading. The bar is 4 pixels thinner than the gutter and sits at its outer edge,
  so its handle keeps clear of controls that reach the content's edge, such as a histogram;
  tool panels are 300 pixels wide, 20 more than at first, for the sections of Adjust. Validate the actual thumb's geometry and viewport/content ratio, not just its
  containing item's bounds, to prevent a misplaced dot masquerading as a scrollbar.
* The image box is square: 160 × 160 by default (a 176 × 196 browser cell), or 200, 240, 320
  and 400. A square fits pictures of either orientation alike, where the 4:3 and 3:2 boxes
  offered at first shrank every portrait. (The first default, 164, was what a 180 px wide cell
  left; 160 is near it, and round.) Sizes saved before stay valid and are shown as they are.
  Images keep their aspect ratio. The browser adds padding/caption space and preserves selection, current image
  and pane focus when its grid reflows. The strip builder keeps its own compact layout.
* Settings previews the size with two cells as the browser draws them, a wide and a tall
  stand-in picture, so that the size can be judged. Cells too wide for the page are scaled down
  and the page says by how much. The cell's padding and the room for the name are in `Theme`
  (`thumbnailPadding`, `thumbnailNameHeight`), so the grid and the preview cannot drift apart.
* Keep disk thumbnails keyed by longest edge; fit returned images into both requested
  bounds on the worker, without upscaling. Rectangles with the same longest edge can
  share cached source pixels; neither a size change nor a theme change clears the cache.
* Show cache usage and limit in binary units, with asynchronous measurement and clearing.
  A clear request is tagged with its requesting window, so ordinary measurement never
  opens a confirmation, and only the requesting window asks. Clearing is a confirmed
  immediate action; Settings cancellation cannot restore those entries.
* Viewing exposes transparency, CMS, sRGB/custom ICC display profile, and requested
  8/10-bit output. Output changes require restart; show negotiated depth separately,
  including an explicit environment override when present. Do not claim automatic
  system-profile discovery. Other image/histogram/debug controls stay where agreed.
  Remove the duplicate transparency, CMS/profile and clear-thumbnail-cache menu entries
  and their obsolete main-window actions/dialogs; these choices now live in Settings.
* Validate selected profiles on a worker, revalidate before Apply, then install prepared
  bytes without GUI-thread disk work. Invalid/deleted profiles keep the previous choice
  and prevent partial saves across sections. Cancelling invalidates pending callbacks.

## Structure
* `src/core`: pure C++23 without Qt. Decoders, tile model, viewport maths, work queue.
  `iv_core_tests` links no Qt, so a Qt dependency entering core breaks the build.
* `src/ui`: QML module `ImageViewer`. Public headers expose Qt types only where QML
  requires them, and hold everything else behind pimpl. Core types stay out of the headers.
* `src/app`: only `main()`.

## Image model
* Everything is tiles of pyramid levels of subimages, including a small JPEG. There is a
  single display path, so big TIFFs are a new decoder rather than a new viewer.
* Subimage: a page or an animation frame, each with its own format, orientation, ICC
  profile and levels. Reduced resolution copies are levels, not subimages.
* JPEG decodes the whole image and serves tiles as zero-copy views, because a JPEG cannot be
  entered mid-stream. Its reduced levels are halved like any flat image's, so they look the
  same as those of a PNG or the JPEG XL repacked from it. libjpeg's 1/2, 1/4 and 1/8 scaled
  decoding only gives the first rough preview, and the levels of a JPEG too big to decode whole
  (over 8 GB as pixels). The full decode stays in memory while the image is open, about 100 MB
  for 25 megapixels.
* Pixel formats: `Bgrx8` for 8-bit colour, the layout Qt and the GPU take directly; `Gray8`,
  `Gray16` and `Gray32F` for one channel; `Rgba16` and `Rgba32F` for deeper colour. Always
  interleaved, rows with a stride, in shared storage so crops and tiles are views. What the
  channels mean, the colour profile and what the file stored, lives beside the pixels in the
  subimage's description.
* 8-bit gray JPEG, PNG, TIFF and JPEG XL decode to `Gray8`, a quarter of the memory of `Bgrx8`,
  which matters for large scans and gray images from instruments. It is spread to `Bgrx8` only
  per tile on its way to the screen, and goes through edits and saving in one channel, mixed in
  linear light like 8-bit colour. WebP and AVIF gray still decode as colour.
* TIFF keeps the file's precision: 8-bit becomes `Bgrx8` or `Gray8`, higher depths become `Gray16`,
  `Rgba16`, `Gray32F` or `Rgba32F`. Layouts it cannot read directly (palette, 1-bit, YCbCr,
  8-bit CMYK) go through libtiff's RGBA interface as 8-bit. 16-bit CMYK is refused for now.
* Reduced images become levels whether stored in the main chain or in SubIFDs. Levels are
  sorted by size and any ratio between them is accepted. Reduced images that do not match
  their page are ignored, and masks are skipped.
* Strips are served as virtual tiles, so a file with one-row strips does not become
  thousands of textures, and a single huge strip is cut to texture size.
* One libtiff handle per source, guarded by a mutex. A pool of handles is only worth adding
  if measurements on real files justify it.

* PNG, WebP, AVIF and JPEG XL cannot be entered at a tile or scaled while decoding, so they share
  a source that decodes the whole picture on first use and serves tiles as views. Large ones
  get overviews like any flat image. WebP, AVIF and JPEG XL are optional at build time. PNG is
  required, like JPEG and TIFF: it is the most common format after JPEG, and libpng is on every
  system.
* Alpha is decoded, kept and written for PNG, WebP, AVIF and JPEG XL, but not drawn or edited
  yet: see "Transparency". TIFF still drops it.
* AV1 and JPEG XL have no flag for lossless. AVIF storing RGB directly is treated as lossless.
  JPEG XL keeping the original colour space is called "likely lossless".

### Older formats, read only (2026-11-19)
* BMP, GIF, TGA and Netpbm (PBM, PGM, PPM, PAM, PFM) are read, not written: they are met in old
  folders and from tools, but nothing is gained by making more of them. An edit of one goes to
  Save As, suggesting PNG, as for any format without a writer.
* Their readers are our own, from the published specifications, with no library: the formats are
  small and settled, and one reader each costs less than a dependency on every platform. Each
  reads the whole file and shares the whole-picture source with PNG and the rest.
* Their decompression is apart from the readers, in `core/decompress`: GIF's LZW, BMP's RLE4 and
  RLE8, and the run-length packets of TGA, for other old formats (PCX, ICO) to share. A
  bounds-checked `ByteReader` reads the headers, since hand-written parsers of old formats are
  where damaged files crash viewers.
* What a file says it holds is checked against what it does: alpha declared in a BMP or TGA but
  0 throughout is taken as no alpha, as most such files mean; a palette of grays only gives a
  gray picture. A BMP palette ends where the pixels begin, and one left out means a ramp of
  grays, as the writers of such files intend.
* TGA has no magic number, so it is tried only for files named `.tga` that no other format
  claims, and only when its 18-byte header is one a TGA can have. Detection reads 18 bytes for
  it.
* GIF shows its first frame on the file's logical screen, transparent where the frame does not
  reach, as browsers do rather than in the background colour the specification names. An
  animation is marked as such, like WebP's, until animation is played.
* PFM is taken as linear light in sRGB primaries, which is how renderers write it; the format
  says nothing of colour. Netpbm above 8 bits gives 16-bit pictures.
* The open dialog's types come from core's list of extensions, not a list in QML.

## Overviews
* A flat image larger than 2048 pixels gets generated levels, down to 2048 on the long
  edge, because fit-to-window would otherwise need every tile. They are built once, by
  reading the whole image, and kept in memory up to 2 GiB. Damaged tiles stay black.
* This is what a large flat file costs on first display: roughly a second per 100
  megapixels, single-threaded, because tiles are decoded under the source's one mutex.
  Pyramid files avoid it and open in milliseconds. Parallel decoding would speed it up, and
  a persistent cache of overviews could avoid it for flat files too.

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

## Display range
* Pixels are converted for display on the worker thread, with a low and high value per image:
  8-bit images to `Bgrx8`, deeper ones to `Rgba16` (`toDisplayWide`, colour managed 16 to 16
  bits) and then to half-float textures, so that stretching and adjusting them do not band. The
  software renderer gets `Bgrx8` throughout, as it shows no more. Half floats hold about 11 bits
  near white and more below, and the shaders work in float.
* The colour preview's shader runs on the level's pixels before Magic Kernel Sharp, as the
  adjustment comes before resampling once it is applied, and both read half-float textures.
* The last pass dithers: Magic Kernel Sharp's second, or else the colour preview's, which deeper
  images pass through for that even when nothing is adjusted. Triangular noise a step of the
  output wide (`ViewSettings.ditherStep`, 1/255 for an 8-bit window) keeps the average of each
  area at its true value, so smooth gradients show grain finer than the eye resolves instead of
  bands. The hash needs no integers, as the kernel's shaders still build for GLSL ES 1.
* A 10-bit window is asked for with `IV_OUTPUT_BITS=10`, which also takes OpenGL: Qt Quick
  makes 8-bit swap chains through Direct3D, Vulkan and Metal, and offers deeper ones only for
  HDR (`QSG_RHI_HDR`, and on Windows only while HDR is on). OpenGL passes 10 bits per channel
  to the driver's pixel format, which NVIDIA and AMD give for windows. The bits are read from
  the context once the window draws (`DisplayOutput`), never assumed, so the dither step is
  right either way, and About shows them with the API. `QSG_RHI_BACKEND`, when set, still
  chooses the backend, though only OpenGL then gives 10 bits. It is a variable, not a setting,
  while it is tried.
* `IV_NO_DITHER=1` turns the dither off, as on an 8-bit window it makes a 16-bit gradient look
  smooth and so hides whether 10 bits arrive. `tools/gradient_test.py` writes the image to
  check with (`doc/manual-checks.md`).
* Float images default to auto contrast (0.1% percentiles of the coarsest level), because
  they have no natural range. 16-bit and 8-bit gray images default to the full range, and offer
  auto contrast, since gray images are often measurements that use a small part of it. 16-bit
  images keep the full range by default because stretching a
  photograph would falsify its exposure, so one that uses a small part of the range looks
  dark until auto contrast is turned on. Thumbnails follow the same default. Auto Contrast is
  one toggle that stays as it is set, remembered between sessions: turned on, every image
  with more than 8 bits has it, and turned off, none has it but those that default to it. The
  button is lit while the image shown has it. A padlock beside it once kept it for the next
  images, but it read as a tool of its own. 8-bit images never have it: they are shown as
  they are.

## Histogram and details
* A histogram measures the file's values, not what is on screen, with 256 or 65536 bins,
  or 4096 for float. Gray or RGB is decided from the pixels, so a gray image stored as RGB
  gets a gray histogram.
* It is measured on the smallest level with at least a megapixel, staying below 16
  megapixels if it can, so its cost does not grow with the image. Reduced levels soften
  extremes, so clipping can look slightly lower than it is. The panel says which level.
* `HistogramView` is a plain item with no knowledge of images, so other views can reuse it.
* `SubimageInfo` carries how a page is stored and its EXIF, because both can differ per page.
  `describeImage` turns them into text in core, so it needs no Qt and is easy to test.
* EXIF comes from our own small reader for JPEG and from libtiff for TIFF.
* The white-balance row prefers a recognised EXIF LightSource name (such as Cloudy),
  falling back to Auto or Manual when the source is absent, unknown or unrecognised.
  The named source is more useful than repeating Manual beside a preset. Software appears
  under Image, since it can name camera firmware or an editor. Both come from EXIF/TIFF;
  absent software and white-balance information leave no empty rows (2026-11-28).
* The GPS position, from our reader only, so not yet for TIFF, shows under Location as
  degrees with five decimals, about a metre. It is kept only when latitude, longitude and
  their hemispheres are all present and in range. The coordinates open GeoHack, the page
  Wikipedia uses for coordinates, which lists OpenStreetMap, Mapy.com, Google Maps,
  topographic and national maps to choose from, instead of the viewer picking one service.
  Opening a link sends the position to that site, and only on a click.

## Rendering
* Public Qt Quick scene graph API only (`QSGSimpleTextureNode`), so it runs on every RHI
  backend. Qt Quick already runs on Vulkan through RHI, so no direct Vulkan dependency.
* 16-bit images are converted to 8-bit on the CPU for display, so changing the display range
  redraws through the worker. Live adjustment could use shaders too, now that
  `qt6-shadertools` is a dependency.
* Orientation is applied by the scene graph transform, not by rotating pixels.
* Generated levels are halved with the weights 1 3 3 1 rather than averaged over 2x2 pixels, and
  8-bit ones in linear light. What a level keeps of detail too fine for it stays there, moving
  with the image, and no later filter can tell it from the picture. On a fine test chart that
  was the visible moire; it costs about twice the time of the average, 220 ms against 120 ms for
  20 megapixels. Levels stored in a file stay as they are.
* Levels go down to 1024 pixels on the long edge. Without sharp resampling the view moves to the
  next level earlier (a reduction of at most 1.6), as bilinear filtering skips pixels beyond that.
* Sharp resampling is always on; the menu's switch and its setting are gone, and a value saved
  by an older version is removed at start (`forgetRetiredSettings`, which lists every setting
  the program has dropped). Only the GPU tests turn it off, to compare. Bilinear enlarges a
  level by up to 1.25, which shows as blur just above each level's scale. Sharp resampling uses
  Magic Kernel Sharp 2013 in linear light, in two separable passes. That kernel already
  contains the post-sharpening step, stretched along when minifying, so no separate pass
  follows, and another would sharpen twice.
* It is built from `ShaderEffect` and layers, public API only. Tiles cannot be filtered one by
  one, as the kernel reaches past their edges, so the view draws them into a texture at the
  level's own resolution, aligned to its pixels, and the kernel reads from that.
* `ImageSurface` holds the view, its handles and the filter, so that the large view, the preview
  and a future before and after view stay the same.
* The kernel stays on while the image moves. Switching to bilinear for movement and back when it
  stopped was tried, and showed as heavy flicker.
* At exactly a level's scale, the image itself and a level stored in the file are shown as they
  are. A level the program reduced without sharpening (halved with 1 3 3 1, which is the Magic
  Kernel without its Sharp, or scaled by libjpeg) takes the sharpening step alone, -1/4, 3/2,
  -1/4 in linear light: without it, 50%, 25% and 12.5%, exactly where the zoom steps land, looked
  softer than 40% or 60%, which the full kernel sharpens once. The level cannot be sharpened when
  made, as it is also the source of the next reduction, which would sharpen twice.
  `LevelInfo::soft` marks such levels, apart from `generated`, which says what a level costs.
* It stays out from 200%, where pixels are meant to be seen, and on the software renderer. Tiles
  outside the view are read for the kernel's margin, so it costs slightly more decoding.
* The first pass decodes through a table of 256 values, as its input is 8-bit. The second keeps
  `pow`, because a table for its float input was no faster. On Intel UHD 620 at 1920x1000, in the
  worst case just above 50% zoom, frames take 17-18 ms with the table and 18-19 ms with `pow`,
  against 12-13 ms with no conversion at all, so the rest of the cost is in reading the texels.
* The passes assume the sRGB curve, so with another display profile linear light is
  approximate.

## Colour
* LittleCMS (MIT) converts on the CPU in `toDisplay`, on the workers, so it is part of making
  a tile and the GPU only sees the result. It is required, unlike the optional formats.
* Only what is displayed is converted. Decoded pixels, the histogram and the file stay in the
  image's own colours, so editing can work in those too.
* An image whose conversion would change no colour by more than one 8-bit level gets no
  transform at all. Most files are sRGB, and those keep their zero-copy path.
* Transforms are cached per profile, format and display, since a folder tends to use one or
  two profiles.
* Relative colorimetric with black point compensation, not a setting: colours inside the
  display's gamut stay exact and shadows do not clip.
* 16-bit and float RGB convert directly to 8-bit, as going through 8 bits first would lose
  gradations. A stretched 16-bit image goes through 8 bits, and stretched floats are not
  converted, as they are data whose encoding may be linear.
* No profile means sRGB. A damaged profile, or one that does not fit the pixels such as CMYK
  on pixels already converted to RGB, is treated the same.
* What a file says without a profile is turned into one, so there is a single path: AVIF
  code points, PNG cICP, gAMA and cHRM in the order of the PNG specification, and EXIF for
  cameras set to Adobe RGB. PNG's gamma of 1/2.2 counts as sRGB, as that is what encoders mean.
* The display defaults to sRGB, which is correct where the compositor manages colour, as KWin
  does on Wayland. Choosing a monitor profile is for systems where nothing else applies one;
  doing so under such a compositor would correct twice.
* One display target for the application, not per window, until a second window exists.

## Look
* Qt Quick Controls in the Fusion style, chosen in `main.cpp` unless `QT_QUICK_CONTROLS_STYLE`
  asks for another, to compare. Compared on 2026-11-09: Material, Universal and FluentWinUI3 have
  dark themes but larger controls, and the panels, laid out for Fusion, overflow in them;
  Material also paints the bars in its own colours.
* Fusion takes a palette of our own, dark, as Fusion draws every state of every control from the
  palette. `Theme.qml` holds every colour, and all of Fusion's roles are given from the same
  colours, disabled ones included: any role left out comes from the system theme, which on a
  light desktop gave white menus and black text over our dark panels. `ThemePalette` sets them
  as the application's palette, so that every window has them; `Main.qml` gave them to its own
  window until dialogs became windows of their own, which do not inherit a window's palette. The surround of the image stays neutral gray, and what is drawn over
  pictures stays light. A light theme would be a second set of values. The plan from here: icons of our own, single-colour SVG tinted by the
  theme. Controls that still look wrong get restyled one by one in a style that falls back to
  Fusion for the rest. States are layered rather than drawn per combination: a base colour from
  the role, darker when pressed, a light overlay when hovered, dimmed when disabled, and a focus
  ring for keyboard focus on top.
* Inter 4.1 is embedded and set as the application font at the size the system asks for: the
  variable file only (880 KB), as it holds every weight; no italics are used. Characters it lacks
  come from the system's fonts. Tabular figures (`tnum`) are on for the whole program, so that
  every digit is as wide as the others: numbers that change under the cursor, in fields and in
  columns, keep still and line up. Inter's proportional digits looked better only in running
  text, which the program hardly has. The variable file has no hinting, which may look soft at
  small sizes on Windows at 100% scaling; hinted static files would be the fix. The tests use
  the same font, at 10 points.
* All text is drawn by the platform's own rasteriser (`QQuickWindow::NativeTextRendering`, set
  with the font): hinted, and with ClearType on Windows. Qt Quick's default draws labels from
  distance fields, which scale smoothly but are greyscale and soft at these sizes, while text
  fields and what QPainter draws were already native, so a window mixed sharp and soft text,
  most visibly on Windows. Nothing in the program scales text by animation, which is what
  distance fields are for.

* Tips are wrapped into lines of about 60 characters of their font (`ToolTip.qml` in the style,
  otherwise Fusion's look), as Fusion's grew as wide as the window and a long tip read as one
  line across the screen. A short tip keeps its own width; a path or another long word is
  broken anywhere. The width follows the font rather than a number of pixels, so it scales
  with the text and the screen.
* `Theme` also holds the sizes that pages share: the heading and caption text sizes, the
  monospace family, and the tool panels' width, margin and row spacing. A number that lays
  out one page alone stays in that page; moving every such number would make `Theme` a list
  of things used once.
* No header, of core or of the UI, includes a header of a codec or other outside library, so
  no class depends on libtiff or the like through another's private part. That is the reason
  for pimpl here, and the rule is about that. Core's value types may appear in UI headers,
  and whether a class hides its own state behind pimpl is a preference.

## Coasting after a touchpad swipe (2026-12-05)

* The thumbnails, the file chooser's lists and every `AppScrollArea` (settings pages, tool
  panels) coast on after a quick touchpad swipe, as browsers and GTK programs do. libinput,
  which reads touchpads on Linux, sends the swipe and its end but no coasting; each program
  adds its own, and Qt's Flickable does not. `TouchpadInertia`, attached to a Flickable,
  measures the swipe's speed when the fingers leave and starts the Flickable's own flick with
  it, so that it slows by `flickDeceleration` and a click stops it like any flick. The next
  swipe stops it too.
* The speed is the slope at the last step of a parabola fitted to the last 100 ms of the
  swipe, as Android and Chromium measure a fling, so that a short quick swipe, still speeding
  up as the fingers leave, coasts from the speed it reached rather than its average. The flick
  starts half as fast again, up to 8000 px/s: from the swipe's own speed, and under the
  Flickable's greatest of 2500 px/s, which is meant for touch screens, it coasted too short a
  way next to a browser.
* A touchpad is told by the phases of its swipe; a mouse wheel sends none and is not touched.
  A swipe that ends slower than 200 px/s, or after the fingers stood 50 ms, stays where it was
  left, so that placing a view exactly is not spoiled.
* Where the system coasts itself (macOS) Qt delivers that as wheel events of their own phase;
  seeing one, `TouchpadInertia` stops its flick and stays out of the way from then on.
  Windows' precision touchpads send wheel steps without phases, which are left as they are.
* It is on without a setting, as in GTK. The Flickable's constant slowing is a start; browsers
  slow more like friction, and an animation of our own replaces the flick if it feels wrong.
* Menus and short lists, which a swipe does not carry far, are left without it.

## Threads
* Own work queue instead of oneTBB, because visible-first priorities and cancelling work
  that scrolled away are the central requirement. It defaults to 2/3 of the logical cores.
* Anything posting results to a QObject must cancel and wait for its work queue group in
  the destructor.
* Reading a file whole to decode it goes through `DiskGate`: one file at a time per disk unless
  the disk is solid-state, so thumbnails of a folder on a spinning disk are read one after
  another instead of ten workers seeking between ten files. Decoding stays parallel. Opening an
  image to show it goes before thumbnails waiting for the same disk, and a cancelled thumbnail
  stops waiting.
* The disk is found per folder and cached: on Linux the mount from `/proc/self/mountinfo`, then
  `queue/rotational` of its block device (the whole disk for a partition, the source device for
  Btrfs, whose subvolumes have device numbers of their own); network file systems count as
  seeking, memory ones as solid. On Windows the volume of the path, `GetDriveType`, and for a
  fixed drive the seek penalty from `IOCTL_STORAGE_QUERY_PROPERTY`, which needs no admin rights.
  Removable drives and anything not recognised, and every disk on other systems, get the gate of
  a spinning disk. USB sticks often report themselves as rotational, which suits them, as they
  are slow at reading several files at once too.
* Not gated: TIFF, which libtiff reads in parts while decoding, so a TIFF thumbnail would have to
  hold the disk for its whole decoding. Workers waiting at the gate are not free for other work
  meanwhile; opening an image still finds one soon, as each read on a spinning disk is short.

## Testing
* ThreadSanitizer with GCC 16 aborts on any `longjmp`, even in a three-line program. When
  running core tests under it, add `--gtest_filter=-Jpeg.ReportsErrorsForDamagedFiles`.

## Multiple views
* `BrowseContext` is one browsing context: directory, file list, current image, and later
  the selection. QML creates it, so a tab or file panel is one context plus its views.
  Tabs, dual panels, compare and batch tools build on this. Nothing in the UI may assume
  there is only one.

## Libraries
* libtiff may pull in a different libjpeg than the application links (`libjpeg.so.8` and
  `.62`). Their symbols are versioned, so both can load into one process, and a test decodes
  a JPEG and a JPEG-compressed TIFF together. The linker warning about it is harmless.
* Conan's builds (Windows and the AppImage) use zlib-ng in place of zlib, for libpng, libtiff and
  our own code alike, in its mode with zlib's names, so no code changes. On 36 MB of made-up data
  like a filtered photo it unpacked in 150-170 ms against 240-280 and packed at level 6 in about
  1 s against 2.3, slightly smaller. Its licence is zlib's. Everyday Linux builds use whatever
  zlib the system loads.
* Exiv2 is GPL and ruled out. Candidates for metadata are a permissive EXIF reader, or
  external ExifTool for full metadata.
* Qt Charts and Qt Graphs are not available under LGPL, so the histogram is drawn by us.
* Qt Svg (LGPL) draws the icons. It is one of Qt's essential modules, installed with it.
* The project itself will be MIT or BSD-2. Link Qt dynamically to keep LGPL simple.
* Thumbnails will be stored as compressed blobs, so they do not need zstd.

## Planned, not built
* Appearance in its final form: a dark and a less dark look, an accent colour or following the
  system, with other colours derived from these, such as a darker accent or a mix. `AppScrollBar`
  and `PathBar` draw flat controls from the palette in the meantime.
* The surround of the picture (2026-12-04): a choice in Viewing of what lies behind the
  picture, dark for looking at pictures and a neutral middle gray for editing them, perhaps
  switched to the gray while Adjust is open. A very dark or black surround makes a picture look
  lighter and more contrasty than it is (the surround effect, which ISO 3664 and ISO 12646
  answer with a neutral gray surround for judging pictures), so exposure and contrast set
  against black come out darker and flatter than meant. Black stays right for looking at
  pictures, where it makes them stand out. The panels stay dark and neutral, not lighter than
  the surround: the picture should be the brightest and most eye-catching thing on the screen,
  and a light panel draws the eye and shifts how light the picture looks, as the surround does.
  Left for a round of tuning the interface; darktable offers a middle gray surround to look at
  for how it is done.
* Formats: PCX. Animation in GIF, WebP, AVIF and JPEG XL.
* Camera RAW files, first only their embedded preview and EXIF, without developing the sensor
  data. Most (DNG, CR2, NEF, ARW, ORF, PEF, SRW, RW2) are TIFF structures holding a large JPEG
  preview, which the TIFF and EXIF readers here can mostly reach, though some keep it in a
  maker note or a tag of their own. CR3 (ISO base media) and RAF (a header of its own) need small
  readers of their own. The preview is often smaller than the sensor, and is what the camera
  made of it, so the details should say so. Developing the raw data would need LibRaw (LGPL or
  CDDL) and colour work of its own, so it is a much later step if at all.
* Tools: crop, compare, image strip builder, batch resize, convert and rename. Some act on
  the selection of the current panel.
* Possibly a dual-panel file manager. File icons are OS dependent, so they belong in the
  optional system integration layer, along with KDE or Windows places.
* The application's name is not decided, and "Image Viewer" is a placeholder. Once it is, use one
  folder name for settings and cache, such as `~/.cache/image-viewer`, rather than the current
  `ImageViewer/Image Viewer` (`src/app/main.cpp`), and move the existing settings file or accept
  losing it.

## Browser
* The selection belongs to `BrowseContext`, so each tab or panel has its own and tools read
  it from there. It is separate from the current image: Ctrl+click can remove the current
  image from the selection, while it stays shown in the preview. Moving to another image
  selects only that one, including moving in the large view.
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
* Thumbnails are made with Magic Kernel Sharp 2013 from a stored level with at least twice the
  pixels, at the size they are shown, because a second resize would undo the sharpening. They
  never enlarge, so a tiny image stays tiny in its cell.
* A flat image is reduced directly from its pixels, without generating levels, which is faster
  (about 120 ms against 220 ms for 20 megapixels) and at least as clean. Only one too large to
  hold at once (512 MB) goes through generated levels, which are built a tile at a time.
* The CPU resize runs as the Magic Kernel across, the same down, then -1/4 3/2 -1/4 in each
  direction on the result, which equals Magic Kernel Sharp 2013 and reads fewer source pixels.
* Thumbnails are kept on disk in a SQLite file under the system's cache folder, up to 512 MB, with
  the least recently used going first. They are JPEG XL at distance 0.5, which is about the size of
  JPEG at quality 92 with about 40% less RMS error, measured on two small images, and still decodes
  at over 1000 per second. A build without
  JPEG XL uses that JPEG, without chroma subsampling, and treats entries it cannot read as missing.
  View > Clear Thumbnail Cache removes them all and rewrites the file, with SQLite's secure
  delete, so that neither pictures nor paths stay in its free space.
  Copies of the program running at once share it, as SQLite allows. Only a file that is damaged or
  of an older version is replaced; a locked one, or a newer version, means no cache for that run.
  A file's time and size say whether its thumbnail is still valid, and the size and colour
  settings are part of the key, as colour conversion is already in the pixels.
* A thumbnail stays until it is pushed out, even if its file was deleted, and it holds a small
  copy of the image and its path outside the folder it came from. Clearing the cache is to do.
* Thumbnails go through an async QML image provider on the shared work queue, below all
  other work. The newest request runs first, and Qt cancels requests when their delegate
  goes away. Qt deletes a response only after `finished()`, so `cancel()` must emit it.
* A new scan changes only the rows that differ, so the grid keeps its scroll position when a
  file is deleted. A changed order, such as a new sort key, resets the model. The current image
  and the selection are kept by name. If the current image is gone, the one that took its place
  becomes current.
* Sorting is by name, date modified, size or type, ascending or descending, and is remembered.
  EXIF date and rating wait for metadata that can be read in the background.

* The path bar lists subfolders on a worker, so a slow network folder cannot stop the window.
  It lists them in a scrolling popup rather than a menu, which creates an item for every
  folder. History belongs to `BrowseContext`, and returns to the image that was current.

* Going straight to a folder, as from the command line, makes `QFileSystemModel` know only the
  chain leading to it, so the tree could not reach anything beside it. `readParentsOf` reads the
  parents in full, in the background, and the folder is then centred as they fill in above it.
* Revealing a folder in the tree is not in the background: `QFileSystemModel` asks the shell
  about each folder on the way, on this thread, a noticeable part of the start on Windows. So the
  browser's tree reveals only while it is shown, and only once the window has drawn what the start
  gave it (`windowDrawn` in `Main.qml`, the first `afterAnimating` after the start, or a second
  without one for a window started minimised). Started on a picture, it reads nothing until the
  browser is shown. Measured with VTune: the rest of the start is Qt's (every installed font read
  for the fallbacks, a Direct3D 9 query for QTBUG-50371, the Direct3D 11 device) and stays.
* The buttons to move around stand apart from the path, with arrows unlike its carets, because
  they looked like part of it. One star holds favourites and recent folders, kept by `FolderLists`.
* The folders and the preview each have a caption (`PaneHeader`), so they read as panes alike.
  Only the preview collapses, and its caret is at the right, so that both captions start at one
  place; the tree collapsing would leave nothing to browse by.
* In the large view the wheel moves between images and Ctrl+wheel zooms. The preview has no other
  use for the wheel, so there it keeps zooming, which also works with Ctrl.
* Zoom goes by steps on one ladder, three to a doubling (2^(k/3), x1.26 each), through 25, 50,
  100, 200 and 400% exactly: + and - and a wheel's notch (`zoomStep` in core). From a zoom
  between rungs, as fitting leaves it, a step goes to the next rung. Before, each step was x1.25
  from wherever the zoom was, so 100% went on to 195 and 244 and never met 200.
* A touchpad zooms smoothly, a doubling for a swipe of three notches' worth, and holds at 25,
  50, 100, 200 and 400% for a tenth of a doubling on each side (`detentZoom`), with the rest of
  the way stretched so that the zoom never jumps. Steps made it easy to land on those but lost
  the smoothness; smooth alone made them hard to land on. It is told from a wheel by the device
  the system names, or by the phases and pixel distances of its scrolls, which wheels do not
  send.
* Keys go to what has the focus. In the browser the thumbnails and the folder tree each handle the
  arrows, Home, End, PgUp, PgDown, Backspace and Enter themselves, and start with the thumbnails;
  the window's shortcuts keep only what means the same everywhere, and moving between images in
  the large view. The tree takes F2 and Del from the window's shortcuts (`Keys.onShortcutOverride`)
  for the folder, and Shift+Del too, so that it never deletes the files instead. The keys return to
  the page when a dialog closes, a tool ends or the path bar is left with Enter or Esc: a hidden
  text field otherwise keeps the focus and swallows the arrows. Moving through the tree opens
  folders without unfolding them, as file managers do; unfolding is Right.

* Dialogs are drawn inside the window, which the system does not decorate, so `AppDialog` brings
  a frame, title bar and shadow. Messages share `MessageBox`: caption, text, an icon for info,
  question, warning or error, and buttons, with Enter, Esc and Ctrl+C as in standard message boxes.
  The icon is Tabler's filled one, in the accent for info and questions and in the warning or
  danger fill for the others, the sign cut out of it: filled shapes stay clean at 32 pixels,
  where lines drawn for 24 would blur.
* Qt Quick menus neither show shortcuts nor grow with their items, so `AppMenuItem` shows the
  action's shortcut dimmed on the right, as `KeyNames` writes it for the system, and `AppMenu`
  takes the width of its widest item.

## File operations
* Trash uses `QFile::moveToTrash`: the Recycle Bin on Windows and the freedesktop Trash on
  Linux. The latter is a folder layout rather than a service, so it needs no particular
  desktop and works on Hyprland and Sway as on KDE and GNOME. File managers see those files
  in their trash.
* If a file cannot go to the trash, the error says so and the file stays. Shift+Del deletes
  files permanently for such cases. It always asks, naming the files, with No focused, and the
  answer applies to the files named even if the selection changes. Folders can only be trashed.
* The trash takes no confirmation, because it can be undone there. A folder does ask, as it
  can hold far more than the user sees. Home, its parents and drive roots are refused.
* One job runs at a time per `BrowseContext`, in the background and cancellable between files.
  Failures are collected per file and the rest continues. Afterwards the folder is scanned
  and new files in it become the selection.
* Existing files are never overwritten in place. On a conflict the user chooses skip, replace
  or keep both, and replace sends the old file to the trash first. A file copied onto itself
  gets a free name, and one moved onto itself stays.
* Copies keep the modification time, so they still sort by when they were taken.
* Folders can be created, renamed and trashed from the tree, but not yet copied or moved.
* The folder is watched and scanned again 200 ms after changes stop coming in. F5 does it
  by hand, for network folders that do not report changes.
* Thumbnails drag out as files (`text/uri-list`), the selection or the one under the pointer, to
  any application or to a folder of the tree. The drag is a copy unless Ctrl, Shift or the other
  side asks for a move, as in file managers. It is started by `BrowseContext::dragFiles` rather
  than Qt Quick's `Drag`, which offers no default action and so makes a move the default. A move
  is never finished here by deleting: the other side moves the file, or it stays a copy, as with
  Explorer moving between disks.
* Files dropped on a folder of the tree are copied there, or moved when the drop asks for it,
  through the same path as Copy To and Move To. The other side is always told it was a copy, so
  that it never deletes a file that was skipped here. The folder the files are all in already,
  and a folder dropped into itself, are refused. Dropped on the rest of the browser, files go the
  same way into the folder shown. A folder dropped there opens instead, as folders cannot be
  copied yet, and a file dropped on the large view opens. Over the tree only a folder takes a
  drop.

## Lossless JPEG tools
* Rotate 90° either way, 180°, flip either way and apply the EXIF orientation. Each works on
  the image as shown, so the EXIF orientation is applied first and the tag is reset to 1. The
  menu is enabled only when every target is a JPEG, judged by extension, and the decoder
  reports any file that is not one.
* The DCT blocks are moved and mirrored with the libjpeg coefficient API, so nothing is
  decoded or recompressed. TurboJPEG's transform would do the same, but its header is not
  in every distribution's libjpeg package, and this needs only `jpeglib.h`. The output matches
  `jpegtran -perfect` and `jpegtran -trim` pixel for pixel for 4:4:4, 4:2:2, 4:2:0 and 4:4:0,
  baseline and progressive. Progressive files stay progressive; baseline ones get optimized
  Huffman tables, so files come out a little smaller.
* An edge that has to move must end on a whole block, 8 or 16 pixels. Many cameras do not
  give such sizes (4592x3448 has 8 extra rows), so trimming, up to 15 pixels, is offered in
  the menu and the confirmation. Without it such a file is reported and left as it was.
* Markers are copied, with the EXIF pixel dimensions updated. `tiff:Orientation` in XMP is
  reset to 1 in place, by finding it in the text, so no XML parser is needed and the packet
  keeps its size; a packet binding the TIFF namespace to another prefix is left alone, as are
  the pixel dimensions XMP may repeat. The EXIF thumbnail is unlinked,
  as it would show the old orientation. The MPF index and anything after the end of the image,
  such as the previews some cameras append, are dropped, as their offsets no longer hold.
* Files are replaced through a temporary file and a rename, keeping permissions. The
  modification time changes, so thumbnails are made again. The view showing an edited file
  loads it again.
* The files change in place, so the first use asks, with an option not to ask again. The menu
  turns asking back on.
* They are disabled on an image with edits in effect, even saved ones, as they would change the
  file while the view shows the edits; undoing them makes the tools available again.
* Convert to JPEG XL repacks the coefficients with libjxl and stores what rebuilds the original
  file. Each result is rebuilt and compared byte for byte before it is written, and a file that
  does not come back the same is reported and not converted. The new file keeps the JPEG's
  modification time. An existing `.jxl` is never overwritten. The originals can go to the
  trash, each only after its own conversion succeeded, and the dialog turns into a warning
  when that is on.

## Writers
* `encodeImage` and `writeImage` in core write JPEG, PNG, TIFF, WebP, AVIF and JPEG XL. Each format
  has its own options struct, and the struct passed chooses the format. Save As uses them.
* Defaults: JPEG quality 90, 4:2:0, progressive. PNG level 6. TIFF Deflate with a predictor.
  WebP quality 85, effort 4. AVIF quality 70, speed 6, 4:2:0. JPEG XL distance 1, effort 7.
* Lossless: PNG and TIFF always, WebP and JPEG XL as an option. Lossless AVIF and lossless
  JPEG are left out, as almost nothing uses them.
* Depth: each format keeps what it can. 16-bit stays 16-bit in PNG, TIFF and JPEG XL, becomes
  10-bit in AVIF, and 8-bit in JPEG and WebP. Float stays float in TIFF and JPEG XL and becomes
  16-bit in PNG and AVIF, taking 0 to 1 as the range. Alpha is written where the format holds
  it (see "Transparency"); without alpha the fourth channel is never written.
* Images whose pixels are all gray, at any depth, are written as grayscale where the format has
  it (JPEG, PNG, TIFF, JPEG XL). An RGB profile then becomes a gray one made with lcms from its
  green curve and D50 white. For a matrix profile with one curve for all three channels, which
  covers sRGB, Adobe RGB and Display P3, that shows every gray exactly as before. Other RGB
  profiles keep the pixels RGB. WebP and AVIF have no gray here.
* The ICC profile is written when its colour space matches the pixels; without one, PNG gets
  an sRGB chunk, AVIF sRGB colour codes and JPEG XL an sRGB colour encoding. Lossy JPEG XL
  stores a profile it recognises as a compact description and gives back an equivalent one,
  not the same bytes.
* EXIF is written to JPEG, PNG (eXIf), WebP, AVIF and JPEG XL, with the orientation reset to 1,
  the pixel dimensions set and the thumbnail unlinked, as the pixels are written as given.
  Not to TIFF yet, where it needs its own directory.
* XMP is written as given, with `tiff:Orientation` reset the same way as in the lossless
  JPEG tools: APP1 in JPEG, an uncompressed iTXt chunk in PNG, tag 700 in TIFF, the XMP chunk
  in WebP and an `xml ` box in JPEG XL; AVIF through libavif. A JPEG packet longer than one
  marker (about 64 kB) is left out, as it would need extended XMP. IPTC is not written.
* Files go through a temporary file and a rename, and an existing file is replaced only when
  asked.

## Save As
* File > Save As (Ctrl+Shift+S) works on one image, the current one in the viewer or the one
  selected in the browser. The file chooser picks the name, and the extension picks the format.
  A second dialog then shows that format's options, remembered per format, and what to do with
  the metadata.
* `saveSubimage` in core opens the file again by path, so the view and its levels are not
  involved, decodes the page at full size, turns it upright as shown, and writes it with the
  writers. It runs as a file job, with its progress shown, and the new file becomes the current
  one, so the viewer shows the result. A view showing a replaced file loads it again.
* The page shown is saved; an animation saves its first frame. An image whose full-size pixels
  would take over 2 GB is refused, as it is held whole two or three times while saving.
* Colours are not converted: the pixels keep their colour space and the profile goes with them,
  including one made from what the file says (CICP, PNG chunks, Adobe RGB from EXIF).
* The readers keep the EXIF block and the XMP packet as stored (`rawExif` and `xmp` in
  `SubimageInfo`): JPEG APP1, PNG eXIf and uncompressed iTXt, WebP chunks, AVIF through libavif,
  JPEG XL boxes and TIFF tag 700. A TIFF file's EXIF is not kept, as libtiff gives fields rather
  than bytes; it would have to be rebuilt.
* Keeping camera data is the default. Removing the location empties the GPS directory, zeroing
  its values as well so that no trace stays in the bytes, and overwrites the `exif:GPS*`
  properties in XMP with spaces, which keeps the packet's size and its XML valid. Place names
  typed into XMP stay.
* Saving a JPEG as JPEG compresses it again, and the dialog says so and points to the lossless
  tools.
* The format's options could still move into the chooser, so that saving is one window.

## File chooser
* Opening, saving, Copy To and Move To, the display profile and `.cube` files all use a chooser
  of our own (`FileChooser.qml`) rather than the system's or Qt's dialog. The dialogs those give
  differ per platform and behaved badly where it matters: choosing another type left the
  extension of the name as it was, and the save button acted on a folder selected in the list,
  opening it rather than saving.
* It is drawn inside the window, at most of its size, and is modal, so window shortcuts do not
  see what is typed into it. Its parts come from the browser: the path bar with its crumbs,
  subfolder menus and history (with its own browsing context, and without adding the folders
  to the recent ones), and the folder tree, made only while the chooser is shown since each tree
  watches the file system. On the left above the tree are the places (`FolderLists::places`:
  home and its usual folders, the disks, leaving out what the system mounts for itself and parts
  of the system disk such as Btrfs subvolumes), the favourites and the recent folders.
* The files come from `FolderListing`, a list model of one folder read in the background and
  again when the folder changes: folders first, hidden entries left out, names in natural order,
  the type from the MIME database. `FileListView.qml` shows it either as names in columns that
  scroll sideways (brief) or as rows of name, size, type and date with headers that sort
  (details); the choice is remembered. It is meant to serve elsewhere too, such as a list view
  in the browser.
* Saving takes the name typed, in the folder shown, and nothing else. A file clicked in the list
  only fills in the name. Choosing another type replaces the extension of the name with the
  type's, or adds it; typing a known extension chooses its type; a name without a known one gets
  the type's. A name of a folder opens that folder and leaves the file name as it was. An
  existing file is replaced only after asking, and saying no keeps the chooser open.
* Folders can be made, renamed, moved to the trash and opened in the system's file manager from
  the chooser as from the browser: the folder tree's menu, F2 and Delete, and a New Folder button
  by the path bar (Ctrl+Shift+N). Both use one `FolderMenu.qml`, with its `NameDialog.qml` and
  trash question, acting on their own `BrowseContext`, so the two cannot drift apart. A folder
  made in the chooser is opened at once, as that is where the user means to save; the browser
  stays where it is. Problems from these jobs show in the chooser's problem line.
* The list of files has a menu too (right click, or the Menu key), `ChooserEntryMenu.qml`: on a
  file Open With (where the system has a chooser of applications), Rename and Move to Trash; on
  a folder Rename and Move to Trash, asked as in the tree; on any of them and between them New
  Folder, Open in File Manager for the folder shown, and Show Hidden Folders. Files go to the
  trash unasked, as in the browser. F2 and Delete do the same while the list has the keys, and
  never from the name field or the list's filter, where they edit the text; the menu shows
  these keys without owning them, as an action's shortcut would act on whatever entry the menu
  was last opened on. `OpenWith` uses only Qt and core, and joined the reusable files for this.
* Show Hidden Folders is the program's one switch here too (Ctrl+H, except in a text field).
  The chooser reads no preference: it asks with `showHiddenRequested`, and `AppFileChooser.qml`,
  the chooser as the program uses it everywhere, turns the preference.
* Opening: Enter or a double click opens a folder or opens the file; the button does the same
  for a name typed or the entry selected. Choosing a folder chooses the folder selected, else the
  one shown, and the button names it.
* Types are given as `{label, extensions}` rather than filter strings, so nothing parses labels.
* The browser has the same places at the end of the star menu in the path bar, under a heading
  that folds them away and is remembered, rather than as a panel of their own.
* Not yet: selecting several files, typing to jump to a name, icons other than a drawn folder,
  and `~` for the home folder in a typed name.

## Clipboard
* Copy puts files on the clipboard as URLs, also in the format file managers on GNOME look for.
  A single file is also added as an image, in sRGB and at most 16384 pixels along its longer
  edge. It is decoded on a worker and added a moment later, because clipboard managers ask for
  the data at once, and decoding then would stop the main thread.
* Paste with files copies them into the current folder. Otherwise it saves the image as a new
  file named after the time, such as `2026-12-24_125959.png`, adding `_1` if taken. PNG is fixed
  until the configuration dialog exists.
* Cut puts the files on the clipboard marked as cut, as file managers do: `cut` in GNOME's format,
  `application/x-kde-cutselection` for KDE, and the "Preferred DropEffect" of a move on Windows.
  Nothing happens to them until they are pasted, and it is the application that pastes which
  moves them. No image is added, as the files are to go. Pasting files cut here or in a file
  manager moves them into the current folder and empties the clipboard, as they are no longer
  where it says.

## Comparing
* Two pictures of the same size are shown one each side of a vertical line that can be
  dragged: View > Before and After (B) for an edited image, and View > Compare Two Images for
  two images chosen in the browser, the one shown against the other. Holding O, or the toolbar's
  Original, shows the picture before editing alone while held.
* The line is a fraction of the view's width, so it stays where it is while zooming and
  scrolling. Both views zoom and scroll together whichever one is used: `ImageView.linkedView`
  copies the viewport each way while both show pictures of the same size, and a view that
  loads takes its partner's zoom and place instead of fitting.
* Each side is a whole `ImageSurface`: the second is clipped left of the line
  (`ImageSurface.clipLeft`) but keeps its full size, so its geometry, resampling and colour
  preview are unchanged, and the mouse left of the line reaches the picture under it.
  `CompareSplitter` does the linking, clipping, handle and labels for any two surfaces.
* Before is the file's page without edits, read from the same decoded source as the view
  (`ImageView.showPictureOf`), so nothing is read again. While adjusting colours it is the
  picture without the preview instead, which is always the same size and is what the sliders
  change. Applying ends it, as cancelling does: it went on against the result before, with a
  before that was then neither the original nor the result, held in memory by the second view,
  and the split staying once the panel had closed looked like a leftover.
* Pictures of different sizes are refused with a message, as cropping, resizing or
  straightening make them, and so are two files of different sizes. Comparing ends on another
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
* A click or drag reads; releasing remembers the pixel read last. Arrows move by one pixel and
  only read; Enter remembers. The right button pans and the wheel zooms, as in crop.
* Remembered colours are kept in the settings, newest first, up to 48, without repeating the
  same pixel twice in a row. Clicking one shows its values and copies its hex.

## Editing
Built so far: the edit list with undo, crop, resize, straighten, grayscale, saving over the original and
the question before leaving an edited image. Still planned lists the rest.

* `Document` in core holds one page of an opened file and its edits. The page is decoded once
  at full size and turned upright, and edits apply to that, in coordinates of the upright
  picture. A crop is a view of it, so it costs no copy. Each change hands the view a new source
  of one upright page, with the original's metadata saying it is upright, so the view, the
  histogram and Save As work unchanged.
* Editing is allowed wherever Save As is: images small enough to be saved whole. What a palette or alpha image loses is what Save As loses anyway.
* The view keeps the edits of the page shown. Moving to another image, page or folder, back to
  the browser, quitting, and the file operations that change the file on show (rename, trash,
  delete, move, the lossless JPEG tools) ask first: Save (as), Discard or Cancel. Saving to the
  same name replaces the file, after the file chooser's question, and the view reloads it.
* After a crop the view fits the image again, as the old zoom and position mean little for the
  new picture.

### Tools drawn on the image
* Crop and straighten each had their own copy of the view binding, the coordinates and the
  panning, and the probe a third in QML. `ImageOverlay` now holds what they share, and all
  three derive from it, so the next tools (measurement, annotations) start from it.
* The base owns the view, the mapping between image pixels and the item, panning (the right
  or middle button, or the left one with Space held) and telling a drag from a click. Its
  mouse and key handlers are final: a tool sees only a press, drag and release of the left
  button, and keys other than Space.
* Each tool keeps its own model in C++, in pixels of the image as shown, and paints it with
  `QPainter`. Drawing in QML over a C++ model would put the geometry in two places.
* A painted item redraws its whole layer on the CPU when the view moves. That has been fast
  enough; if it stops being so, the base can change how it draws without the tools changing
  what they draw.
* Tools may look different. Crop and the probe's frame are drawn on whole device pixels.
  The base draws the common look for the rest: a thin line of a colour over a wider dark one,
  and round grips. Arcs and text join them when a tool needs them.
* Painted C++ items cannot read the QML `Theme`. The page makes one `OverlayStyle`, fills it
  from `Theme` and gives it to every tool, so `Theme` stays the one place for colours. Colours
  only one tool has, such as straighten's two for vertical and horizontal lines, are
  properties of that tool, set from `Theme` the same way.
* The last colours written into pages and overlays moved to `Theme` on 2026-11-13: the frame,
  scrim and shadow of a dialog, the carets, the scroll handles over the image, the glyph of a
  message box, and through `OverlayStyle` the surround and grid of straighten's result and the
  pattern standing in for a pixelated box. The pattern and the dialog frame changed a shade by
  taking colours that were already there. Left where they are, on purpose: the magnifying
  glass cursor, black and white like a system cursor; and the number on a numbered point,
  dark or light by the colour under it, which is drawn into the picture.
* What is drawn on pictures does not follow a light or dark palette: it has to show on
  photographs, not on panels.
* No shape or style model yet. It waits for the decision on how annotations are stored.

### Panels of the tools
* Crop, straighten, adjust, annotate and the probe each had their own copy of the same sheet:
  the background, the block against the mouse, the heading, the column, and at the bottom
  Reset, Cancel and Apply, while the page repeated the slide from the right five times.
  `ToolPanel` now holds all of it, and a tool's panel derives from it and adds its rows.
* The base has the buttons every tool ends in, Cancel and Apply, and one more on the left
  where a tool asks for it by giving it a text; so far that is always Reset. The apply button
  can be renamed (Crop) and disabled. A tool that changes nothing (the probe) turns the
  buttons off.
* The rows scroll, in the base, when the window is too low for them (Annotate with text's
  options is taller than a window that is not full screen). The heading and the buttons stay
  in view. It scrolls only when the rows do not fit, so a drag on a panel that fits is never
  taken for scrolling, and a field reached with Tab is scrolled into view.
* The scroll bar sits in the panel's right margin, so the rows are as wide whether they scroll
  or not. They used to narrow to make room for it, and a panel of wrapped text that only just
  fitted then switched between the two widths each frame: the Straighten panel did so with
  the program's own controls, and pictures stopped loading.
* The rows are the default property, so a derived panel reads as a list of its controls. Only
  items become rows: `Settings`, `Binding`, `Connections` and the like may sit among them. A
  dialog a panel opens must not be an item among the rows; Adjust makes its chooser of colour
  tables on first use instead.
* The page says only whether a panel is `revealed` and whether to animate. The place and the
  slide are the panel's.
* The slide animates how far the panel is in, from 0 to 1, not its x, which is worked out
  from that and the page's width. Animating x animated every resize too: a hidden panel, kept
  just past the right edge, trailed the edge into view while the window grew, and a shown one
  lagged behind it. The Info panel slides the same way.
* The Info panel is not one of these: it is no tool, it scrolls, and it has no buttons.

### Choosing a typeface
* Some fonts install each weight, width and slant as a family of its own: Iosevka alone listed
  about fifty, "Iosevka Extralight Extended Oblique" among them. A family is left out when it
  is another family's name followed by style words only (Light, Extended, Oblique, and the
  short forms fonts use: Lt, Ex, Obl, SmBld, ...). Iosevka Term, Inter Display and PT Sans
  Caption stay, as they are designs of their own. Here that took the list from 358 to 127.
  The styles left out cannot be chosen; Bold still can. A second list of the family's styles
  in place of Bold would bring them back, if missed.
* The typeface is chosen in `SearchCombo`: a combo box that opens with a field on top and the
  families that fit what is typed below it, best first and with the letters matched bold and
  underlined, each drawn in its own font. A tree of families and styles was considered; with
  styles folded, the list is short enough that typing a few letters finds any.
* The matching (`core/fuzzy_match`) follows how fzf behaves, written from its description: the
  letters in order, scored per letter with bonuses for the start of a word and for letters
  together, and a cost for gaps; ties go to the shorter name, then the order given. Words of
  the query separated by spaces each match anywhere. Its numbers are fzf's, so that it ranks
  as people used to fzf expect. It depends on nothing else in the program, nor does
  `SearchCombo` on fonts, so both can serve other long lists, or other programs.
* Words of the query may carry fzf's marks: `'word` for the letters together, `^word` and
  `word$` for the start and end of the name, `!word` to leave names out. They cover what a file
  list wants of regular expressions (a type of file, a prefix, leaving something out) and still
  mark what they found, which regular expressions would complicate; a half-typed regular
  expression is also often invalid. A word that is only marks asks for nothing yet, so typing
  one does not empty the list.
* Lists of files filter as they are typed (`FilterField`), fzf style, but keep their own
  order rather than putting the best fit first: the order a file list is sorted in (by name,
  date) means something, rows jumping about with each letter are hard to follow, and photo
  names (`IMG_1234`, dates) score much alike, so ranking them looks random. The best fit, the
  first of equals, becomes current, so Enter opens it. The letters matched are marked, and
  names are drawn as plain text while nothing is typed, as marked text costs more to lay out.
* The field takes no room until asked for, unlike a search bar: it floats over the list's lower
  right corner, away from the matches, which are listed from the top. It opens by its button,
  Ctrl+F or /, and in the file chooser by typing in the list; in the browser single letters
  are already shortcuts. Esc clears it. A filter is for the folder it was typed in.

### One tool at a time
* The viewer page had a flag for each tool (`cropping`, `probing`, `straightening`,
  `adjusting`, `annotating`), and every function that started a tool cleared the other four by
  hand, as did leaving the image or the page. A sixth tool would have meant editing them all.
  The page now has one `tool`, a name or empty; the flags are read from it, so nothing can
  set two.
* `leaveTool()` ends whatever tool is at work without applying it, with the cleanup Adjust and
  Annotate need. Starting a tool leaves the one before it this way, then names itself.
* While a tool is open, the other tools cannot be started: their keys and menu entries are off
  until it is applied or cancelled. Switching straight from one to another dropped what was
  done in the first; the way is view, tool, back. The probe, which changes nothing, still
  closes on its own key.
* Each tool keeps its own start, apply and cancel under the old names, as what they do
  differs: Crop reads its rectangle before it ends, Adjust ends before it applies, the probe
  outlives an edit, and comparing goes with Adjust and no other tool.
* Enter and Esc are the page's to decide, so the window has one shortcut for each instead of
  one per tool. `applyTool()` applies the tool at work, and `enterApplies` says when Enter may:
  not in the probe, and not while a field of the panel has the keys. `stepBack()` takes one step
  back (a selected shape let go, an editing tool given up, a comparison ended, the probe
  stopped) and says whether there was one; only when there was none does the window leave full
  screen or the image.
* The rule stays in QML: it is state of the page, and each step calls into a panel or an
  overlay there. If it grows conditions worth testing apart from the page, it moves to C++.

### Annotations
* Annotations are burned into the pixels when applied, as one edit in the edit list, so undo,
  Save and Save As treat them like any other edit and every format can hold them. Keeping
  them editable after saving would need a sidecar or a metadata block, and is left open.
* While being made, a shape is a kind, a list of points in image pixels and a style
  (`core/shapes.h`). Moving, selecting and removing are written once for all kinds. A kind
  decides where it is grabbed and what moving a grip does, since grips are not always points:
  a rectangle has four corners from two points, and a freehand stroke the corners of the box
  around it. Measurement is to reuse this, with rules such as lines kept parallel in the
  same place.
* Sizes are in image pixels, so a shape looks the same at any zoom and in the saved file.
* A highlighter is a style, not a kind, so rectangles and polygons can both be one. It
  multiplies, as ink does: white paper turns yellow and black text stays black. On dark
  pictures it barely shows; replacing the hue would suit those and may be added as a mode.
* Shapes are drawn by Qt, which has the fonts and curves, into an 8-bit layer, and the core
  blends the layer into the picture (`core/image_layer.h`), so a 16-bit picture stays 16-bit.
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
* The dark edge and the shadow are made from the pixels the shape covers (`core/coverage.h`),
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
* The colours offered are the nine of ColorBrewer's Set1, then white and black. Set1 is a
  known set of colours that stay apart from one another, which is what marks on a picture
  need; white and black are added as the two that show on almost any photograph. The first
  row was picked without a source. Using the values asks for no credit in the program; the
  source is named in `Theme.qml`.
* Still to come: polygons, freehand strokes, a marker mode for dark pictures, and asking
  before shapes not yet applied are thrown away.
* Later, smaller: text size in points or pixels as a choice in the settings dialog, once it
  exists; a direction for the shadow in the panel; keeping each shape's edge and shadow
  between paints; any colour and not only the fixed row, and the colours remembered by
  the probe offered as swatches here too.

### Crop
* A mode of the large view rather than a window of its own, so zoom, panning and full screen
  stay as they are. Its panel takes the place of the info panel, and at full screen it comes
  and goes with the mouse at the right edge in the same way, over the image.
* The rectangle is in whole pixels of the upright image, and dragging puts edges on the nearest
  pixel boundary, so at a high zoom they sit exactly between pixels, as screenshots need. The
  fields set the same numbers.
* Ratios: free, the image's own, 1:1, 5:4, 4:3, 3:2, 16:10, 16:9, each screen connected by its
  size in pixels, A4, Letter and a custom one, each in landscape or portrait. Wide screens are
  rarely the 21:9 they are sold as (3440 x 1440 is 43:18, 3840 x 1600 is 12:5), so for
  wallpapers the screen's own size is the ratio that fits. A screen starts the way it stands.
  The choice is kept by name, so screens coming and going do not shift it. Whole pixels rarely allow an exact ratio, so the side that is
  dragged follows the mouse and the other is rounded to the nearest pixel. Changing the ratio
  fits the largest rectangle of it inside the current one.
* With a ratio, an edge sets the size and keeps the rectangle centred across it; a corner keeps
  the opposite corner. Dragging past the opposite edge turns the rectangle over. A handle keeps
  the offset at which it was grabbed. Dragging on the image outside the rectangle draws a new
  one, once the mouse has moved a few pixels, so a click changes nothing. A press outside the
  image takes the edge or corner on that side, as aiming just past an edge is common.
* The wheel zooms. The right or middle button, or the left one with Space held, pans, as the
  left button belongs to the rectangle; not every mouse has a middle button. Enter applies, Esc cancels. Enter in a field takes its value and
  gives the keys back to the image, so a second Enter applies.
* Handles stay a fixed size on screen and are computed per shape from a few stored values,
  rather than solving constraints, which is also how measuring tools would work.
* Free rotation is part of Straighten, below.

### Resize
* A dialog, as there is nothing to drag on the image. Width and height keep the image's ratio
  by default; presets are the screens, long edges of 3840, 2560, 1920 and 1280, 50% and 25%.
* The size typed is the size made. Keeping a ratio by rounding the other side gives sizes such
  as 1558 x 1200, so a target such as a screen is taken exactly: within a pixel of the image's
  ratio it stretches by less than that pixel; beyond it the dialog asks whether to fit inside,
  crop the middle to fill it, or stretch, and remembers the answer.
* Wallpaper is two steps: crop at the screen's ratio where the picture should be, then resize
  to the screen's size, which is then within a pixel.
* It uses the Magic Kernel Sharp resize of thumbnails, in linear light for 8-bit images, on
  the full-size picture. The edit keeps the size and whether to fill, so undo and replay give
  the same result. Sizes are limited to what can still be saved whole.

### Straighten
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
* Planned: an amount below 100% for verticals, as fully parallel verticals in a tall building
  can look wrong; a 4-corner mode that maps a chosen quadrilateral to a rectangle, for a document
  or a painting; and the level data some cameras store (roll and pitch in maker notes, the
  gravity vector of phones, gimbal angles of drones) as a starting point.

### Grayscale
* Two ways, as a submenu that applies at once, since undo makes comparing them cheap. Luma
  weighs R, G and B as stored by Rec. 601, as JPEG does for Y. Perceptual lightness keeps the
  L of Oklab and sets the chroma to zero; with a and b at zero Oklab returns equal linear R, G
  and B of L cubed, so the gray is that value encoded, and grays stay exactly as they were. It
  follows how bright colours look: saturated blue comes out dark and yellow light.
* Lightness assumes the sRGB curve and primaries, also for 16-bit and float images; with
  another profile it is an approximation.
* The result keeps its format with R, G and B equal, so the other edits and the view work as
  before. Saving writes it as one gray channel where the format allows, as for any gray pixels;
  see Writers.
* The same Oklab conversion is meant for a later lightness, chroma and hue adjustment, of which
  grayscale is chroma at zero.

### Rotate and flip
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

### Still planned
* A document is a base image, an edit list, an optional file path and an unsaved flag.
* The edit list is the first thing to build for editing, before any individual tool.
* Edits are stored as operations with parameters, not pixel copies. Undo and redo move a
  position in the list, and undoing replays from the nearest checkpoint.
* Checkpoints are rendered results kept under a memory limit. Losing one only costs a replay.
* Snapshots are named points in the list. "Unmodified" and "last saved" are two of them.
* Some operations carry their own pixels, such as a pasted layer. These pixels count
  towards the memory limit.
* If the list holds only rotate, flip and crop, saving a JPEG could stay lossless. Not done:
  edited JPEGs are encoded again; see "Rotate and flip".
* An edited image is an `ImageSource` wrapping the base, so views work unchanged.
* The same edit list can drive batch tools and "repeat last edit".
* Images must fit in memory to be edited at first. Gigapixel TIFFs stay view and export
  until per-tile editing exists.
* Each opened image says whether it can be edited, and if not, why, so the UI can disable
  the tools and show the reason. Editing is refused for images that are too big, and for
  images the viewer shows but does not fully keep: palette and 1-bit images, those read
  through a conversion to 8-bit, and those with alpha or extra samples, which are dropped
  on reading. The default is read-only, and a format is allowed once it survives saving.
* Saving a multipage or pyramid file back must keep its other pages and levels. Until it
  does, such files can only be saved as a new file.
* Saving writes a temporary file and renames it over the target.
* Star and delete metadata write directly to the file without touching pixels, so they do
  not recompress it. File operations such as rename, move and trash are outside the undo
  stack.

### Leaving an image with unsaved changes
* It must not be possible to leave an unsaved image in the current tab without deciding:
  moving to another image or folder asks to save or discard, or stays put. If tabs are
  added, other tabs can be used freely, since each keeps its own unsaved document.

### Closing the window during a file job
* Closing while a file job runs (copy, move, metadata, Save As and the rest) asks first:
  Close When Done, Stop and Close, or Cancel. It used to stop the job silently before its
  next file, leaving it half done without a word.
* Either way the window stays open until the job has ended, then closes by itself. Waiting
  there rather than in the job's destructor keeps the progress showing, and the window never
  seems to hang on the job's last file, such as a large conversion.
* The job question comes before the one about unsaved edits, as saving is itself a job.

### Images without a file
* Screenshots and scans will be documents with an in-memory base and no path. Clipboard paste
  is not one of them: it writes a file straight away, see Clipboard.
* "Unmodified" is the image as it arrived. The first save asks for a name and format.
* They count as unsaved even with no edits, because they exist nowhere else.
* The base is written to the cache folder on arrival and removed after saving or
  discarding, so the next launch can offer to recover it.
* They are outside the folder's grid and next/previous, so they suit one tab each, named
  like "Untitled 1". Until tabs exist they open in the large view.
* `ImageView` will need to accept a document as well as a path.
* Without an embedded profile they are assumed to be sRGB.
* Screenshots (XDG desktop portal, Windows API) and scanners (SANE, WIA) belong in the
  system integration plugin. Check SANE's licence terms first.

### Plugins
* For extensibility, and so filters and formats can be prototyped without rebuilding the
  application.
* There are three kinds, each with its own small interface: filters, metadata interpreters
  and decoders. All go through a versioned C API loaded at run time. No C++ standard library
  or Qt types cross the boundary.
* Each plugin exports one init function, which checks the API version and registers what
  the plugin provides through a host callback. Load-time constructors are avoided.
* Plugins load once on a worker thread at startup and stay loaded until exit, with no
  dependency ordering between them.
* Plugins load only from folders the user configures, with no paths built into the app.
* Plugins run inside the application process, so a crash takes the application down.

Filters:
* A filter describes its parameters and the host builds the UI, so plugins need no Qt and
  the edit list can store the values.
* A filter declares its name, parameters, one pixel format and how many neighbouring pixels
  it needs, and receives input and output buffers of the same size. The host converts to and
  from that format, so a prototype needs one code path, not one per bit depth.
* A filter can provide a cheap check of whether it applies to an image, given its format,
  size and metadata.
* A filter can read metadata entries by key, including those an interpreter plugin produced.
  The host hands them over, so filters depend on metadata, never on other plugins.
* Built-in filters use the same API, so it stays honest and serves as public examples.
* Tools that change the image size or need drawing on the image, such as crop and
  straighten, are not filters and stay built in.

Metadata interpreters:
* An interpreter explains metadata in formats the application already opens, which it keeps
  but cannot read itself. It needs no decoder of its own.
* It declares what it reads: TIFF tag numbers, an XMP namespace, a PNG chunk name, or a JPEG
  APPn marker with the signature it starts with.
* The host hands it the raw bytes of those blocks (see Metadata). It returns entries, each a
  group, label, value and unit, which the info panel shows beside the built-in ones.
* It can also answer normalised facts, such as physical pixel size and capture time, and its
  block then takes part in the rules for which block wins, like any other.
* Interpreters only read. Writing stays with the host, which writes the original bytes back.

Decoders:
* A decoder maps onto `ImageSource`: open a file, list subimages, read tiles. It also adds
  file extensions and metadata, so neither can stay a fixed list.
* It hands over metadata as blocks, the same way an interpreter's input arrives, so the two
  share that half of the API.

Left out for now:
* Commands on a selection of files, such as batch conversion and geotagging. They are built
  in first, against an internal interface that takes a list of files, their metadata and
  parameters. A plugin API can be cut from them once several exist.

### Saving over the original
* File > Save (Ctrl+S) overwrites the file with the edited image; no copy of the original is
  kept, neither in the trash nor beside it. Each save warns first, with Overwrite, Rename and
  Cancel, and Cancel has the focus, so Enter does not overwrite. Rename asks for a name in the
  same folder, suggesting `name-edited.ext`, and saves there, leaving the file as it was.
* It saves in the file's format with the options last chosen for that format in Save As, so it
  is one question rather than two. A JPEG is compressed again, as with Save As.
* A file in a format there is no writer for, or with more pages than the one edited, goes to
  Save As instead, as writing it back would lose what cannot be written. Stored lower levels of
  a pyramid are not written back; editing is limited to images small enough not to need them.
* Save in the question asked before leaving an edited image is this Save, warning included.

### Colour adjustment
* Edit > Adjust Colours (A) is one edit, `ColorEdit` in `core/color_edit.h`, with stages in a
  fixed order: white balance and exposure in linear light, then tone in stops; a tone curve on the samples as stored, the same for R, G and B (levels: input
  black and white, gamma, and the output range, which can lift black to gray); a lightness curve
  and a chroma gain in Oklab; a colour cube; then encoding back.
* The panel is in sections stacked in the order the stages run, so that reading order is
  processing order: White balance, Exposure and tone, Colour in Oklab, Colour table. Exposure
  is applied with white balance, in one matrix, but set in the section of tone (2026-12-04): the
  graph there shows exposure and tone as one curve, it is light rather than colour, and a gray
  picture then has the whole section of white balance unavailable rather than one live slider
  among greyed ones; switching the section off or resetting it takes exposure with tone. No tabs,
  which would hide the order. Each section's caption is a `PaneHeader`, as the browser's panes
  have, through `ToolSection`: a click folds it; an arrow resets that section alone, and is
  enabled only while the section is in use (a mark in the accent beside it said the same thing
  twice and drew the eye); and a box shows the section's state, so that the column of boxes
  tells at a glance which sections change the picture, also folded: ticked while it does, empty
  and greyed at its defaults, where there is nothing to leave out, and empty but enabled once
  unticked, which switches it off while keeping its values, to see whether it helps. Its
  controls then show their values greyed, rather than folding away, as they are what is being
  compared. A section back at its defaults, by its reset, is on again, so that the next change
  shows; at first every box was ticked, at defaults too, and said nothing. A section switched off gives the values that
  change nothing, in the preview and in what Apply applies. Which sections are folded is
  remembered as tool state, not a preference; switching off is not, as it is a way of comparing.
  The caption stands on a band in the colours of a card, raised a little from the panel, so that
  sections read apart from their controls; the browser's captions have none. A section that
  does not apply to what is open (the colour table on a gray picture) keeps a caption that folds
  and says why, with its box and controls disabled. White balance on a gray picture disables
  its own controls only, as exposure in the same section still applies.
* Pick Gray is a mode: the button shows it pressed and stops it when clicked again, and Esc
  stops it before Esc would leave Adjust, as Esc in Annotate lets go of a shape first. Picking
  stays on after a pick, so that another place can be tried.
* Each value is a `SliderRow`, on two rows: its name and its number in a box that steps with its
  buttons and can be typed in; then a slider across the width and an arrow that puts the value
  back, enabled while it differs. A slider spreads values as `SliderScale` says: evenly, evenly
  in their reciprocal (temperature, in mireds) or in their logarithm (an exponent).
  Sliders take the keys when clicked or reached by Tab: the arrows take a step of the value,
  Page Up and Down ten, Home and End go to the ends. Boxes show numbers without group separators
  (4200, not 4,200), as they are typed in. Enter in a box or on a slider gives the keys
  back to the picture, and Enter then applies, as in the other tools' panels.
* White balance (`core/white_balance.h`) is for rendered pictures, whose original light cannot
  be recovered from their pixels. So its controls say what white the picture is to be taken as
  having and correct that to neutral, as raw editors' controls read: Temperature in kelvins,
  6500 K leaving the picture alone, lower (tungsten) making it bluer and higher warmer; Tint
  from -100 to 100, 0 leaving it, positive making it more magenta, which corrects green light.
  Together they name one white point: a temperature on the Planckian locus, by Krystek's
  approximation, which holds to 15000 K, and a tint perpendicular to it in CIE 1960 uv, 100
  being 0.02 there.
* The slider shows kelvins but moves evenly in mireds, a million over kelvins, because the eye
  sees about the same change for each mired anywhere on the scale: 2000 K at the left, 15000 K
  at the right, 6500 K a fifth of the way from the right. It steps by 50 K, and any whole number can be typed.
* The source white is placed relative to the picture's own white, moved by as much as the
  temperature and tint move a white from 6500 K and tint 0. So 6500 K and tint 0 are exactly
  the identity (D65 lies a little off the locus, so a plain point on it would not be).
* It works in the picture's own RGB: the RGB to XYZ matrix comes from its profile when that is
  a matrix-shaper profile, as most are, else from sRGB, which is also what a picture without a
  profile is. ICC keeps a profile's colorants adapted to D50; they are referred back to D65 by
  the profile's own adaptation matrix (`chad`), or Bradford's from D50 for a profile without
  one, so that an sRGB profile, which most camera JPEGs carry, means what sRGB means. Read at
  D50, the warm end moved the white beyond the colours that exist, and the picture went blue,
  then black, then yellow. The matrix is a value in the edit, not a reference to the picture,
  so a batch can repeat the edit and take each picture's own. The Oklab stages still assume
  sRGB, and every stage decodes with the sRGB curve, so for a profile with another curve, such
  as Adobe RGB's gamma, the preview is a level or two off what applying gives.
* The correction scales R, G and B of that RGB in linear light so that the source white becomes
  neutral, as raw converters scale a camera's channels, rather than adapting across cone
  responses (Bradford), which was the first plan. Adaptation is the better model of the eye for
  small changes, but far from 6500 K it sends ordinary colours, and even grays, to negative
  channels: at 3000 K a plain green had negative red, and clipping or fitting then lost the
  colours. Scaling channels keeps every colour with no negative channel without one, at any
  temperature, and a picked patch still becomes exactly neutral. A white at the edge of the
  gamut has its smallest channel taken as at least 2 % of its largest, so the gain is large
  but finite.
* The gains are normalised so that a neutral keeps its luminance: white balance changes the
  colour, not the brightness. With Bradford a gray at 2000 K came out half as bright again.
* Colours white balance pushes beyond the range of an integer image are fitted, when fitting
  is on, by moving them towards the gray of their own luminance in the picture's RGB until
  they fit: it keeps luminance and loses saturation, works in any primaries, and needs no
  search. Otherwise they are clipped. Floats keep them.
* The preview's shader sees the picture converted for the screen when it has a profile that
  differs, so it is given the correction carried over into the screen's RGB (the display
  profile's matrix, or sRGB). Given the picture's own, a picked patch only came close to gray.
* Pick Gray: a click averages a square patch centred on the pixel, 1, 5, 11 or 21 pixels across
  (5 by default, remembered), as one pixel is shifted by noise and JPEG blocks; a drag averages
  the rectangle. The mean is taken in linear light, weighted by alpha, from the picture as it
  enters Adjust: the preview is the shader's, so the settings and a look cannot sway it, and
  picking the same place twice gives the same values. Patches mostly transparent, nearly black
  or mostly clipped are refused, with the reason, and clipped pixels are left out of the rest.
  The temperature is found by searching the locus in mireds, the tint by projecting onto its
  normal there; a white beyond the range is set to the nearest values, with a word saying so.
  The patch is outlined by `GrayPickOverlay`; the probe stays a reader of one pixel.
* Exposure, in stops from -3 to 3 (at first -5 to 5, more than a photo needs and so coarser
  to drag; 2026-12-04), multiplies linear light by 2 to that power, as a camera's
  exposure does: +1 is twice the light and black stays black. It replaces adding to lightness as
  the way to brighten a photo (`adjust-sections.md`, step 4). Being a gain in linear light like
  white balance, it is folded into that stage's matrix (`linearStage`), so it costs nothing more
  in the preview's `mat3` or on the CPU, and both stay one stage. A gray picture takes it alone,
  as the matrix scaled from the identity. What it pushes past white is fitted or clipped as
  white balance's colours are, and floats keep it.
* Automatic white balance is left for later: simple estimates each fail on some scenes, and a
  suggestion that sets the controls, never applied unasked, is the form it would take.
* Levels were removed (2026-12-04), with their histogram of the picture after white balance
  and exposure: Exposure and Whites set the input white, Blacks the input black, Midtones the
  gamma, and the graph of tone shows what the handles' histogram showed. What nothing replaces
  is the output range, a faded black, which a slider would give if it is missed, and a black
  point past 2 % of white for data that fills little of its range, which a free curve would
  (`adjust-sections.md`, step 7), made when something is missing that Tone does not do. The
  stage of a curve on the samples as stored stays in core and the shader, and `colorEditFor`
  still reads its keys, for that curve; `computeHistogram` with an edit stays for a histogram
  of the result.
* Tone is set in stops, as photo editors set it (`adjust-sections.md`, step 5), and replaced
  Brightness, Contrast and Midtones on Oklab lightness. Brightness added the same to every
  lightness, so +50 turned black gray and pushed middle gray past white; Contrast was a line
  through the middle that clipped both ends. Highlights, Midtones, Shadows and Whites, from -2
  to 2 EV, are gains for zones of a pixel's tone measured below white in linear light, with
  smooth weights wide enough that no slider alone turns the curve back (what several together
  might is held rising); Blacks sets the black point, up to 2 % of white, or lifts the darkest
  tones along a toe that keeps white; Contrast is an S-curve about middle gray from -10 EV to
  white, two halves of logistic curves with slope 2^c at the pivot and finite slopes at the
  ends, as powers, the first plan, were flat or vertical at white. All of it is one table of
  gains by log2 of the pixel's norm (`ToneGains`), from -16 to 8 EV, applied right after the
  white balance and exposure matrix and before anything is clipped, so Whites can bring back
  what exposure pushed past white. R, G and B are scaled together, keeping hue; what is still
  past white is then fitted by chroma or clipped.
* The zones are set apart as far as keeping the curve rising allows (2026-12-04). At first
  Highlights had 0.74 of its weight at white, where Whites had 0.5, and Shadows its full
  weight down to black, so each pair did one job. Now Whites rises about white (tanh of x over
  1.1 EV), Highlights, Midtones and Shadows are bells about -1.25, -2.5 and -5 EV, and Shadows
  falls off below its centre over 1.5 EV, leaving the darkest tones to Blacks: at 2 EV, Whites
  moves the centre of Highlights 0.19 EV, and Shadows 0.3 % of white 0.15 EV. They cannot be
  apart altogether: a zone that moves its tones 2 EV while its neighbours stay needs a width of
  1.3 EV or the curve turns back, a bell's steepest slope being 0.61 of its height over its
  width, so Highlights keeps 0.63 of its weight at white. Narrower zones would need smaller
  ranges. The sliders stand from the lightest zone to the darkest, Whites first, as the
  zones lie along the graph, rather than Lightroom's order of how often each is used.
* The norm a pixel's tone is read from is its brightest channel for now: luminance takes a
  saturated blue for a shadow, as its light is, so lifting the shadows pushed it out of range,
  while by its brightest channel a curve that stays under white never pushes a channel past it.
  `ToneNorm` keeps luminance as the other choice, to be settled on photos.
* Tone has a graph (`ToneGraphView`) of exposure and tone as one curve on axes in stops, over
  the picture's tones before, as an area, and after, as an outline. Its output ends at white
  and the curve runs flat along the top where it is clipped, which is what happens to the
  picture; a band past white, as at first, drew the tones into it as if they lay past white. The tones are counted by
  Tone's norm after white balance, in a work group of its own, only when the picture, its white
  balance or the norm changes; the tones after are moved along the curve, exact for the norm,
  so the graph follows a dragged slider at once. Its colours are fixed grays on a dark field,
  as `HistogramView`'s are, not the theme's. A stored value stands for all within half a step
  of it, so each pixel of 8- or 16-bit data is spread over the tones it stands for, and counts
  are fractions: in the shadows, 8-bit steps are wider than a bin (below about -4 EV), and
  whole counts at one point drew a comb. The graph shares each bin among the columns it covers,
  as its bins and its pixels are not the same width.
* While a zone's slider is pointed at or held, the graph shows that zone as how much of the
  slider acts on each tone, from the same weights `toneGains` uses (`toneZoneWeight`), since
  the names alone do not say where Highlights end and Whites begin. `SliderRow` tells it by
  `engaged`, a hover or a held slider; nothing is shown otherwise, to keep the graph quiet.
* In the preview, the gains are a row of the lookup image of 4096 samples, a 170th of a stop
  each; 256, as the curves have, drew the bends at white visibly off what applying gives.
* The Oklab lightness curve stays in `ColorEdit`, unused by the panel, for a curve on lightness
  later. An empty stage costs nothing, and an edit with every stage empty returns the image as
  it was.
* Curves are tables of 16385 samples from 0 to 1, read with linear interpolation, so 16-bit
  images keep neighbouring values apart. A gamma is a curve too, not a separate stage.
* The Oklab stages work on planes of L, a and b for a chunk of rows at a time, inside the usual
  bands. That is where later operations on lightness or chroma alone go, including spatial ones
  such as local contrast, which will need a margin of rows around each chunk. Hue is left alone
  on purpose: shifting hues, protecting skin tones and grading shadows, midtones and highlights
  belong to a grading tool of their own.
* The cube is any size from 2 to 129 points a side, read with tetrahedral interpolation, which
  keeps grays gray when the cube does. `.cube` files are read: `LUT_3D_SIZE`, `DOMAIN_MIN` and
  `DOMAIN_MAX`, and `LUT_1D_SIZE` tables, which become a 33-point cube. They apply to the
  encoded samples, as such files expect.
* The cube has a strength, from 0 to 100 %: its result mixed with the colour it was given, in
  the samples as stored, as other programs' Intensity or Mix tones a look down. Looks are often
  made strong, to be used at well under full. The mix is exact, as it mixes two results for the
  same colour; grays a cube keeps gray stay gray. It goes back to 100 % with the section's
  Reset, as a new look starts at full, and at 0 the table is left out and the section is not in
  use.
* Tables are picked by name from a folder set in Settings (Viewing), with its subfolders, as
  packs come as folders: `ColorTableList` reads it in the background and names each table by its
  path below the folder, without `.cube`, in natural order. The names are in the fzf-style
  `SearchCombo`, as packs run to hundreds; the wheel over the box steps to the next or previous
  table, to compare looks quickly, and None is before the first. "Load .cube..." stays for a
  table elsewhere, and the first one loaded sets the folder while none is set. The folder is not
  reset with the Viewing page, being where the user keeps files rather than a look. Previews of
  every table on the picture are meant to come later, from the same list.
* Colours the Oklab stages push beyond the range of an integer image are gamut mapped by
  default: lightness is clamped, then chroma reduced at the same hue until the colour fits,
  found by halving in 12 steps, in the shader too. Clipping each channel instead, which the
  panel offers for comparison, turns hues (sky towards cyan or purple, reds to orange) and
  flattens detail in strong colours. The cut is hard, so smooth gradients of extreme colours
  show a crease where mapping starts; a soft knee would need the largest chroma for every
  pixel's lightness and hue, not only for those beyond the range.
* Vibrance, from -100 to 100, follows saturation in the Oklab stage. Raised, a colour's chroma
  grows in proportion to its room: how far it is below the most chroma an sRGB colour has at its
  lightness and hue, found by halving as gamut mapping is. So dull colours gain most, the most
  saturated nothing, and nothing is pushed out of range, which saturation's even gain does to
  strong colours first. Lowered, chroma is divided by 1 plus the strength times the colour's
  fullness, so the strong lose most, at most half, and the dull little. Order is kept either
  way. Room is measured against the real edge at each lightness and hue, rather than one
  chroma for all, as a dark blue has far less room than a mid gray-green.
* Protect skin tones, ticked by default and only for vibrance, has it act at a third on skin.
  Skin of every complexion lies in a narrow band of hue at low chroma and differs mostly in
  lightness (Xiao et al., Characterising the variations in ethnic skin colours, Skin Research
  and Technology 2017: the groups overlap, differ most in yellowness, and alike in redness;
  darker skin is lower in lightness with a wider spread). So the weight looks at hue and chroma
  only, never lightness, so that dark skin is spared as light skin is: full at Oklab hue 50
  degrees, falling smoothly to none 30 degrees away, which covers hand-picked light skins at 44
  to 48 degrees, darker ones and the yellower Asian skins; and full up to chroma 0.12, none from
  0.2, so a saturated orange is not taken for skin. It is a box rather than always on because it
  also holds back wood, brick and autumn leaves, for no benefit where there are no people.
* After that, integer images are clipped to their range in linear light; float images are not
  clipped anywhere.
* Gray images take the curves only: the lightness curve works on L of the gray value, and
  saturation and the cube are disabled in the panel and ignored by the edit, so the result stays
  one channel. As in other editors, colour-only tools have nothing to do on gray.
* While adjusting, the view draws the picture through a shader (`shaders/color_preview.frag`)
  instead of computing the edit: the same stages in the same order from one half-float lookup
  image, the cube's slices side by side and a row per curve (`ui/color_lut.cpp`). Curves have 256
  samples there. Applying computes the edit on the CPU at full precision; the preview stays up
  until the result replaces it, so nothing flashes.
* The shader works on the picture as displayed, after the colour transform to the screen, so the
  preview is exact for sRGB images and close for others; for images with more than 8 bits the
  curves apply to what the display range made of them. Applying is always exact.
* It needs GLSL ES 3 or GLSL 1.30 for `texelFetch`. The software renderer has no shaders and
  shows no preview; applying still works.

## Metadata (planned, not built)
* To be built with the info panel, starting with EXIF. XMP, OME-TIFF and other schemas are
  added as blocks, so new ones need no changes elsewhere.
* A metadata block has a schema name, its original bytes, and entries flattened for
  display and lookup, with tree paths as keys such as `ome:Pixels/PhysicalSizeX`.
  Subclasses can add typed accessors.
* Saving writes the original bytes back, so metadata the application cannot interpret
  survives. Deleting metadata removes whole blocks.
* Blocks attach to the file and to each subimage.
* A normalised layer answers facts that can appear in several blocks, such as rating,
  capture time, orientation and physical pixel size, with fixed rules for which block wins.
* Metadata can be read without decoding pixels, in the background, so folders can be sorted
  by it. It can share a cache with thumbnails.
* The C++ classes stay inside the application. Across the plugin API, blocks are opaque
  handles with functions to list blocks and to read the schema, raw bytes and entries. A
  decoder plugin hands over the same three things and the host wraps them in a generic block.
* XML in XMP and OME-TIFF can use pugixml (MIT), which needs no Qt.
* Decoders must keep what they don't interpret as raw blocks, for display, for writing back
  and for interpreter plugins. They don't yet: TIFF reads only the tags it names, so private
  tags and the image description are dropped; JPEG keeps only the APP1 and APP2 markers; PNG
  keeps only the EXIF chunk and the XMP text chunk. libtiff reads unknown tags as anonymous
  fields and can list them (`TIFFGetTagListCount`), so TIFF needs no parser of its own.

## What the thumbnail grid shows (planned, not built)
* Folders in the grid too, each drawn with a few thumbnails of the images inside it.
* Options to show more than images: video files, raw files, and all files.

## Image strip builder

Several pictures side by side in one, for a web page or a manual: a contact sheet of one row
or one column.

* **Input:** the selection in the browser, at most 50 pictures, from a new Tools menu, where
  batch conversion will go too. The dialog lists them as
  thumbnails, smaller than the browser's, in a list that scrolls, and they are put in order by
  dragging. It is a dialog of its own (`DialogWindow`), as previews do not fit a side panel.
* **Layout:** horizontal or vertical. The pictures share one height (horizontal) or one
  width (vertical), typed by the user; the other side follows each picture's ratio. Or only
  pictures larger than that are reduced, or none is resized: a picture that keeps its size
  is centred in its row or column. A space between pictures, in pixels, and a margin around
  the whole.
* **Shadow:** optional, 5 to 10 pixels: what the picture covers, moved and blurred with a
  separable Gaussian (`core/coverage.h`), black. It is worked out from the picture's
  rectangle, or its alpha where it has some, never by scanning for edges. One number, how
  far it reaches: it is moved by a third of it and blurred with a sigma of two ninths, so
  that it reaches that far (the offset and three sigmas). A faint edge shows above and left
  of the picture: moved by half and blurred by a sixth, which kept it all right and below,
  looked too hard. It is 75% black under the picture; 60% looked too light once softer. `composeCanvas` (`core/canvas.h`) puts pictures and shadows on the canvas, for
  the frame tool too, through the same blending as annotations (`blendLayerInto`, in place,
  as a strip of fifty pictures would otherwise copy the canvas fifty times).
* **Background:** white or transparent, nothing else, as that is what pages and manuals
  need. On a transparent background the shadow is in the alpha.
* **Size first:** the dialog shows the size of the result, worked out from the sizes of the
  pictures and the options before anything is decoded, as the long side often matters.
* **Building:** each picture is decoded, turned upright, reduced with Magic Kernel Sharp
  (keeping alpha), converted to sRGB 8-bit, as the result is meant for the web or for print
  in a manual, and placed on the canvas over its shadow. `makeSrgbCopy`, beside
  `makeThumbnail` and sharing its choice of level and its conversion to 8 bits, makes each
  picture; unlike a thumbnail it keeps alpha, takes an exact size, may enlarge, and always
  converts to sRGB, whether colour management is on for the screen or not. It runs on the work queue with
  progress, and can be cancelled, as 50 pictures of 40 megapixels take a while. The result
  must be small enough to be saved whole.
* **Saving:** the result goes to Save As at once, named by the time, such as
  `2026-11-16_234516.webp`; it is not opened in the viewer first. `StripBuilder`
  (`ui/strip_builder.h`) hands Save As the strip as an image source that is made only when
  read, as an edited image is, so it is built in the save job, with its progress and Cancel.
* **Not in the first version:** names under the pictures (fonts, and what to do when a name
  is longer than its picture).
* **In core, for a contact sheet later:** the layout and the filters are in core, without Qt,
  so that a contact sheet (a grid of previews, such as one picture through several filters)
  can be built on them. The layout can already wrap after a number of pictures, which makes
  a grid; the first dialog offers one row or column.
* **Parts to share** with the frame tool and batch processing that come later: the shadow
  and background, and the reduction to sRGB 8-bit.

Order of work, each a commit of its own: the layout, worked out in core without pixels; the
shadow and putting pictures on the canvas, in core; the thumbnail of the browser's grid made
a shared component, before a second copy; the dialog, its list and saving.

## Frame and shadow

* Up to three frames around the picture (outer, middle, inner), each a colour and a width in
  pixels, 0 leaving it out, so that they can make a bevel; then the shadow of the strip
  builder, on white or transparency. It is an edit in the viewer (`FrameEdit`, applied by
  `framed` in `core/canvas.h`), not a tool of its own, so that it can be undone and chained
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
  colour chooser. It is to replace the annotation panel's hex field.

## Batch processing (planned, not built)

* A chain of steps for the selected pictures, such as resize, removing or adding metadata
  (a position from a GPX track), then saving in a format, with names made of a prefix, a
  suffix, a counter or the date and time. Perhaps kept as recipes.
* It can only offer the processing the program has.

## Colour chooser

* One chooser, `ColorChooser`, an item any panel or dialog can hold, and `ColorChooserDialog`
  around it where there is no room. Annotations use it, and the frame panel will.
* Sliders for R, G and B and for Oklch lightness, chroma and hue, all linked, each with a
  number box beside it, and a hex field. No two-dimensional fields: instead each slider's
  track is drawn anew as the colour changes, showing what moving that slider alone would
  give (`channelRamp`, `core/color_choice.h`). That shows most of what a field would, in far
  less room.
* Oklch, as its steps look even and lightness, chroma and hue are how people adjust a colour.
  Colours sRGB cannot show are hatched on the tracks; set there, chroma is reduced until it
  fits, keeping lightness and hue, as the palette does (`fromOklch`). Chroma goes to 0.37,
  a little past the most sRGB has.
* A gray keeps the hue last set, so that its hue slider does not jump to 0. Lightness,
  chroma and hue stay as set even past sRGB, the colour then having less chroma, so a slider
  stays where it was dragged. `ColorChoice` (`ui/color_choice_model.h`) holds this, and
  `ColorRamp` draws a track, hatched in a colour from `Theme`.
* It opens by clicking the swatch of a `ColorField`. No caret beside the field, which would
  be clutter on every colour; a double click stays for selecting the text, as in any field.
* The slider with its colour track is a QML component of its own, `GradientSlider`, which
  draws the colours C++ gives it, so other panels can use it too. The annotation swatches stay,
  as presets: `ColorSwatches`, shared by the chooser and the annotation panel, whose hex field
  is now a `ColorField`. The chooser shows the colour before and after, and says when sRGB
  cannot show what the sliders ask, keeping its room so the dialog does not change height.

## Known limitations
* An image that changes on disk while shown is not reloaded, including one replaced by a copy.
  Its thumbnail does update. The lossless JPEG tools are the exception, as they say which files
  they changed.
* Sorting by name, date modified, size or type exists but is hidden in View > Sort By; the browser
  shows no control for it, nor what the order is. There is no sorting by the date a photo was
  taken (EXIF), which needs metadata read in the background (see Metadata).
* The grid lists images only, not subdirectories. A file renamed to an unsupported extension
  leaves the grid, though it is still on disk.
* On Windows the test suite passes except for four tests, listed with what is known about them
  in `doc/building-windows.md`. The tests cannot confirm that a file reached the Recycle Bin, as
  it renames what it receives. File operations have not been tried there by hand: a file that is
  open cannot be renamed or trashed on Windows, and the view can hold the current image open,
  for instance a TIFF, so expect an error message in that case rather than the operation working.
* Replace sends the old file to the trash before copying. If the copy then fails, the old file
  is in the trash and the error names the file.
* CMYK JPEGs use a rough conversion, and their CMYK profile is not applied.
* HDR images (PQ and HLG curves) are not tone mapped. In AVIF and PNG they are shown as sRGB,
  so they look flat. A JPEG XL or a file with such an ICC profile goes through that profile
  and looks dark.
* Colours outside the display's gamut are clipped. On Wayland that display is sRGB as far as
  the application knows, so a wide-gamut monitor shows no more than sRGB.
* The monitor profile is not detected. Windows and X11 could provide one (`GetICMProfile`,
  the `_ICC_PROFILE` atom), which belongs in the system integration layer.
* 16-bit gray and all stretched floats are not colour managed.
* Tiles do not overlap, so a faint seam is possible at tile edges between 100% and 200%
  zoom. From 200% up, filtering is nearest-neighbour and this does not apply.
* Opening a JPEG decodes it twice: scaled to the smallest level as a quick rough preview, then
  whole, as both need the same entropy decoding. The rough preview averages gamma-encoded
  values, so fine detail may brighten a little when the halved level replaces it.
* Adjust Colours, low priority:
  * Gamut mapping keeps lightness, so a saturated mid blue that a lightness curve lifts
    can turn almost gray: vivid blue exists only at low lightness (pure sRGB blue is near L 0.45),
    and at the lifted lightness little chroma fits. Clipping happens to keep such a sky bluer.
    The known remedy (Ottosson's gamut clipping with a projection towards L 0.5 or the cusp)
    trades a little lightness for chroma and leaves near-white colours almost as they are. It is
    a change to `intoGamut` in `core/color_edit.cpp` and its copy in the preview shader.
  * The mapping cuts chroma hard, so smooth gradients of extreme colours show a crease where it
    starts. A soft knee would need the largest chroma for every pixel's lightness and hue.
  * The preview is approximate for images with more than 8 bits shown with auto contrast: the
    shader applies levels to the stretched display values, and the display range is worked out
    again after applying. Composing the preview's tone curve with the display range would fix it.
  * The preview is exact only for sRGB or unmanaged images, as it runs after the display
    transform. Applying is exact for all.
  * Many film-look `.cube` files expect camera log footage and look too bright and contrasty on
    ordinary photos; lowering saturation first helps. Converting to a chosen log curve before
    the cube is not offered.
  * The loaded `.cube` is cleared each time the tool opens, so a look has to be loaded again for
    each image.

## The build is named by its commit, not a version number

The About dialog shows `git describe --tags --dirty --always` and the time of the build, as in
"c388af9-dirty, built 2026-11-13 16:00 UTC", in place of the project's 0.1.0.

* There are no releases yet, so a number would say nothing; the commit says exactly which source
  a bug report is about, and `-dirty` says when it is not quite that.
* `cmake/build_info.cmake` writes the header at every build, not at configure time, or it would
  go stale after the first commit. The file is rewritten only when its text changes, so a
  rebuild within one minute recompiles nothing; only `main.cpp` includes it.
* Without git, as in an unpacked archive, it says "unknown".
* The project version stays in `CMakeLists.txt` for the installer's file name.
* Linux is shipped as an AppImage built in an AlmaLinux 9 container (`installer/build-appimage.sh`,
  `doc/building-linux.md`). Qt 6.12's own binaries need glibc 2.34, AlmaLinux 9's, so the base
  sets no floor beyond Qt's; gcc-toolset-14 gives C++23 while needing only the system's
  libstdc++, at the cost of `std::stacktrace`. Qt is taken from its official binaries rather than
  built, and the other libraries from Conan with the Windows options, because distributions build
  theirs with GPL parts (openSUSE's libtiff links jbig-kit, its Qt Network libproxy). A check
  fails the build if any bundled library is GPL. Every optional format is required there.
* Windows takes the AppImage's SVG icon, so both show the same one. `tools/make_windows_icon.py`
  draws every size from the SVG (Skia; Pillow packs the `.ico`), as scaled down from 256 px the
  small ones blur. The `.ico` and `.rc` are committed, so a build needs no Python. The resource
  is `IDI_ICON1`, the name Qt looks for, so the windows take the executable's icon.
* The Windows installer offers the program for its types and takes none. Since Windows 8 a
  program cannot make itself the default, and should not try: it registers a type
  (`ImageViewer.Image`), adds it to each extension's `OpenWithProgids`, and lists its
  capabilities under `RegisteredApplications`, so it shows in Open with and in Default apps,
  where the user picks it for all its types at once. Per user, like the install, behind a task
  that is ticked by default. `Software\ImageViewer` also holds the settings, so uninstalling
  removes only its `Capabilities`. The extensions are listed in the script, as Inno cannot ask
  the program, and a core test compares them with `supportedExtensions()`.
* The Windows Release build writes a `.pdb` for each program (`/Zi`, linked with `/DEBUG`), so
  that a profiler or a crash dump of the very build that is shipped shows function names. The
  code is the same: `/OPT:REF /OPT:ICF`, which `/DEBUG` would otherwise turn off, are asked for
  again, and the program file grows only by the line naming its `.pdb`. The installer ships the
  programs alone (its script fails if a `.pdb` is staged) and packs `imageviewer.pdb` with
  `imageviewer.exe` into `ImageViewer-<version>-symbols.tar.zst` beside the setup: a debugger
  needs the exact program too, which is awkward to get back out of a setup. zstd through the
  `tar` that comes with Windows 10, so nothing is installed for it. Qt's own symbols come from
  the "Qt Debug Information Files" component.
* The Windows installer comes with a software bill of materials, CycloneDX 1.6 JSON, written by
  `installer/write-sbom.ps1` from the same Conan graph the licence texts are collected from, so
  it always matches the build. It lists the libraries built for the program, not Conan's build
  tools nor what only the tests use, with SPDX licences, `pkg:conan` purls and their direct
  dependencies. Conan does not know of Qt, the font, the icons and the Visual C++ runtime, so the
  script adds them, Qt with each of its DLLs that is shipped and a CPE for vulnerability scanners.
  A recipe lists the licences of its whole package, so a few are corrected to what is linked:
  xz's GPL covers its programs, liblzma is 0BSD. Written in PowerShell from the graph rather than
  with Conan's own `cyclonedx_1_6()`, which runs only inside Conan, as Conan may be installed
  with `uv tool`, where no other Python can import it.
* Opening several files from Explorer starts one window for each, as each gets its own process.
  Handing them to a window already open would need a single instance, left for later.
* On Linux the program sets its window icon itself (`AppInfo::programIcon`), drawn from the same
  `installer/linux/imageviewer.svg` the installers use, and names its desktop entry
  (`imageviewer`). Without that, a Linux window shows a generic icon unless the desktop finds an
  installed entry, which an AppImage does not have until it is added to the menu. It draws the
  sizes itself rather than relying on Qt's SVG icon plugin, which a package may leave out. On
  Windows the window takes the icon of the program file, made from the same picture.

## Preferences have one owner; remembered state stays local

* `Preferences` in UI C++ owns typed application preferences and their `QSettings` keys.
  QML engines share one process-wide instance. Tests may construct an isolated INI-backed
  instance. Setters reject out-of-range values and notify only real changes; reading an
  invalid stored value uses the default without rewriting the file.
* Existing keys and defaults are retained: `View/{keepAutoContrast,showHiddenFolders,
  transparency}`, `Color/{enabled,displayProfile}`, `Browser/{sortKey,sortDescending}`,
  `FileOperations/{askBeforeEditing,trimEdges,trashAfterJxl}`, and
  `InfoPanel/{panelPinned,panelAnimated,logScale,fitRange}`. These are preferences, not
  a second copy of the state of the current folder, zoom or edit document.
* Theme choices were not persisted before: new `Appearance/{hue,accentChroma,surfaceChroma}`
  keys default to 150 degrees, 0.075 and 0. `ThemePalette` derives colours from the choices
  it is given and saves nothing: the program feeds it from `Preferences` at start and on every
  change (`bindThemeToPreferences`, part of `bindToPreferences`), so that it, and `Theme` with
  it, can go in the kit library, which has no `Preferences`. A preview (the Settings dialog's,
  while the palette is edited) shows over the choices given and leaves them as they are, so a
  change saved meanwhile shows once the preview ends. It has no default constructor, as QML
  would use one to make a palette per engine instead of asking `create()` for the shared one.
  `ColorSettings` retains profile validation and the
  thread-safe rendering target, and reads and writes no settings at all: the program feeds
  it from `Preferences` at start and on every change (`bindToPreferences`, in
  `preference_bindings`), so that it, and what uses it (`BrowseContext`, `ImageView`, the
  thumbnails), can be reused without this program's preferences (see the source layout
  plan). What changes the user's choice changes `Preferences`; the Settings dialog first
  gives the target the profile it has already read, so the file is not read a second time.
* `Thumbnails/cacheMiB` is new, defaulting to the existing 512 MiB budget. Workers use an
  atomic snapshot and adjust the existing cache's budget on their next cache operation,
  including measurement, rather than replacing a cache pointer or doing disk work on
  the GUI thread. Cache size is limited to 1–65536 MiB. The snapshot belongs to
  `ThumbnailProvider` (`setCacheBudget`), which the program feeds from `Preferences` in
  `bindToPreferences`, so that the thumbnails can be reused without them. `ThumbnailStore`
  no longer measures again on every change of the preference: the Settings dialog, the only
  place it changes, measures after Apply while its Thumbnails page is shown.
* `View/outputBits` is new, default 8. It is a startup request, with `IV_OUTPUT_BITS`
  retaining precedence (including its existing invalid-value fallback to 8). Actual
  negotiated depth remains a separate `DisplayOutput` value; changing the preference
  does not claim that a live window changed its pixel format.
* A preferred browser sort initializes a new main-window context. Menu sorting updates
  that context and the saved default, without changing another existing context.
  Info-panel and animation properties bind to preferences by default; an embedded view
  may override them locally without saving a second copy.
* Crop/Resize/Frame choices, dialog geometry, chooser state, favorites and recent-folder
  history remain with their existing owners. `ViewSettings` now contains only derived
  backdrop/output values. The Settings dialog and its draft/live-preview rollback are
  a later step; the persistent owner is not the dialog's draft.

## The palette is worked out from a hue

* Update, 17 November 2026: surfaces and ordinary text default to neutral gray
  (`surfaceChroma = 0`), retaining the green accent. The former tint looked gray on a
  ThinkPad T480s but clearly green on a Dell U3818DW; zero chroma avoids depending on
  the display making that tint subtle. Surface tint remains available through the
  palette choices. Tool panels retain their flat treatment.
* Thumbnail selection uses a translucent accent fill and a thin accent edge instead of a
  solid green cell, so the picture dominates. A separate neutral frame marks the current
  image, inset when selected so both states remain visible. Losing grid focus softens
  selection but keeps that current-image frame. Colours live in `Theme` and the shared
  `ThumbnailCell` applies the same treatment in every thumbnail list.
  After trying configurable hues, strengthen focused and inactive selection fills and
  edges: the earlier faint treatment was too easy to miss, especially on thumbnails.
  Shared file/navigation rows follow the same stronger treatment. Pane-focus frames
  retain their existing brightness; this change makes selected items easier to find.

* `Theme`'s colours, but for those that must stay fixed, come from three choices: a hue, how
  colourful accents are, and how much the hue tints surfaces and text (`core/palette`, through
  `ThemePalette`). A palette then changes by one number, and everything bound to `Theme`
  follows at once, Fusion's palette and the tools on the image included.
* Each role has a fixed lightness in Oklab, and only its hue and chroma follow the choices, so
  contrast stays the same whatever hue is picked; the tests check text against every surface,
  and the order of the surfaces, all round the circle. Chroma the screen cannot show is reduced
  rather than clipped per channel, which would shift hue and lightness.
* The lightnesses come from a willow-green mock-up, with accents and text a little brighter:
  dark, calm surfaces with a little green, a light accent for marks and focus, and a darker one
  for selection and the default button.
* Fixed on purpose: the gray around a picture (a tint would shift how its colours look),
  warnings and dangers, folders, annotation colours, and what tools draw on the image.
* The rules are in core, without Qt, as they are arithmetic worth testing; `ThemePalette`
  only hands their result to QML as a map that `Theme` binds to.

## The controls have a style of their own

* Update, 17 November 2026: navigation panes and file lists share rounded, inset
  `ListFrame` surfaces. The base is darker than the window; gaps are 8 logical pixels,
  corners 4 and content inset 4. A quiet frame separates inactive panes; the same 1 px
  frame becomes the accent at 50% alpha while the list has keyboard focus, without
  changing layout. Full-strength accent was too bright over a large perimeter.
  Folder headings brighten with focus. The preview retains its neutral image surround.
  Its footer shows image details only: the duplicate 1:1 and Fit buttons are removed,
  since the main toolbar already applies those actions to the preview when browsing.
  Preview zoom is shown beside its heading; resolution and file date remain in the
  preview's details, with file size/date on a separate line so the timestamp is easy
  to find. The current-image/total count belongs at the right of the thumbnail
  footer, beside folder and selection totals. The app status bar keeps resolution, zoom
  and image position in viewer mode only, avoiding duplicated or distant browser details.
* `SelectionBackground` gives Places, directory trees, brief/details rows and thumbnails
  the same rounded accent edge and focused/inactive distinction. Text rows use slightly
  stronger fills than large thumbnail cells. It is shared because repeating independent
  selection formulas had left the lists visually inconsistent.
* A pane's frame identifies where keyboard commands act, independently of retained
  selection or the current-image marker. In the browser, file Delete/Shift+Delete
  shortcuts are enabled only with thumbnail focus; the folder tree handles its own
  Delete and asks before trashing that folder. Text fields keep Delete for text editing.
  Places is navigation-only and gains keyboard access, not directory-deletion behaviour.
  Explicit file menu commands still act on their selection.

* Buttons, check boxes, combo boxes, spin boxes, sliders, menus and tool bars are drawn by a
  Qt Quick Controls style of the program's own, `ImageViewerStyle` in `src/ui/controls`, which
  takes every other control from Fusion. Pages keep writing `Button` and the like, so a control
  can be redone without touching them, and one at a time.
* The fallback is declared `QtQuick.Controls.Fusion/auto`, and the style's own version is 6.0
  for it: `auto` asks Fusion for the importing module's version, and Fusion has no 1.0. A
  plain import without a version is not taken as a fallback at all, and every control not
  redone came from Basic instead: tree rows 50 pixels high, white text fields, taller menu bars.
* Each control is a few rounded rectangles: a base (a soft gradient, or the colour of a field),
  a light line inside the top edge, a lighter or darker layer for hover and press, and a ring in
  the accent for keyboard focus. Every colour comes from `Theme`, so the palette's hue reaches
  them too; sizes too (`controlHeight` 28, a multiple of 4 so that it stays whole at 125%).
* Three kinds of button, by what pressing does: the default (`highlighted`, Apply and the like)
  filled with the accent, the ordinary one, and the quiet one (`flat`), text alone. Fusion's
  default button mixed the accent into the plain colour and could hardly be told apart.
* A check box shows when it is off, with a clear edge, which Fusion's hardly did on the dark
  palette. Menus keep a column on the left for a check box or an icon on every line, so the
  words of all lines start at one place; before, a checkable line pushed its words right. Plain
  `Action`s in an `AppMenu` get the same line, with their shortcut.
* Text fields, combo boxes, spin boxes and the path bar are one kind of thing, a field, and look
  alike: the colour of a field, an edge in `mid`, the same corners and the height of a button.
  In the file chooser each field has its button on its row (Name and Save, Type and Cancel), in
  one grid, so they line up across.
* Lists side by side stand on `ListFrame`, the colour of a field with a thin frame; in the file
  chooser the places and the folders as well as the files, which alone had one before. The gap
  between panes of a `SplitView` is the same across as down, of the window's colour, with a
  line only under the mouse: Fusion's was a bright line, thicker one way than the other where a
  frame stood beside it.
* Tool bar buttons are flat, the icon alone, until the mouse is over one (a light layer), it is
  pressed (a stronger one) or it is on (a tint and edge of the accent). Fusion's showed nothing
  under the mouse, and drew pressed and on as the same grey box, so a toggle such as Auto
  Contrast looked stuck mid-click. Groups are parted by a one-pixel line in `mid`, like the one
  between a spin box's number and its arrows; Fusion's was all but invisible. The tool bars
  are flat in the window's colour, parted from the menu bar and the page by a line in `dark`:
  Fusion's light line under the menu bar stood out on a dark window.
* A menu line of an exclusive group (Sort By) has a round mark with a dot, as a radio button
  does; a box with a tick says each line can be turned on alone. Disabled, a mark keeps its
  edge whether it is on or not. A tool (the probe) is not an option and has no mark: its action
  is not checkable, and only its toolbar button is down while it is at work.
* Qt's SpinBox counts in whole numbers; `DecimalSpinBox` counts in hundredths and shows the
  point. It is not named DoubleSpinBox, which newer Qt has.
* The tests run in this style whatever the environment says, so that they see what people
  see. A gallery of the controls in their states is part of the tests, and can be saved as a
  picture (`IV_GALLERY_PNG`).
* Written from scratch on Qt's templates; nothing is taken from Qt's own styles, which are
  under other licences.

## A dialog's margins

* One margin, `Theme.dialogPadding` (16), lies round a dialog's content and round its buttons
  at the sides and below, in an `AppDialog` and a `DialogWindow` alike. Between the content and
  the buttons, the content's own margin is enough.
* The buttons' margin is the style's `DialogButtonBox`, so a footer written out takes it as
  well as one made from `standardButtons`. Fusion's was 6, which left the buttons cramped in
  the corner under content kept 16 from the edge. A box laid out inside the content, as in
  Settings, sets its padding to 0.
* `AppDialog` declares that box as its footer, as the one Qt makes itself for
  `standardButtons` comes from Fusion whatever the style; it hides while it has no buttons.
* A control that does not apply, such as Quality for a lossless save, is greyed out rather than
  hidden, so that the rows below it stay put and it shows what the other choice would offer.

## Large dialogs are windows of their own

* The file chooser is a `DialogWindow`: a real window marked a dialog (`Qt.Dialog`), modal to
  the window it belongs to, which the system decorates, moves and resizes, and which may leave
  the main window or go to another screen. Drawn inside the main window, as it was, it could do
  none of it, and its own title strip only imitated a window.
* Short questions (Replace the file?, the name of a folder, messages) stay in the window as an
  `AppDialog`: they need no room and should not wander off. Others move when they need resizing.
* It keeps the calls an `AppDialog` has (`open()`, `close()`, `opened`), so its users did not
  change. Its size is kept in the settings by a name of its own (one for every file chooser),
  and fitted to the screen. It is placed over the middle of its window where the system allows;
  on Wayland the compositor places it.
* Escape closes it after what has the keys has passed Escape on, so that it first ends the
  editing of the path, as in the browser.
* Its title bar is the system's. On Windows a dialog has no icon there and no taskbar button; on
  Linux the window decoration decides, and some show the program's icon on dialogs too.
* Keys pressed in it never reach the window it belongs to. Being modal is not enough: Qt
  matches a window's shortcuts before it delivers keys, and counts a window as active while a
  dialog of its own has the keys, so Escape or Enter in the save dialog left the image below
  and asked about unsaved changes there, and menu keys acted too. While it is shown, an
  invisible modal popup lies over the window it belongs to, which Qt Quick Controls treats as
  blocking that window's shortcuts and menu keys. It uses public behaviour only; overriding
  Qt's shortcut matching would need private API, and gating every shortcut by hand would be
  forgotten in the next one.

## Icons take the theme's colours

* The icons are SVG (`assets/icons`) in placeholder colours, white or `currentColor` for the
  ink and pure green for the accent, which `ThemedIcon` replaces with the theme's before
  drawing. Qt's own icon tinting paints a whole icon in one colour, which would lose the accent.
* They come from Tabler Icons (MIT), not our own drawings. Ours were aligned to whole pixels,
  yet looked uneven: sizes and line weights differed from icon to icon, and curves and
  diagonals blur at 24 pixels whatever is done, so crisp straight parts beside soft round ones
  looked half in focus. A set drawn as one keeps size, weight and corners alike, which matters
  more than pixel alignment, and its straight lines on the 24 grid are as crisp. Tabler over
  Lucide (ISC), which looks alike: Tabler has icons for fit and 1:1 zoom, and far more icons
  for the tools to come. Icons are copied one by one into a folder per set, with its licence,
  so that one from another set can be taken where it is better. Our own drawings stay for what
  no set has.
* `ThemedIcon` is an item that draws the SVG itself, not an image provider, so that it works in
  every engine without being registered, and draws sharp at any scale of the screen.
* On the tool bar, `IconButton` shows the icon in place of the text. The text and the shortcut
  become the tip and still name the button for accessibility.
* Every tool bar button has an icon: the mode (showing where it goes: the picture from the
  browser, the thumbnails from the viewer), previous and next image and page, zoom, Auto
  Contrast, the info panel, the tools (Crop, Straighten, Annotate, Resize, Adjust and the
  probe, in one group, as each cancels the one open), Before/After, Original
  (whose tip says to hold it) and full screen. So do Brief and Details in the file chooser.
  The path bar's buttons (back, forward, up, refresh, the star) show icons too, at 24 pixels
  as drawn, in flat buttons the height of a control: drawn at 16 they were too small to read.


## Hidden folders are shown by one switch

* Show Hidden Folders (Ctrl+H, as in most file managers) is one setting, kept between sessions,
  for the folder tree, the file chooser's list, the path bar's subfolder menu and the folder
  count in the status line, in the browser and the file chooser alike: a folder seen in one
  and missing from another would look like a fault. It is in the View menu until there is a
  settings dialog.
* Hidden is what the system calls it: a name starting with a dot on Linux, the hidden attribute
  on Windows. It is for folders only; hidden files, images included, stay out.
* With the switch off, a hidden folder can still be opened by typing its path. The tree then
  usually shows no current folder, as Qt's model leaves the hidden one out; now and then the
  model has been seen to list it all the same, which does no harm. The thumbnails and the path
  bar work as anywhere. Turning the switch on there reveals the folder in the tree, as the
  tree keeps following the folder it was asked to show.
* The setting reaches the parts through the browsing context: the tree and the path bar list
  hidden folders by their context's `showHiddenFolders`, which the program's window sets from
  the preference, and the file chooser by its `showHidden`, which its users set and which it
  gives its own context. None of them reads the preference, so they can be reused without it;
  and a tree and its files cannot disagree, as they go by the same context.


## Transparency

* A picture may have alpha: how much of each pixel shows. A flag on `ImageBuffer` and on
  `SubimageInfo` says so, rather than new pixel formats. The pixels cannot say it themselves,
  as the fourth channel of a picture without alpha holds whatever the decoder left there, and
  16-bit and float pictures have had the channel all along. A gray picture with alpha becomes
  a colour one on reading, so no gray format with alpha is needed.
* The colours are kept as they are, not multiplied by alpha. Converting a picture to another
  lossless format then gives back the same numbers exactly, which multiplying and dividing in
  8 bits cannot, and adjusting contrast or colour changes a colour and leaves how much of it
  shows alone, so edges stay right. Colours are multiplied only inside filters, in floating
  point, and for the screen. Files that store them multiplied (AVIF and JPEG XL may) are
  divided when read.
* It is built in steps. Done: PNG, WebP, AVIF and JPEG XL decode alpha and write it, so an
  unedited picture saved or converted keeps its transparency. Lossless WebP and JPEG XL are
  told to keep the colours under full transparency, which they otherwise replace with what
  compresses best: the picture would look the same, but would not be the same numbers. AVIF
  writes alpha without loss at any quality, as it is small beside the colours and its losses
  show as fringes. Gray pixels with alpha are written as gray with alpha where the format
  has that.
* Everything else that reads pixels still sees the picture on mid gray, as it looked before,
  by calling `flattened`: the screen, the probe, the histogram, and writing to JPEG and TIFF.
  Edits keep alpha, so an edited picture is saved with its transparency. Each of those calls
  goes as its step arrives. Thumbnails stay on mid gray for good, so their cache
  keeps opaque pictures.
* Resizing keeps alpha, and mixes pixels with their colours multiplied by it, so the colour
  stored under transparency does not show at edges.
  Overviews are made the same way and keep alpha; the 8-bit
  halving then leaves its fast integer path for the general one.
  Straightening's resampling keeps alpha the same way.
* Annotations drawn on a picture with alpha keep it. What is drawn fills in what was
  transparent, by the usual compositing of a source over a backdrop: half-opaque red on a
  transparent pixel is half-opaque red, without the colour stored there. A marker darkens what
  shows under it and keeps its own colour over transparency. Pixelating weighs colours by
  alpha and averages alpha.
* Of the edits, only some need to keep alpha: crop (which costs nothing), resize and
  annotations. Adjust and Grayscale leave it as it is. Straightening keeps it, and with its
  cropping turned off it will make it: the whole turned picture is kept and the empty corners
  are transparent. The histogram and Auto Contrast go on counting the picture as shown.
* Straightening can keep the whole turned picture instead of cropping it: the result is the
  bounding box of the turned picture, rounded up so nothing is cut off, and the corners it
  uncovers are transparent, with an edge as smooth as the rest. A picture without alpha gets
  it, and a gray one becomes a colour one, as gray formats have no alpha. Keeping the ratio
  does not apply then. It is a check box in the Straighten panel, "Crop the empty corners",
  on unless turned off, and remembered.
* A perspective strong enough to put part of the picture beyond the horizon has no whole
  picture: its corners would project onto the far side, which a bounding box takes for a
  small picture. The panel says so and Apply is off. A result too large to be saved is
  refused like a resize to that size.
* The view shows transparent parts on dark squares, light squares or plain mid gray, chosen
  in View > Transparency and remembered; dark is the default, as the surround is dark. The
  colours come from `Theme`, neutral like the surround. The picture is put on them on the
  CPU, as tiles are made, after the conversion for the screen, so the backdrop keeps its
  colours however a picture is stretched. Doing it there rather than drawing squares behind
  textures with alpha keeps one path for everything that shows pictures, the software
  renderer and comparing included; the GPU path is only a faster way for some pictures. The
  cost is that a square is 8 pixels of the level shown, so past 100% the squares grow with
  the picture. The squares continue from tile to tile.
* Put off, perhaps for good, as the rest covers what transparency is wanted for: the probe
  showing alpha (it shows the pixel on mid gray), and a warning when saving to a format
  without alpha, such as JPEG, with a fill colour to choose. Saving to such a format puts
  the picture on mid gray without a word, and so will a batch conversion.
* TIFF is left as it is until a transparent TIFF is met. Its alpha stored multiplied could not
  be divided back exactly in 8 bits.

## What may be reused is kept so by a list and a test

* The UI is in three tiers by what a file may use: the kit (any Qt program: Qt, other kit
  files, core's small helpers), the reusable parts (any image program: also all of core and
  other reusable files), and the program itself, which may use anything. `src/README.md`
  lists them with the folders.
* Which files are kit or reusable is a list, `tests/source_tiers.txt`, by file name, and a
  test reads each listed file's includes and the program's QML types it names and fails on
  anything above its tier. The tier is not in the folder names: a file becomes reusable by a
  line in the list, without a move and its rewritten includes, and folders stay named by
  feature, which rarely changes.
* The map of the source is `src/README.md` rather than a document elsewhere, as it is shown
  when the folder is browsed. Kit links all of `iv_core`, not a library of core's helpers
  alone: the tier test, not the build, keeps kit to `core/util/`.
* The parts read no `Preferences`: the program feeds what they need from it at start and on
  change, in `bindToPreferences` (the colour target, the thumbnail cache's budget, the
  palette), or passes it in as a property (hidden folders, through the browsing context).
* A text check rather than the compiler's: a type named only in a string can fool it, which is
  accepted for a check that needs no build of its own.
* The kit is a library of its own, `iv_kit` in `src/kit`, with the QML module
  `ImageViewerKit`: it does not link `iv_ui`, so the build itself keeps it from the program,
  and `tests/kit/kit_tests.cpp` links it alone, as another program would, to catch what a build
  that links both would hide (a type, the icons, Qt Svg). The icons are the kit's resources,
  as `ThemedIcon` draws them; the program's own icon and font stay with the program.
* The program's module re-exports the kit (`IMPORTS ImageViewerKit`), so the program's QML
  and the tests' inline QML import `ImageViewer` alone. The kit's QML imports
  `ImageViewerKit`, its own module, as its files sit in subfolders, where a file sees only its
  own folder without it. The style imports `ImageViewerKit` too, for `Theme`, and so no longer
  depends on the whole program.
* The deployment tools scan all of `src` for QML imports rather than the program's QML folder:
  the kit imports a Qt module the program's QML does not (`QtQuick.Shapes`), and the style,
  outside that folder, did already.
* One QML module per library: modules that import each other easily become circular.
* Folders are named by feature, in core (`model`, `formats`, `color`, `edit`, `save`, …), in
  the program (`browse`, `viewer`, `tools`, `window`, `files`, `settings`) and in the tests
  (`core`, `ui`, `kit`, `support`). A feature's C++ and QML sit side by side, so that one
  folder holds what one change touches. Includes keep their path from `src`
  (`core/formats/jpeg_source.h`).
* QML files in subfolders of one module keep their type names, and nothing loads QML by path.
  Qt's generated type registrations include each header by its name alone, so each library
  lists every folder holding a QML type as a private include folder.

## Open With uses the system application chooser

* File and the image context menu share one action for a single image. The existing unsaved
  changes prompt runs before passing the on-disk file to an app that may edit it.
* Windows uses the Shell chooser. Linux calls the OpenURI portal through Qt D-Bus. The
  desktop supplies the choices and launches the selected app. Separate source files keep the
  Shell and D-Bus dependencies in their respective builds.
* On Linux the action starts hidden. The app checks for OpenURI version 3 or newer, which
  supports requesting the chooser, and checks again when the portal service changes owners.
  The host supplies the AppChooser backend for both native and AppImage builds. The request
  uses an X11 parent window ID when available. Wayland uses the permitted empty parent.
* Both portal calls, the version check and OpenFile, wait 300 ms, not D-Bus's 25 seconds.
  The portal answers them at once; the chooser itself comes later as a signal, which has no
  limit. A portal that hangs would otherwise hold the item busy, or hidden, for 25 seconds.

## Edit capture metadata without re-encoding

* Edit > Metadata shows each file's time before applying a change. Converting to a time zone
  preserves the instant. Assigning an offset preserves the camera's clock reading and can
  insert an offset tag. A conversion with the camera's zone left blank uses the file's
  offset, or else the computer's own zone, as an old camera without an offset most likely
  kept local time; the field's hint says so, and a zone typed overrides both. Ambiguous or
  skipped local times require a fixed offset. Drift correction adds the same
  number of seconds to every file. Interpolating between the earliest and latest file was
  dropped: a camera's drift is better corrected as one offset, and the second value was a
  setting few would understand. The preview marks files with no capture time and omits
  them from the write.
* The zone fields suggest zones as they are typed (`SuggestField`), best fit first, and Enter
  or a click puts the name in; anything else typed stays, as an offset must. The list is Qt's
  own (`QTimeZone::availableTimeZoneIds`), not one written here, as it is exactly what the
  fields accept on that system. A city's zone is shown and matched with its country, since
  zones are named by one city: "germ" finds Europe/Berlin, there being no Europe/Germany. A
  name without an area keeps none, as Qt gives CET Belgium's. The list differs by system: on
  Windows Qt lists cities and `UTC+01:00` and the like, while CET or US/Pacific, not listed,
  still work when typed; Linux lists those too. `Etc/GMT+1` and its kind are left out,
  their sign being POSIX's, the opposite of what it looks like. Text starting with a digit,
  `+` or `-` suggests nothing, so a typed offset is never replaced. Offsets and summer time are
  not shown beside the names: a zone's offset depends on the date, which the conversion
  already handles. Of the abbreviations, CET, EET and WET work and follow summer time; CEST,
  PST and PDT are not zones; EST is a fixed -05:00 all year, not New York's.
* Time edits target the viewer's TIFF page for a single viewed file and page one in a
  browser selection. Removal covers the top-level TIFF pages. It removes EXIF and XMP,
  and supported descriptive fields, while preserving the color profile and orientation.
  Geolocation removal scrubs the EXIF GPS directory and removes GPS properties by XMP
  namespace. Unsafe or unsupported metadata layouts are reported in the preview.
* A shared EXIF editor patches TIFF directories, keeping other values at their original
  offsets. Container writers copy the encoded image data for JPEG, PNG, WebP, JPEG XL,
  and TIFF. JPEG XL files with original-JPEG reconstruction data are protected because
  replacing metadata can invalidate that reconstruction.
* Data after a JPEG's end is protected only when something may point into it: an MPF
  index, XMP that describes a container, motion photo or gain map, or the signature of a
  JPEG or MP4 inside it. Such files are refused, as an edit could move or drop the
  attachment. Other data, such as a phone's debug record, has no links to break: it is
  copied whole when the time changes, and dropped with all metadata. It cannot be read for
  location, so it is dropped with the location too, but does not alone make a file
  changed. A camera settings record whose fields are known to hold no location stays.
  Why not refuse all unknown data: a Pixel appends some to every photo.
* Extended XMP, the pieces of a packet over 64 KB, is linked to the main packet by a
  digest of its own content, so it stays valid while the main packet is edited. It is kept
  when the time changes or location is removed, and goes with all metadata. Location
  removal refuses files with location in extended XMP. It also rejects gaps and
  overlaps before allocating space for the packet.
* The dialog has no Preview button, and reads only what it shows. As it opens, a time edit
  reads each file's capture time, from only the start of a JPEG, up to its image data
  (other formats whole, as their EXIF may come anywhere): a few tens of kilobytes a photo
  rather than the whole file, which matters on a slow disk or a network folder. Every
  file's time is needed: each has its own recorded offset, and matching photos to a GPX
  track will need them all. A change of a setting works out the new times from those read,
  at once and without a file job; a zone being typed waits for a pause. A removal has
  nothing to show and reads nothing. A read asked for while another file job runs waits
  for it, rather than being dropped and leaving Apply disabled for good.
* Whether a file can be changed, which needs all of it (data after a JPEG's end, an
  attachment), is found by Apply. Each file is written on its own, atomically, so a
  failure leaves it as it was and the others changed; there is no rollback, which would
  need a backup of each and could fail as the write did. Apply names the files it could
  not change and selects them, so that trying again acts on those alone: a drift
  correction applied again to the whole selection would move the others twice. A file
  with nothing to remove is left as it is and is not a failure.
* The metadata editor uses a resizable window that remembers its size, 520 by 360 the
  first time: room for a list of files, without covering the screen. The preview takes
  the available space, wraps long names and messages, and displays the original and
  proposed times on separate lines, in a column of their own so that they line up.
* A file job completes each replacement atomically and checks its size and modification
  time against the preview before committing.
* Setting a location writes a GPS directory of its own: version 2.3, latitude and longitude
  as degrees, minutes and seconds to a ten-thousandth (a few millimetres), and the altitude
  when known, in centimetres. It inserts an EXIF block where there is none. A position the
  file had is removed first by the same code as Remove Geolocation, in EXIF and in XMP, so
  the old one does not stay behind as unused bytes; the old fix's other GPS fields (its
  time, accuracy, direction) go with it, as they described that fix.
* Geotagging places a photo's moment, in UTC, on the track: one or more recordings merged
  and sorted by time. Between two fixes up to a minute apart, the position is interpolated.
  Between two further apart, a pause or a lost signal, it is only when both ends lie within
  200 metres; otherwise the path is unknown and the photo is left without a position,
  rather than given one along a line nobody walked. Real tracks showed why so far: pauses
  stayed within 30 metres, but sparse logging while walking slowly left steps of a few
  minutes over 60 to 120 metres, where a photo is at worst half a step off, better than
  the drift common in geotagged photos. Nothing is
  extrapolated beyond the first or last fix. Both limits are constants until real tracks
  show they need to be settings.
* GPX is read with Qt's XML stream reader, so no new library. Only track points count:
  routes and waypoints are plans, not where someone was and when. A point without a time
  cannot be matched; a file with none, as a map site exports a planned route, is reported
  as such rather than matching nothing in silence. A time without a zone is UTC, as GPX
  prescribes. Extensions (heart rate, cadence) are skipped.
* Add Location from GPX is a metadata dialog like the time edits: it reads each photo's
  capture time and whether it has a position, from the start of a JPEG, and matches again
  at once on every change of setting. A photo's moment is its camera time in the zone typed,
  or else its EXIF offset, or else local time, as for Change Time Zone, plus the seconds the
  clock was off. A photo with a position keeps it unless Replace is ticked, off by default, as one
  set by the phone or by hand is likely better than a track's. Several GPX files make one
  track. A photo off the track says how far before or after it lies, which shows a wrong
  zone or clock at a glance. Whether a photo has a position is read from EXIF only; one in
  XMP alone is replaced, as the edit removes XMP's position with EXIF's.
* The geotagging dialog draws the track beside the photos, with no map: a map needs tiles
  from a service, with its terms and a network connection, while the shape alone shows what
  matters, whether the photos fall along the walk or bunch at one end, as a wrong zone or
  clock makes them. The track is flattened around its start (equirectangular), true within
  a fraction of a percent over a day's walk or drive; north is up, the scale the same both
  ways, with a scale bar of a round distance. The steps where photos are not placed are
  dashed, by the same rule as the matching.
* An edit in place, a lossless rotation or a metadata edit, keeps the file as it was beside
  it, as photo.jpg_original, unless turned off in Settings, Behaviour. The checks refuse what
  the editors do not understand, but a bug could still write a file that looks whole and
  lost something, such as a maker note's offsets. The name is exiftool's, so its
  -restore_original and -delete_original work on it. The first original is kept, so after
  several edits it is still the file as it came. It is a hard link made before the atomic
  rename, which copies nothing, or a copy with the same time where the disk has no hard
  links, as FAT and exFAT; the writers themselves are unchanged. If it cannot be made, the
  file is not edited. Saving an edited picture and JPEG XL repacking are not covered: one is
  asked for, the other writes a new file and checks it restores.

## A command palette over the menu bar

* Ctrl+Shift+P, as in VS Code, and F1 open a box at the top of the window that finds any
  command of the menus by a few letters, fzf style, and runs it with Enter. It is a way to
  reach a command whose menu is not known, and in full screen, where the menu bar is hidden,
  the only way short of its shortcut. The keys are on the window, not on a menu item, so they
  work there too.
* The menu bar is the one source of commands: every item of it is an Action, and the list is
  read from it each time the box opens, so nothing is registered twice and what a command is
  called, its shortcut and whether it may run are the menu's. Context menus, the path bar and
  dialogs are not listed; their commands are in the menus or belong to what they are on. An
  action reached from two menus is listed once, from the first.
* Each row shows the menu path in grey, as several commands share a name (Rotate 90° Clockwise
  in Rotate and Flip and in Lossless JPEG). A command that cannot run now, by itself or by a
  menu around it, is shown greyed rather than hidden, so that it is found and seen to be
  unavailable.
* Names are matched, and with them an action's optional `keywords` typed as such, each word of
  the query the start of a keyword: "exit" finds Quit before Apply EXIF Orientation, over whose
  letters it is only scattered. On an equal fit the name comes first. Only then, ranked below
  all of those, letters of the menu path and of the keywords, each word of the query within
  one of them. The path is not ranked with names, as a word of it, such as Edit, fits every
  command of that menu.
* The command runs once the box has closed, so that one opening a dialog or taking the keys
  finds the window as it was.
* The list (`CommandList`) and the box are in the kit, as they know nothing of this program.
  Other sources of commands may be added to the list later; it takes rows of plain values.

## Too large is an error of its own

* Every refusal for size alone, by a decoder's memory limit or by the thumbnail's rule against
  reading a picture without reduced levels whole, returns the same `kTooLargeError`, and a
  caller tells it apart by comparing with it. Errors stay strings everywhere else; one kind
  needed telling apart, which did not justify an error type through every decoder.
* Under a thumbnail that could not be made the cell says "File too big" or "Invalid image
  file", so that a picture merely too large is not taken for a damaged one. Qt's Image reports
  only that it failed, so the provider remembers the ids it refused for size, and the cell
  asks `ThumbnailStore.failureText` once the Image has failed. The id holds the file's time,
  so a changed file is asked anew.
