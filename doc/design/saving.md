# Saving

Writing pictures, and the JPEG tools that do not encode again.

## Writers

* `encodeImage` and `writeImage` in core write JPEG, PNG, TIFF, WebP, AVIF and JPEG XL. Each format
  has its own options struct, and the struct passed chooses the format. Save As uses them.
* Defaults: JPEG quality 90, 4:2:0, progressive. PNG level 6. TIFF Deflate with a predictor.
  WebP quality 85, effort 4. AVIF quality 70, speed 6, 4:2:0. JPEG XL distance 1, effort 7.
* Lossless: PNG and TIFF always, WebP and JPEG XL as an option. Lossless AVIF and lossless
  JPEG are left out, as almost nothing uses them.
* Depth: each format keeps what it can. 16-bit stays 16-bit in PNG, TIFF and JPEG XL, becomes
  10-bit in AVIF, and 8-bit in JPEG and WebP. Float stays float in TIFF and JPEG XL and becomes
  16-bit in PNG and AVIF, taking 0 to 1 as the range. Alpha is written where the format holds it
  (see "Transparency" in [images.md](images.md)); without alpha the fourth channel is never
  written.
* **8 bits per channel** in the dialog reduces PNG, TIFF and lossless JPEG XL, with noise of one step
  so that a smooth sky shows no bands. The noise depends on the place alone, so the same picture
  gives the same file, and values that 8 bits hold exactly stay exact.
* **Convert to sRGB** converts the colours at the depth they have, before any reduction, writes no
  profile and marks the EXIF as sRGB, or an Adobe RGB camera's mark would have the file converted
  again. It is off here, as a save keeps the picture's colours: what sRGB cannot show is lost for
  good. Neither is ever done by a save that shows no dialog.
* Images whose pixels are all gray, at any depth, are written as grayscale where the format has
  it (JPEG, PNG, TIFF, JPEG XL). An RGB profile then becomes a gray one made with lcms from its
  green curve and D50 white. For a matrix profile with one curve for all three channels, which
  covers sRGB, Adobe RGB and Display P3, that shows every gray exactly as before. Other RGB
  profiles keep the pixels RGB. WebP and AVIF have no gray here.
* The ICC profile is written when its colour space matches the pixels; without one, PNG gets
  an sRGB chunk, AVIF sRGB colour codes and JPEG XL an sRGB colour encoding. Lossy JPEG XL
  stores a profile it recognises as a compact description and gives back an equivalent one,
  not the same bytes.
* EXIF is written to JPEG, PNG (eXIf), WebP, AVIF, JPEG XL and TIFF, with the orientation reset
  to 1, the pixel dimensions set and the thumbnail unlinked, as the pixels are written as given.
  In TIFF it is no block but the page's own tags: libtiff writes the file in the EXIF's byte
  order, and its camera tags, EXIF and GPS directories are then appended and linked from a new
  first directory (`ExifDirectories::addToTiff`), with no values to swap. Left out are the
  MakerNote, whose own offsets may not survive the move, and the tags EXIF has for JPEG alone.
* The density (XResolution, YResolution, ResolutionUnit) is kept with the EXIF: for a photo it
  is only a size to print at, but a scanner or ImageJ writes what a pixel spans. A TIFF is given
  the source's, as baseline TIFF wants one, else 72 pixels per inch. ImageJ puts the unit of its
  density in its description (`ImageJ=` ... `unit=micron`), so without the source's density that
  description is left out of a TIFF rather than paired with the default. exiftool still calls
  Deflate not baseline; it is in every current reader, so it stays the default.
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
  JPEG XL boxes and TIFF tag 700. A TIFF page's EXIF is gathered into a block like a JPEG's from
  the file libtiff has mapped (`ExifDirectories::pageExif`): its camera tags, density, EXIF and
  GPS directories, without the MakerNote. Its fields are read from that block too, which gives a
  TIFF its position, as libtiff reads no GPS. BigTIFF pages give none.
* Keeping camera data is the default. Removing the location empties the GPS directory, zeroing
  its values as well so that no trace stays in the bytes, and overwrites the `exif:GPS*`
  properties in XMP with spaces, which keeps the packet's size and its XML valid. Place names
  typed into XMP stay.
* Saving a JPEG as JPEG compresses it again, and the dialog says so and points to the lossless
  tools.
* The format's options could still move into the chooser, so that saving is one window.

## Saving over the original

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

## Leaving an image with unsaved changes

* It must not be possible to leave an unsaved image in the current tab without deciding:
  moving to another image or folder asks to save or discard, or stays put. If tabs are
  added, other tabs can be used freely, since each keeps its own unsaved document.
* An image being saved just as it is needs no question: the save holds the edited picture itself,
  so the user moves on and it ends in the background. If it then fails or is stopped, only the
  program still holds the edits, and it asks to save them elsewhere or discard them. That question
  has no way out without an answer, and the window does not close over it.
* With edits made since that save began it does ask, and Save waits for the save running. A save
  is the only job that waits; the others cannot be started during one.
* When a save ends, it marks as saved only the picture it wrote. An image edited since is neither
  loaded again nor left for the new file, and nor is one the user has moved to meanwhile.
* A save chosen on leaving that fails or is called off forgets the leaving, or a later save would
  move on by itself.

## Stopping a save

* Cancel leaves no new file, and one to be replaced stays as it was. The writers build the file in
  memory, so nothing is on disk before the end.
* JPEG XL can take minutes and has no call to cancel, but does its work through a runner given by
  the program, which refuses more once stopped. On 12 megapixels it ended within about 0.3
  seconds. The other formats run to their end and the result is thrown away.

## Closing the window during a file job

* Closing while a file job runs (copy, move, metadata, Save As and the rest) asks first:
  Close When Done, Stop and Close, or Cancel. 
* Either way the window stays open until the job has ended, then closes by itself. Waiting
  there rather than in the job's destructor keeps the progress showing, and the window never
  seems to hang on the job's last file, such as a large conversion.
* The job question comes before the one about unsaved edits, as saving is itself a job.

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
* A file may be read while it is replaced, as for its thumbnail. Windows forbids that unless the
  reader allows it, which standard streams do not, so pictures are opened as an `InputFile`
  (`src/core/save/file_io.h`), with `FILE_SHARE_DELETE`, and replaced by a rename with POSIX semantics,
  as the usual one refuses a file that is open at all. Where the disk does not know that rename,
  or another program, such as a virus scanner, holds the file, the usual one is tried for up to
  a second.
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
