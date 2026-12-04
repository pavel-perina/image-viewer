# Adjust in sections, and white balance

Three steps, each usable on its own: the panel in collapsible sections with nothing new, then
white balance as the first section, then a strength and an export for the colour table. Steps 1
and 2 are built, as described in `decisions.md` under Colour adjustment, and the strength of
step 3; its export is proposed. Steps 4 and 5, exposure, boxes that show a section's state and
tone in stops, are built, with a graph of the tone curve over the picture's tones; Levels, and
with them the histogram of step 6 under their handles, were then removed. Proposed are the
info panel's histogram following the edit, a free curve when one is missed, local tone, and
masks with a second set of adjustments.
Where the build differs from what follows:

* The correction scales the picture's R, G and B, normalised to keep a neutral's brightness,
  instead of Bradford adaptation, which far from 6500 K turned ordinary colours negative.
* Profile matrices are referred back to D65 from the D50 that ICC keeps them at.
* Colours white balance pushes out of range are fitted towards the gray of their luminance in
  the picture's RGB, not in Oklab, which assumes sRGB.
* The patch is outlined once picked and while dragging, not under the hovering mouse.
* The colour table's Clear is the section's Reset.
* In use is shown by the section's reset arrow being enabled, not by a mark in the accent, and
  since step 4 by its box too.
* Contrast in Tone is made of two halves of logistic curves rather than of powers, which were
  flat or vertical at white. Tone reads a pixel's tone from its brightest channel for now
  (see "Open: the norm"), and the zones' weights are those in `toneGains`.

## 1. The panel in sections

Adjust already runs its stages in a fixed order, which the panel shows with muted captions:
Levels, then Oklab, then the colour table. This step makes those captions into sections and
changes no behaviour.

* Each section has a `PaneHeader` that collapses it. The header shows that the section is in
  use, in the accent colour, also when collapsed, and has a reset for that section alone. The
  panel's own Reset still resets everything.
* Each header also has a switch that bypasses its section while keeping its values, to see
  whether that part helps. A bypassed section is left out of the preview and of what Apply
  applies. Unlike reset, it loses nothing.
* Sections are stacked top to bottom in the order they apply, so reading order is processing
  order. No tabs: they would hide the order.
* Which sections are collapsed is remembered, as tool state, not a preference.
* Each section starts at the identity, so a section left alone changes nothing.
* Sections, in order: White balance (step 2), Levels, Oklab (brightness, contrast, midtones,
  saturation, fitting strong colours by chroma), Look (the colour table; step 3 adds to it).
* Adjust stays a tool for the colour of each pixel, applied as one `ColorEdit`, so it keeps one
  preview, one before and after, and one Apply. Geometry and changes that look at neighbouring
  pixels stay tools of their own.

## 2. White balance

Corrects the colour of the light a picture was taken in, or changes it on purpose. For a picture
already rendered (JPEG, PNG, TIFF), not raw sensor data.

### What the controls mean

A rendered picture has already been white balanced by the camera or whoever made it, and the
light it was taken in cannot be recovered from its pixels. So the controls do not read or
restore the original white balance: they say what white the picture is to be taken as having,
relative to how it is rendered, and correct that to neutral.

* **Temperature**, in kelvins: the assumed colour of the light. 6500 K means the picture is taken
  as neutral already: no change. Setting 3200 K says it is to be read as lit by tungsten, so it
  becomes bluer to compensate; 9000 K makes it warmer. The direction is the one cameras and raw
  editors use for the number, so it reads as people expect.
* **Tint**, from -100 (green) to +100 (magenta): how far the light was off the line of
  temperatures, towards green or magenta, as fluorescent and LED light often is. 0 is no change.
  As in other programs, the sign says which way the picture moves: +100 makes it magenta,
  which corrects green light.
* **Pick gray**: click something that should be neutral, or drag a rectangle over it, and both
  controls are set so that it becomes neutral.
  * A click averages a square patch centred on it, of a size chosen beside the button: 1, 5, 11
    or 21 pixels across, 5 by default. One pixel is rarely enough: noise and JPEG blocks shift
    its colour. A dragged rectangle averages all of it, for a gray card, a wall or a cloud.
  * While picking, the patch is outlined on the picture, by an overlay derived from
    `ImageOverlay` like the probe's; the probe itself reads one pixel and stays as it is.
  * The colour is averaged in linear light, from the picture as it enters Adjust: before white
    balance, levels and the colour table, so that neither the current settings nor a look sway
    it, and picking the same place again gives the same values.
  * Patches that are mostly transparent, nearly black or clipped are refused, with a message
    saying why, as their colour says nothing reliable about the light.
* **Auto**, later: a suggestion that sets the controls, never applied unasked. Simple estimates
  all fail on some scenes (gray world on a forest, the brightest pixels on a coloured lamp); the
  one to try first is a power mean ("shades of gray") over the pixels that are already nearly
  neutral in Oklab, as it fails least. Learnt estimates are out of scope.
* Off for gray pictures, which have no colour to correct.

The two numbers together describe one white point: a temperature says where on the line of
temperatures it lies, and the tint how far off that line. That is why picking one gray sets both.

### Kelvins and mireds

A mired is a million divided by the temperature in kelvins: 6500 K is 154 mireds, 3200 K is 313.
Both are absolute; the difference is how evenly they step. The eye sees about the same change for
each mired anywhere on the scale, but not for each kelvin: from 3000 K to 3500 K is a large change,
from 12000 K to 12500 K a barely visible one.

So the control shows kelvins, and its slider moves evenly in mireds: the slider's position is
linear in mireds, and the kelvins shown are a million divided by that, so they are not linear in
the position. Dragging it by the same distance changes the colour by about the same amount
everywhere, and the warm end, where most corrections are, is not squeezed into a few pixels.
Kelvins grow to the right, as in other programs: the left end is 2000 K (500 mireds), the right
15000 K (67 mireds), and 6500 K sits about a fifth of the way from the right. The number can also
be typed, in kelvins. The range is 2000 K to 15000 K, where the
approximation below holds; beyond it the colour changes little anyway.

### How it is computed

* The temperature and tint give a source white; the target is D65, the white of sRGB. The source
  is placed relative to D65, so that 6500 K and tint 0 give exactly D65 and the edit is exactly
  the identity: D65 lies slightly off the line of temperatures, so a plain point on the line
  would not. Points on the line come from a published approximation of the Planckian locus
  (Krystek), with tint as a distance perpendicular to it in CIE 1960 uv; tint 100 is 0.02 there.
* The correction was to be chromatic adaptation by the Bradford matrix; it scales R, G and B
  instead (see above and `decisions.md`). Either way it is one 3 by 3 matrix, applied in linear
  light.
* It is the first stage of `ColorEdit`, before the curves, so tone is set on a picture with the
  right white. In the preview it is one `mat3` in the shader, right after decoding to linear; on
  the CPU, one matrix per pixel in the existing pass. 16-bit and float pictures go through it
  with no 8-bit step in between. At no change the stage is skipped, so the picture is untouched.
* The working space is the picture's own RGB, decoded to linear. Its RGB to XYZ matrix comes
  from the picture's profile when that is a matrix-shaper profile, as most are, and from sRGB
  otherwise, which is also what a picture without a profile is taken as. A wide-gamut picture
  is so corrected in its own primaries, not as if it were sRGB. The Oklab stages still assume
  sRGB; making them follow the profile too is a separate change.
* Colours pushed beyond what an integer format holds are fitted by chroma, as the Oklab stages
  fit theirs, when that option is on; floats keep them.
* Pick gray inverts the construction: from the picked colour in linear light to its white point,
  then the temperature and tint that place the source white there, found numerically. It sets
  absolute values, not a change from the current ones.

### Tests

* 6500 K and tint 0 change nothing, to the last bit, as the stage is skipped.
* A gray tinted by a known adaptation, from a known temperature and tint, comes back neutral when
  those are set, and Pick gray on it finds them.
* The correction from a white, followed by its inverse, gives back float samples
  that were not clipped, within float precision.
* Pick gray finds the same values when clicked twice, with white balance and a colour table
  already set, and refuses transparent, black and clipped patches.
* A patch averages what it covers: on noise around a gray, a 5-pixel patch lands nearer the
  gray than single pixels do, and a rectangle gives its mean.
* A picture with a wide-gamut matrix profile is corrected in its own primaries: a gray in it
  comes back neutral.
* The preview matches what applying gives, as the existing colour preview tests check.
* A gray picture is left alone.

## 3. Colour table: strength and export

* **Strength**, from 0 to 100 %: the table's result mixed with the colour before it, in the space
  the table works in, the values as stored, as other programs mix a look. This is exact, as it
  mixes two results for the same colour, and is how a look is usually toned down.
* **Export as .cube**: the whole Adjust edit, white balance included, written as a 33-point
  table, so that a look made here can be used in other programs. The table's points go through
  the edit as floats, so no clipping of an integer format is baked in; the table still holds
  only what its range and points can, and is interpolated between them.
* A .cube carries the colour transform only, not a profile: the exported table expects colours
  in the RGB of the picture it was made on, encoded as stored, and says so in its TITLE.

## Batch

Like the other edits, a `ColorEdit` holds values and no reference to the picture, so the same
adjustment can be applied to many pictures by the batch operations planned later. Pick gray is
the exception: it reads one picture, so in a batch the values it found are what is repeated.

## 4. Exposure, and boxes that show a section's state (proposed)

Brightness adds the same amount to every Oklab lightness, from -50 to +50 % of the scale. At
+50, black becomes a gray (L 0.5, about sRGB 99) and the middle gray of a photo (L 0.6) ends
past white: half the range is pushed onto everything. No photo editor works so any more;
Photoshop keeps it only as the legacy mode of Brightness/Contrast. What photo editors start with
instead is exposure: Lightroom since 2012 (Exposure, Contrast, Highlights, Shadows, Whites,
Blacks), darktable, RawTherapee (Exposure compensation, Highlight compression, Black, Shadow
compression, Lightness, Contrast, Saturation, then the curves), and newer raw editors with the
tone sliders in stops (Exposure, Contrast, Highlights, Midtones, Shadows, Whites in EV, Blacks
in %). This step adds exposure; step 5 replaces the rest of the tone controls.

### The panel, once steps 4, 5 and 7 are built

```
+- Adjust Colours ----------------------------------------+
| [x] White balance                                  (<-) |
|       Temperature        -------o--------    6500 K     |
|       Tint               -------o--------       0       |
|       Pick gray  [5 px v]                               |
| [x] Exposure and tone                              (<-) |
|       (graph of the curve over the tones)               |
|       Exposure           -------o--------   +0.00 EV    |
|       Contrast           -------o--------       0       |
|       Whites             -------o--------   +0.00 EV    |
|       Highlights         -------o--------   +0.00 EV    |
|       Midtones           -------o--------   +0.00 EV    |
|       Shadows            -------o--------   +0.00 EV    |
|       Blacks             -------o--------       0       |
|       [ ] Local   Radius ---o----              (step 8) |
| [.] Curve                                 (step 7) (<-) |
|       (histogram of its input, points to drag or type)  |
| [x] Colour                                         (<-) |
|       Saturation (%)     -------o--------     100       |
|       Vibrance           -------o--------       0       |
|       [x] Fit strong colours by chroma                  |
| [ ] Look                                           (<-) |
|       Teal and orange.cube      Strength 60 %           |
|                                                         |
|              [ Reset ]   [ Cancel ]   [ Apply ]         |
+---------------------------------------------------------+

  [x]  on, and changing the picture              reset arrow enabled
  [.]  at its defaults: changes nothing, greyed  reset arrow disabled
  [ ]  bypassed: values kept, left out           reset arrow enabled
```

### What changes

* **Exposure**, in EV, from -3 to +3, set in the section of tone, under its graph, and
  applied with white balance. It multiplies the picture's linear RGB by 2 to the power of the value: +1 EV is
  twice the light. Black stays black. What goes past white is kept, as the stage works in
  floats, for Tone (step 5) to bring under white; see "Clipping" below.
  It is the same kind of operation as white balance, a gain in linear light, so it is folded
  into that stage's matrix: in the preview the shader's one `mat3` is scaled, and on the CPU
  the existing pass multiplies by the scaled matrix. It costs nothing more, and at 0 EV with
  white balance at its defaults the stage is skipped, so the picture is untouched to the bit.
  The slider is linear in EV, with two decimals; values can be typed.
* Exposure applies to gray pictures too. The section is then available with Temperature, Tint
  and Pick gray disabled, as a gray picture has no white to correct.
* **A section's box shows its state** (the legend above). At its defaults the box is empty and
  greyed, so the column of boxes shows at a glance which sections change the picture, also
  folded. Moving a control turns the section on; Reset returns it to its defaults and its box
  to greyed; unticking bypasses it with its values kept, as now, and moving one of its controls
  turns it on again. This replaces "in use is shown by the section's reset arrow" above: the
  arrow still follows, the box says it first.
* Until step 5, Brightness, Contrast and Midtones stay as they are, and Levels until step 7.

### Clipping

White is a limit, not something to be preserved at any cost. The rule is only that nothing is
clipped before a stage that can use what lies beyond:

* White balance, exposure and Tone work in floats on linear light; values past white are kept
  until Tone has used them, then fitted by chroma or clipped for an integer format.
* Every curve on samples (Levels, later the Curve) takes its input as clipped to 0 to 1, as it
  does today. A float picture so keeps values past white only while no such curve is in use;
  that is accepted, not a promise to work around.
* Preview and Apply follow this same order, so they clip at the same places.

### Tests

* 0 EV with white balance at its defaults leaves the picture untouched, to the bit.
* +1 EV doubles linear values of a float picture, and -1 EV halves them; on an 8-bit picture
  black stays 0 and values past white clip, or are fitted by chroma when that option is on.
* The preview matches what applying gives at a few exposures, with white balance set too, as the
  existing colour preview tests check.
* A gray picture takes exposure, with temperature and tint disabled.
* A section at its defaults shows a greyed box; moving a slider ticks it; Reset greys it again;
  a bypassed section keeps its values and is left out of the preview and of Apply.

## 5. Tone in stops (proposed)

One section, Tone, right after white balance and exposure, replaces Brightness, Contrast and
Midtones of the Oklab section and the Highlight compression proposed earlier. Its sliders all
build one curve on luminance, so it is one stage, and one row of the shader's lookup image.

### The controls

Zones are measured in stops below white (0 EV) in linear light; middle gray, 18 %, is about
-2.5 EV.

* **Highlights**, **Midtones**, **Shadows**, from -2 to +2 EV: a gain for the tones of one
  zone, centred at about -1.25, -2.5 and -5 EV, fading out towards its neighbours. Shadows
  fades out below its centre too, leaving the darkest tones to Blacks. Highlights cannot fade
  out by white: a zone that moves 2 EV while its neighbours stay needs about 1.3 EV of width,
  or the curve turns back, so it keeps about 0.6 of its weight at white.
* **Whites**, from -2 to +2 EV: a gain that rises about white, from little at the centre of
  Highlights to half at white and nearly all a stop above, so it sets where the brightest parts
  of the picture end. Lowering it brings tones past white back under it, which does what a separate
  highlight compression would.
* **Blacks**, from -100 to +100, a strength with no unit: the darkest tones. Negative values
  set the black point into the picture, so the darkest tones become black; positive values
  lift them along a toe that keeps black at black.
* **Contrast**, from -100 to +100, 0 no change: an S-curve about middle gray, on the range from
  the darkest zone to white, that keeps both ends. With t that range scaled to 0 to 1 and g the
  place of middle gray in it: below g `g (t/g)^k`, above it `1 - (1 - g) ((1 - t)/(1 - g))^k`,
  with k = 2 to the power of the value divided by 100, the slope at middle gray. Outside the
  range the curve is the identity.
* The centres, widths and the exact shapes of the toe are settled by the tests below and a look
  at real photos; the ranges of the sliders are chosen together with the widths, so that no
  setting can turn the curve back.

### How it is computed

* On luminance Y in linear light, after the white balance and exposure matrix. The output
  luminance is the input's times a gain, `log2 Y' = log2 Y + sum of each zone's EV times its
  weight at log2 Y`, then Contrast and Blacks. R, G and B of a pixel are scaled together by
  Y'/Y, so tones change and hue and the ratio of the channels do not, as a curve per channel
  would change them.
* A gray picture has its one channel as Y.
* What is still past white after Tone, a bright saturated colour with one channel over, is then
  fitted by chroma or clipped as the option says. "Under white" is promised for luminance, not
  for each channel.
* The curve is a table on log luminance: 16385 samples from -16 EV to +8 EV on the CPU, 4096 in
  the shader's lookup image, read with linear interpolation. The upper end leaves room for +3 EV
  of exposure on a white that white balance raises further. Beyond either end the gain of that
  end applies: darker than the lowest point black stays black, brighter than the highest the
  curve goes on as a line through the origin, so it stays monotonic and float values beyond it
  stay apart. At its defaults the stage is skipped.
* The Oklab section keeps saturation, vibrance and fitting by chroma, and is renamed Colour.
* The Midtones gamma goes: a midtone in stops is what photographers mean, and midtones of data
  are shaped by a point of the Curve (step 7). No gamma is kept as a number.

### Tests

* At the defaults the picture is untouched, to the bit.
* On a ramp of gray in stops from -16 to +4 EV, at the ends of every slider and in their
  combinations, the curve is monotonic and keeps black at black.
* +1 EV of Midtones raises middle gray by a stop, within a tolerance, and moves white and the
  darkest zone by much less.
* Two gray patches at linear 0.375 and 0.75 (about -1.4 and -0.4 EV), raised by +2 EV of
  exposure to 1.5 and 3.0, both past white: with Whites at -2 EV both end under white and still
  apart, the brighter brighter; Highlights at -2 EV alone lowers them by less than Whites does,
  as it fades out by white.
* Two float values beyond the table's top, 2^9 and 2^10 times white, stay apart and in order
  through Tone, in the preview and in Apply.
* On a saturated red patch Tone keeps the ratios of R, G and B; a channel still past white is
  then fitted or clipped as the option says.
* Contrast keeps the ends of its range and has the slope it promises at middle gray.
* The preview matches Apply on the gray ramp and the red patch.

### The graph

At the top of Tone, a graph of exposure and tone as one curve, on axes in stops: the input
from -10 to +2 EV across, the output up to white, where the curve runs flat from where it is
clipped, as the picture is. (At first the output went a stop and a half past white, shaded as
what would be clipped; the tones then rose into that band and read as past white.) Axes in stops give every zone the same
width and show contrast as an S; on axes from 0 to 1 all the shadows would fit in the first
few pixels. Behind the curve, the picture's tones before, as a gray area, and after, as an
outline, along the same axis, so one sees where they went, as Lightroom and Capture One draw a
curve over the histogram of its input.

* The tones are counted by the norm Tone reads, in stops, after white balance and before
  exposure (`StopsHistogram`), on the level histograms measure, and again only when the
  picture, its white balance or the norm changes. The tones after are those moved along the
  curve, each bin spread over where its ends go, which is exact for the norm and costs
  nothing, so the graph follows a dragged slider at once.
* The curve's points come from the same `ToneGains` that applying uses, so the graph shows
  what is computed.
* While the pointer is on a zone's slider, or it is held, the graph shades that zone: how much
  of the slider acts on each tone.

### Open: the norm

What a pixel's tone is read from decides how saturated colours fare; grays are the same either
way. Luminance takes a saturated blue for a shadow (pure blue is -3.8 EV, a darker one -5.5), so
lifting the shadows pushes its blue channel past white and fitting then bleaches it; and it
takes a yellow for a highlight. The brightest channel reads them by how far they are from white,
and a curve that stays under white then never pushes any channel past it, but it treats
saturated colours as lighter than they look. A power norm lies between. Built with the brightest
channel, luminance kept as `ToneNorm::Luminance`; to be settled on photos of a blue sky and
yellow flowers.

## 6. Histograms that follow the edit (proposed)

A histogram measures the picture's values, not the screen, on a reduced level of 1 to 16
megapixels. While adjusting, the preview is drawn by the shader, so neither histogram follows
the sliders: both show the picture as it was. Each should show what it is used for.

```
  info panel                          Levels, later the Curve
  +------------------------------+    +------------------------------+
  |        result of the edit    |    |   its input: after white     |
  |   ,,                     ,   |    |   balance, exposure, Tone    |
  |  |  |  ._    _.-'"''-._ | |  |    |  ,     ._.--._          ,   |
  |  |  |_/  `--'          `| |  |    | | |__.'       `-.____ | |  |
  +------------------------------+    +------------------------------+
  Original (hold) or O: the original   ^ black     ^ gamma     ^ white
  while held, then the result again    the handles act on what is shown
```

* **The info panel shows the result:** the picture with the edit as it stands, following the
  sliders while adjusting, as in Lightroom. It answers what the picture will be once applied or
  saved, which is where a warning of clipping belongs too. It is also the histogram Tone is set
  by.
* **Original (hold)**, the toolbar button or the O key held down, already shows the picture
  before editing; while it is held, the info panel's histogram shows the original too, and the
  result again when let go. Both are kept, so the switch is at once.
* **Levels, and later the Curve, show their input:** the picture after the stages before them,
  which is what their handles act on. Today it is the picture as it entered Adjust, which white
  balance before Levels already makes slightly wrong, and exposure would make plainly wrong. It
  does not follow Original (hold): it is what the handles are set on, not a comparison.
* **Computed on the CPU.** The preview runs on the GPU and gives no histogram, so the edit is
  computed by `ColorEdit` on the histogram's reduced level, through the work queue: a newer
  request cancels an older one, and nothing blocks the UI thread. While a slider is dragged, a
  smaller level (about a quarter of a megapixel) keeps it quick; when it is let go, the usual
  level gives the histogram. The input of Levels needs only the stages before them, so it is
  cheap.
* **Sampled, not exact for the full picture:** a histogram of a reduced level is exact for that
  level, but reducing averages pixels, so it can show less clipping than the full picture has;
  alternating black and white pixels become a uniform gray. This is already so for the
  histogram today, and the panel says which level it measured.
* With no edit, nothing is computed: the result is the original, already measured.

### Tests

* With no edit, the result histogram is the original's, without computing anything.
* A known edit on a made-up picture (+1 EV on a float gray, a contrast on a ramp) moves the
  result histogram where the edit says; the source of truth is the same edit applied by
  `ColorEdit` to the same reduced level and measured, as that is what the histogram samples.
* Holding Original shows the original histogram, and letting go the result.
* The histogram of Levels on a picture with white balance and exposure set is that of the
  picture after them, not of the file.
* A burst of slider changes ends with the histogram of the last one; older requests are
  cancelled, not finished.

## 7. A free curve (proposed, when missed)

Levels are already gone (see the graph under step 5, and `decisions.md`), so the curve no longer
replaces them; it is made when something is missing that Tone does not do. What follows was
written while it was to replace them.

With Exposure, Whites and Blacks, photos need Levels little. What remains is precise work on
the samples: the black and white points of 16-bit, float and gray data, the output range,
midtones. A curve does all of that and more, as in Lightroom, which has no Levels, so the Curve
replaces Levels, in the same commit, so that neither is missing for a while. Their values are
not remembered, so no setting is retired.

```
  out
   1 |                      o  <- white point: drag across for the input
     |                  _.-'      white, down for the output white
     |              _.-'
     |          o-'        <- a point of its own: midtones, an S, anything
     |      _.-'
     |  _.-'
   0 o----------------------- in
     ^ black point: across for the input black, up for the output black
     (behind it, the histogram of its input)
```

* **One curve on R, G and B together,** on the samples as stored, as Levels work now; curves per
  channel can be added later. Its place is after Tone and before Colour: rough before fine,
  and the values past white that Tone uses are still there for it.
* **The end points are Levels:** each is dragged across for the input black or white and up or
  down for the output range. Points between them shape the rest, joined by a monotonic spline,
  so the curve never turns back.
* **No gamma as a number:** midtones are shaped by eye, with a point. A point dragged to the
  middle matches a gamma there but not along the rest of the ramp; entering a known gamma is not
  needed, so that is accepted.
* **Precision for data:** a point's input and output can be typed, and the view can zoom into
  the part of the range the histogram fills, so data in a hundredth of the range can be set.
  Levels' handles have 256 steps.
* **The histogram behind it** is that of its input (step 6), with the info panel's choice of log
  scale and fitting the range.
* It is the stage Levels are now, a table of 16385 samples on the CPU and a row of the lookup
  image in the shader, so the pipeline does not change.
* Tests: the identity curve leaves the picture untouched, to the bit; end points reproduce
  what Levels gave for the same black, white and output range, with gamma 1; the spline is
  monotonic for any points; typed values land where they say; the preview matches Apply.

## 8. Local tone (proposed)

Global Highlights and Shadows lift or lower a whole zone, and with it the texture inside the
zone, which then looks flat. Lightroom's Highlights and Shadows and darktable's tone equalizer
avoid that by taking the gain not from a pixel's own luminance but from its neighbourhood's, so
the zone moves and its texture keeps its contrast.

* **Local**, a box in Tone, and **Radius**, in % of the picture's diagonal. With it on, the
  zone gains of step 5 are read at the smoothed luminance of the pixel's surroundings instead of
  its own, and applied to the pixel.
* The smoothing keeps edges, so that a bright sky does not darken the edge of a dark roof next
  to it: a guided filter on log luminance, with the picture as its own guide (He, Sun and Tang,
  "Guided Image Filtering", 2010). At radius 0 each pixel is its own surroundings, which gives
  the global curve of step 5 exactly; a larger radius lets more of the neighbourhood set the
  gain, which keeps texture, and at some size gives halos along strong edges. Near the size of
  the picture the gain becomes nearly the same everywhere, an exposure.
* It is no longer an edit of each pixel alone, which this document says Adjust is. That is to be
  decided and written down in `decisions.md` when this step comes: the Oklab stages already work
  in chunks of rows, and `decisions.md` names local contrast as what will need a margin of rows
  around them.
* **The same in the preview and in Apply:** the smoothed luminance is smooth, so it is computed
  on the CPU at a working size set by the radius, not by the picture, and enlarged. The preview
  reads it as a texture; Apply computes it the same way at the same size, so both agree.
* Strong HDR looks (exposure fusion, local Laplacian filters) are another tool, not this one.
* Tests: with Local off, and with it on at radius 0, the result is that of step 5; on a
  made-up picture of a dark and a bright
  half, each with fine texture, Shadows +2 EV lifts the dark half and keeps the texture's
  contrast near its original, where the global curve flattens it; the edge between the halves
  shows no halo wider than a set number of pixels at the default radius, judged on a dark roof
  against a bright sky; the preview matches Apply.

## 9. Masks and a second set of adjustments (later)

A graduated filter on a sky, a vignette, a lighter face: one more set of adjustments, applied
through a mask. Not to be built yet; written down so that steps 4 to 8 leave room for it.

* **A second set of adjustments** on top of the first: everything Adjust has, white balance and
  exposure, Tone, Curve, Colour and a look, applied to the picture as the first set left it, as
  if on a copy of it in float. With g = first(pixel), the result is
  `mix(g, second(g), mask)`, mixed in linear light. So a photo warmed as a whole and then given
  a sky mask with only exposure lowered keeps its warmth in the sky; the second set starts at
  the identity and changes only what it is told to. The copy is never made: both sets are
  computed for the same pixel in one pass, which costs no memory and needs no alignment, and
  the edit still holds values only, so it works in a batch.
* Two independent looks mixed by a mask, each from the original, are not the aim; should they
  be wanted, the second set would start from the original instead.
* **Masks from geometry are signed distance fields,** a distance d from a shape in the
  picture's coordinates, turned into a mask by `smoothstep(-feather, feather, d)`:
  * a linear gradient, the signed distance from a line, `dot(p - p0, n)`;
  * an ellipse, for a vignette or a spot, `length((p - c) / r) - 1` after a rotation, which is
    not the exact distance but close enough for a soft edge;
  * inverted by `-d`, combined by `min` and `max` of the distances.
  They are a few numbers, independent of the resolution, so the preview of a reduced level and
  Apply on the full picture give the same mask, and in the shader each is a few lines and some
  uniforms.
* Their numbers are kept relative to the picture's width and height, so that a batch can apply
  them to pictures of other sizes. A vignette is centred on the picture as it is when the edit
  is applied, so one wanted around a crop is applied after it.
* Later masks: by a range of luminance or colour, from the pixel itself; refined along edges by
  the guided filter of step 8; painted with a brush, which needs a raster and the most interface.
* Exposure in a gradient is a graduated neutral density filter, and in an inverted ellipse a
  vignette, so neither needs a tool of its own.
* **Export as .cube** (step 3) holds a colour transform, the same for every pixel. Local tone
  and masks make the result depend on the place in the picture too, so the export writes the
  global stages alone and says so when local parts are left out.

## Order of building

Each part can be used on its own, in this order:

1. Exposure, with the histogram of Levels showing their input (the start of step 6): once +1 EV
   visibly moves the picture, the histogram under the black and white handles moves with it.
2. The section boxes that show their state (the rest of step 4).
3. Tone (step 5), with Brightness, Contrast and Midtones gone from the Oklab section.
4. The graph of Tone (below), then its zones set further apart, then Levels removed: built.
5. The info panel's histogram following the edit, with Original (hold) (the rest of step 6).
6. A free curve (step 7), once something is missing that Tone does not do.
7. Local tone (step 8), after a decision on edits that look at neighbouring pixels.
8. Masks and a second set of adjustments (step 9), when wanted.
