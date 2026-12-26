# Pictures and how they are drawn

Formats, levels and tiles, colour management, resampling and transparency.

## Image model

* Everything is tiles of pyramid levels of subimages, including a small JPEG. There is a
  single display path, so big TIFFs are a new decoder rather than a new viewer.
* Subimage: a page or an animation frame, each with its own format, orientation, ICC
  profile and levels. Reduced resolution copies are levels, not subimages.
* JPEG decodes the whole image and serves tiles as zero-copy views, because a JPEG cannot be
  entered mid-stream. Its reduced levels are halved like any flat image's, so they look the
  same as those of a PNG or the JPEG XL repacked from it. libjpeg's 1/2, 1/4 and 1/8 scaled
  decoding only gives the first rough preview, and the levels of a JPEG too big to decode whole
  (over the memory limit below). The full decode stays in memory while the image is open, about 100 MB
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
* The file stays open while the source lives, yet the browser must be able to rename, trash or
  delete it meanwhile. On Windows libtiff's own opening forbids that, so `TiffHandle` opens the
  file itself with `FILE_SHARE_DELETE` and gives libtiff its own read, seek and map functions.
  There libtiff keeps no mapping of the file, as the Recycle Bin refuses a mapped file even with
  deletion shared; only the EXIF of the pages is read from a mapping, released before the open
  returns.

* PNG, WebP, AVIF and JPEG XL cannot be entered at a tile or scaled while decoding, so they share
  a source that decodes the whole picture on first use and serves tiles as views. Large ones
  get overviews like any flat image. WebP, AVIF and JPEG XL are optional at build time. PNG is
  required, like JPEG and TIFF: it is the most common format after JPEG, and libpng is on every
  system.
* Alpha is decoded, kept and written for PNG, TIFF, WebP, AVIF and JPEG XL, see "Transparency".
* AV1 and JPEG XL have no flag for lossless. AVIF storing RGB directly is treated as lossless.
  JPEG XL keeping the original colour space is called "likely lossless".

## Older formats, read only (2026-11-19)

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
  it. One that would take more than 256 MB decoded, past a texture of 8192 x 8192, is refused:
  with so little to check, a damaged file of a few bytes claimed gigabytes and was believed.
* GIF shows its first frame on the file's logical screen, transparent where the frame does not
  reach, as browsers do rather than in the background colour the specification names. An
  animation is marked as such, like WebP's, until animation is played.
* PFM is taken as linear light in sRGB primaries, which is how renderers write it; the format
  says nothing of colour. Netpbm above 8 bits gives 16-bit pictures.
* The open dialog's types come from core's list of extensions, not a list in QML.

## Previews of camera RAW files

Cameras store a finished JPEG in the RAW. That is shown, with nothing developed and no library for it:
`core/formats/raw_preview` finds the JPEG and hands it to the JPEG source.

| Format | Structure | Tried on |
| --- | --- | --- |
| RW2 (Panasonic) | TIFF with its own magic number, JPEG in a tag; newer cameras have a second one of full size | G5, G80, G9 II, GF1 |
| ARW (Sony) | TIFF; newer cameras have a JPEG of full size | A6000, A7 V, RX10 V |
| RWL (Leica compacts) | an RW2 under another name | D-LUX (Typ 109) |
| RAF (Fujifilm) | own header pointing at the JPEG | X100V |
| NEF (Nikon), CR2 (Canon), PEF (Pentax), SR2 (Sony R1), SRW (Samsung), 3FR (Hasselblad), DNG | TIFF | D70, Z9, Z5 II, 5D, SL2, K-x, K-5 II, NX300, X2D II, GR IV, Leica |
| ORF (Olympus) | TIFF with its own magic number, the larger JPEG behind the maker note | OM-1, OM-5, PEN-F |
| CR3 (Canon) | boxes as in MP4: the full JPEG is a track, the tags three TIFF structures | R1, R8 II |
| CRW (older Canon) | heaps within heaps, without EXIF; only camera and date are taken | G6 |

* A format is recognised by its content, but its extension is offered as readable only once there were files
  to check it with. NRW opens this way and is not offered yet.
* **The preview is sharp but smaller,** often 2 to 5 Mpx. The details give both sizes: "Preview
  1920 × 1440 of 4592 × 3448". The largest JPEG in the file is taken.
* **Orientation:** the preview may carry its own EXIF orientation, or only the RAW may. The
  preview's is used if it has one, otherwise the RAW's, never both.
* **What was found:** Panasonic's smaller JPEG, 1920 pixels wide, has full EXIF, lens included. The G9 II
  adds one of full size without any, so it is described by the EXIF of the smaller. Sony's, 1616 × 1080,
  has none and takes the RAW's own tags. Fujifilm's, 4416 × 2944, has its
  own EXIF. None has black bars, so nothing is cropped.
* Directories may be anywhere: a Ricoh DNG has them after the picture data, 31 MB into the file. Only they
  and the values they point to are read, and put together into a block of EXIF.
* Some have no JPEG at all, as the RAW of a Leica Digilux 2, V-LUX 1 and D-LUX 3, and the DNG of a
  Blackmagic cinema camera. Only the JPEG beside them can be shown.
* The size of the photo is the one inside the sensor's borders, or DNG's crop, where the file tells it.
* The largest JPEG is told by its frame, not its length, and only a frame that can be shown counts: a DNG
  keeps the RAW data itself as a lossless JPEG.
* EXIF comes from the RAW, so Date Taken and the details work as for a JPEG.
* Reading is bounded: offsets and lengths are checked against the file, and only the preview is
  read, not the 20 to 60 MB around it.
* Editing starts from the preview. No RAW is ever written.

## Memory limit

* One picture may take half of the physical memory: 3/8 for its decoded pixels and 1/8 for the
  overviews (`core/util/memory_limits.h`). With 8 GB that is 3 GB of pixels, about 800 megapixels
  in 8-bit colour. The other half is for the next picture, which decodes while the last is still
  held, for a second copy while editing, and for other programs. Two thirds left too little.
* Physical memory rather than free memory, so that a file which opens today opens tomorrow. If the
  system does not tell, the limits are 8 and 2 GiB.
* A picture over the limit is refused by its header, with the memory it needs and the memory
  there is. Opening it after a warning would only have the machine swap. A JPEG opens at reduced
  sizes instead, and a tiled TIFF is read by parts, so the limit does not concern it.
* The limit is for one picture: two in a comparison may take twice as much.

## Overviews

* A flat image larger than 1024 pixels gets generated levels, down to 1024 on the long edge,
  because fit-to-window would otherwise need every tile. They are built once, by reading the whole
  image, and kept in memory up to their share of the memory limit. Damaged tiles stay black.
* This is what a large flat file costs on first display: roughly a second per 100
  megapixels, single-threaded, because tiles are decoded under the source's one mutex.
  Pyramid files avoid it and open in milliseconds. Parallel decoding would speed it up, and
  a persistent cache of overviews could avoid it for flat files too.

## Display range

* Pixels are converted for display on the worker thread, with a low and high value per image:
  8-bit images to `Bgrx8`, deeper ones to `Rgba16` (`toDisplayWide`, colour managed 16 to 16
  bits) and then to half-float textures, so that stretching and adjusting them do not band. The
  software renderer gets `Bgrx8` throughout, as it shows no more. Half floats hold about 11 bits
  near white and more below, and the shaders work in float.
* The colour preview's shader runs on the level's pixels before Magic Kernel Sharp, as the
  adjustment comes before resampling once it is applied, and both read half-float textures.
* The last pass dithers: Magic Kernel Sharp's, or else the colour preview's, which deeper
  images pass through for that even when nothing is adjusted. Triangular noise a step of the
  output wide (`ViewSettings.ditherStep`, 1/255 for an 8-bit window) keeps the average of each
  area at its true value, so smooth gradients show grain finer than the eye resolves instead of
  bands. The hash needs no integers, as the kernel's shaders still build for GLSL ES 1.
* A 10-bit window is asked for in Settings, Viewing, or with `IV_OUTPUT_BITS=10`, and takes OpenGL:
  Qt Quick makes 8-bit swap chains through Direct3D, Vulkan and Metal, and offers deeper ones only
  for HDR (`QSG_RHI_HDR`, and on Windows only while HDR is on). OpenGL passes 10 bits per channel
  to the driver's pixel format, which NVIDIA and AMD give for windows. The bits are read from the
  context once the window draws (`DisplayOutput`), never assumed, so the dither step is right
  either way, and About shows them with the API. `QSG_RHI_BACKEND`, when set, still chooses the
  backend, though only OpenGL then gives 10 bits.
* `IV_NO_DITHER=1` turns the dither off, as on an 8-bit window it makes a 16-bit gradient look
  smooth and so hides whether 10 bits arrive. `tools/gradient_test.py` writes the image to
  check with (`doc/manual-checks.md`).
* Float images default to auto contrast (0.1% percentiles of the coarsest level), because
  they have no natural range. Float colours with a profile do not: the profile says what 0 to 1
  means, so they are a rendering or an HDR photograph, which stretching to its brightest lamp
  made dark and left unmanaged. 16-bit and 8-bit gray images default to the full range, and offer
  auto contrast, since gray images are often measurements that use a small part of it. 16-bit
  images keep the full range by default because stretching a
  photograph would falsify its exposure, so one that uses a small part of the range looks
  dark until auto contrast is turned on. Thumbnails follow the same default. Auto Contrast is
  one toggle that stays as it is set, remembered between sessions: turned on, every image
  with more than 8 bits has it, and turned off, none has it but those that default to it. The
  button is lit while the image shown has it.  8-bit images never have it: they are shown as
  they are.

## Rendering

* Public Qt Quick scene graph API only (`QSGSimpleTextureNode`, `ShaderEffect`), so it runs on every
  backend of Qt's RHI without code for any of them. Shaders are written once, in Vulkan's GLSL
  (`assets/shaders`), and `qt_add_shaders` translates them at build time to SPIR-V, HLSL, Metal's
  language and OpenGL's GLSL. Qt chooses the backend: usually Direct3D 11 on Windows and OpenGL on
  Linux; `QSG_RHI_BACKEND` overrides it.
* Orientation is applied by the scene graph transform, not by rotating pixels.
* Generated levels are halved with the weights 1 3 3 1 rather than averaged over 2x2 pixels, and
  8-bit ones in linear light. What a level keeps of detail too fine for it stays there, moving
  with the image, and no later filter can tell it from the picture. On a fine test chart that
  was the visible moire; it costs about twice the time of the average, 220 ms against 120 ms for
  20 megapixels. Levels stored in a file stay as they are.
* Without sharp resampling the view moves to the
  next level earlier (a reduction of at most 1.6), as bilinear filtering skips pixels beyond that.
* Sharp resampling is always on; only the GPU tests turn it off, to compare. Bilinear enlarges a
  level by up to 1.25, which shows as blur just above each level's scale. Sharp resampling uses
  Magic Kernel Sharp 2013. When reducing, the Magic Kernel runs across and down in linear light,
  and a third pass applies Sharp's -1/4, 3/2, -1/4 to the reduced picture in display encoding.
  Why not all of it in linear light: [below](#linear-light-when-and-when-not).
* When enlarging, up to 200%, the kernel's units are texels of the source, so the sharpening
  cannot be split off, and the whole kernel runs in linear light in the first two passes.
* It is built from `ShaderEffect` and layers, public API only. Tiles cannot be filtered one by
  one, as the kernel reaches past their edges, so the view draws them into a texture at the
  level's own resolution, aligned to its pixels, and the kernel reads from that.
* `ImageSurface` holds the view, its handles and the filter, so that the large view, the preview
  and both sides of a comparison stay the same.
* The kernel stays on while the image moves. Switching to bilinear for movement and back when it
  stopped was tried, and showed as heavy flicker.
* At exactly a level's scale, the image itself and a level stored in the file are shown as they
  are. A level the program reduced without sharpening (halved with 1 3 3 1, which is the Magic
  Kernel without its Sharp, or scaled by libjpeg) takes the sharpening step alone, -1/4, 3/2,
  -1/4, on display values too: without it, 50%, 25% and 12.5%, exactly where the zoom steps land, looked
  softer than 40% or 60%, which the full kernel sharpens once. The level cannot be sharpened when
  made, as it is also the source of the next reduction, which would sharpen twice.
  `LevelInfo::soft` marks such levels, apart from `generated`, which says what a level costs.
* It stays out from 200%, where pixels are meant to be seen, and on the software renderer. Tiles
  outside the view are read for the kernel's margin, so it costs slightly more decoding.
* The first pass decodes through a table of 256 values, read between them for deeper input, as it
  runs for every texel the kernel reads. The second encodes with `pow`, because a table for its
  float input was no faster. On Intel UHD 620 at 1920x1000, in the worst case just above 50% zoom, frames
  take 17-18 ms with the table and 18-19 ms with `pow`, against 12-13 ms with no conversion at all,
  so the rest of the cost is in reading the texels.
* The separate sharpening pass costs less than it saves, as the two before it read 3 texels per
  unit of the kernel instead of 5: on the same GPU and size, timed by GPU queries for the passes
  alone, 37 ms against 50 just above 50% zoom and 12 ms against 18 at exactly 50%. The machine was
  saving power, so only the ratio compares with the frame times above.
* The passes assume the sRGB curve, so with another display profile linear light is
  approximate.

## Linear light: when and when not

**Neither is right or wrong:** each keeps one thing and gives up another, and which loss matters less
depends on the picture. These are our choices and what they cost. What light would do by itself is
computed in linear light; what is judged by eye, or is defined on stored values, on display values
(the sRGB curve), whose equal steps look about equal, as equal steps of light do not.

| Operation | Where | Why |
| --- | --- | --- |
| Averaging pixels: reducing, levels, turning | linear | An average stands for the light of an area seen from afar. Black and white pixels average to 188, while the 128 of display values darkens lights at night and sky between twigs. The cost: dark text on white comes out lighter and thinner |
| White balance, exposure, tone, haze | linear | They undo or repeat what happened to the light |
| Sharpening after reducing | display | It is contrast for the eye, see below |
| Saturation, vibrance, lightness | Oklab | Even steps for the eye, with hue apart from chroma |
| Colour tables, curves, luma of JPEG | display | Defined on stored values |
| Blending over a backdrop, dither | display | As other programs blend, so a file looks the same; dither hides steps of the output |
| Deeper gray and floats in Resize | as stored | Often measurements, or linear already |

**Sharpening** adds and takes away the same amount on both sides of an edge. In light, that amount is
a small part of the light side and all of the dark one:

| Case, 8-bit values | Before | Linear | Display |
| --- | --- | --- | --- |
| Edge from 32 to 160, dark side | 32 | 0 | 20 |
| The same edge, light side | 160 | 166 | 172 |
| Black line on white, covering half a pixel | 188 | 137 | 155 |
| White line on black, covering half a pixel | 188 | 225 | 255 |

* **For display values:** no black outlines around light text on a dark screen, or on branches against
  the sky. We mind these more, as the outline was not in the picture; that is a preference.
* **For linear light:** dark text on white is bolder. On display values it comes out thinner and
  greyer, which shows on scans and screenshots of documents. For those alone linear light would be the
  better choice; High in Resize gives some of it back.
* The kernel's author does all of it in linear light in his reference program.
* **No difference** for texture of low contrast, where the curve is nearly straight.
* A weaker linear sharpening trades one for the other: no single strength suits both sides of an edge, and it
  would soften texture that had no outlines.
* A limit on the overshoot by the pixels around was tried on a branch and left out: it also weakens
  hair, grass and glints, which are the darkest or lightest pixels around them.

**Exceptions as things are:** enlarging runs the whole kernel in linear light, as it cannot be split.
Levels and Straighten still average 16-bit colour as stored, which darkens its fine contrast. So does
the first level of a picture too large for all its levels in memory, in 8 bits too, as it is reduced
by more than half in one go (`scanBase`).

## Colour management

* LittleCMS (MIT) converts on the CPU in `toDisplay`, on the workers, so it is part of making
  a tile and the GPU only sees the result. It is required, unlike the optional formats.
* Only what is displayed is converted. Decoded pixels, the histogram and the file stay in the
  image's own colours, so editing can work in those too.
* An image whose conversion would change no colour by more than one 8-bit level gets no
  transform at all. Most files are sRGB, and those keep their zero-copy path.
* Pictures with more than 8 bits are converted at 16 bits for the GPU, after stretching; stretched
  floats are not converted, as they are data whose encoding may be linear.
* Transforms are cached per profile, format and display, since a folder tends to use one or
  two profiles.
* Relative colorimetric with black point compensation, not a setting: colours inside the
  display's gamut stay exact and shadows do not clip.
* No profile means sRGB. A damaged profile, or one that does not fit the pixels such as CMYK
  on pixels already converted to RGB, is treated the same.
* What a file says without a profile is turned into one, so there is a single path: AVIF
  code points, PNG cICP, gAMA and cHRM in the order of the PNG specification, and EXIF for
  cameras set to Adobe RGB. PNG's gamma of 1/2.2 counts as sRGB, as that is what encoders mean.
* The display defaults to sRGB, which is correct where the compositor manages colour, as KWin
  does on Wayland. Choosing a monitor profile is for systems where nothing else applies one;
  doing so under such a compositor would correct twice.
* One display target for the application, not per window, until a second window exists.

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
* PNG, TIFF, WebP, AVIF and JPEG XL decode alpha and write it, and edits keep it. What does not need it
  sees the picture on mid gray, by calling `flattened`: the probe, the histogram, Auto
  Contrast, the small picture put on the clipboard with a copied file, and writing to JPEG. Lossless WebP and JPEG XL are told to keep the colours
  under full transparency, which they otherwise replace with what compresses best: the picture
  would look the same, but would not be the same numbers. AVIF writes alpha without loss at any
  quality, as it is small beside the colours and its losses show as fringes. Gray pixels with alpha
  are written as gray with alpha where the format has that.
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
* The view shows transparent parts on dark squares, light squares or plain mid gray, chosen in
  Settings, Viewing; dark is the default, as the surround is dark. The colours come from `Theme`,
  neutral like the surround. The picture is put on them on the CPU, as tiles are made, after the
  conversion for the screen, so the backdrop keeps its colours however a picture is stretched.
  Doing it there rather than drawing squares behind textures with alpha keeps one path for
  everything that shows pictures, the software renderer and comparing included; the GPU path is
  only a faster way for some pictures. The cost is that a square is 8 pixels of the level shown, so
  past 100% the squares grow with the picture. The squares continue from tile to tile.
* Put off, perhaps for good, as the rest covers what transparency is wanted for: the probe
  showing alpha (it shows the pixel on mid gray), and a warning when saving to a format
  without alpha, such as JPEG, with a fill colour to choose. Saving to such a format puts
  the picture on mid gray without a word, and so will a batch conversion.
* A TIFF's first extra sample is its alpha if the file says so, in 8 and 16 bits and floats; an
  extra sample of no said meaning stays unshown, as it may be a mask, and so does alpha among
  signed or 32-bit integers, whose opaque value is not certain, and in what libtiff converts to
  RGBA for us. Colours stored multiplied ("associated") are divided on reading, which in 8 bits
  is not exact, but nearer than not showing alpha. Written is always the other kind, with the
  colours as they are.

## Known limitations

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
