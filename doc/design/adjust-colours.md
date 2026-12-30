# Adjust Colours

Edit > Adjust Colours (A) is one edit, `ColorEdit` in `core/color/color_edit.h`. It changes each
pixel by its own colour alone, apart from Clarity and Haze, which read what is around it. It holds
values with no reference to the picture, so a batch can repeat it. The panel is described in [tools.md](tools.md), what may follow in [plans.md](plans.md).

## Stages, in this order

| Stage | Works on | Set in section |
| --- | --- | --- |
| Haze | linear light | Local contrast |
| Colours mixed to gray | linear light, by Oklab hue | [Black and White](#black-and-white) only |
| White balance and exposure, one matrix | linear light | White balance; Exposure and tone |
| Tone, one table of gains | linear light, in stops | Exposure and tone |
| A curve | samples as stored | none, kept for a free curve |
| Lightness curve; saturation and vibrance | Oklab | none; Colour |
| Colour table | samples as stored | Colour table |

* An empty stage is skipped, and an edit with every stage empty returns the image to the bit.
* Nothing is clipped before a stage that can use what lies beyond: values past white are kept until
  Tone has used them. Float images are clipped only where a curve on samples is in use.
* Curves are tables of 16385 samples with linear interpolation, so 16-bit values stay apart.
* The Oklab stages work on planes for a chunk of rows at a time. Operations that look at neighbours
  would need a margin of rows there. Hue is left alone; grading belongs to a tool of its own.
* Gray images take exposure, tone and the curves and stay one channel; the rest is disabled.
* The panel sets exposure with tone, though it is computed with white balance: the graph shows both
  as one curve, and a gray picture then has the whole white balance section unavailable.

## White balance

For rendered pictures, whose original light cannot be recovered. The controls say what white the
picture is taken as having and correct that to neutral (`core/color/white_balance.h`).

* **Temperature,** 2000 to 15000 K, as raw editors read: 6500 changes nothing, lower makes the
  picture bluer, higher warmer. The slider is even in mireds (a million over kelvins), as the eye
  sees about the same change for each. **Tint,** -100 to 100: positive is more magenta, which
  corrects green light.
* Their tracks show what each place makes of a light gray (`white_balance_ramps`), so the way
  each turns the picture is seen before it is moved: temperature at tint 0 and tint at 6500 K, in
  sRGB. Blue covers four fifths of the temperature track on the mired scale. Below 6500 K
  the track halves Oklab chroma at the same hue and lightness to keep blue from dominating
  the panel. This affects only the track.
* Together they name one white point: on the Planckian locus by Krystek's approximation, and
  perpendicular to it in CIE 1960 uv, 100 being 0.02. It is placed relative to the picture's own
  white, so that 6500 K and tint 0 are exactly the identity.
* The correction scales the picture's own R, G and B in linear light, as raw converters do. Bradford
  adaptation models the eye better for small changes, but far from 6500 K it sent ordinary colours to
  negative channels. Gains are normalised so that a neutral keeps its luminance. The smallest channel
  of a white counts as at least 2 % of its largest.
* The RGB to XYZ matrix comes from a matrix-shaper profile, else from sRGB. ICC keeps colorants at
  D50; they are referred back to D65 by the profile's `chad`, or Bradford's matrix.
* Colours pushed out of an integer image's range are moved towards the gray of their own luminance
  until they fit, or clipped if fitting is off.
* **Pick Gray** averages a patch of 1, 5, 11 or 21 pixels, or a dragged rectangle, in linear light,
  from the picture as it entered Adjust, so the same place always gives the same values. Patches
  mostly transparent, nearly black or clipped are refused with the reason. It stays on after a pick,
  until its button or Esc.

## Exposure and tone

* **Exposure,** -3 to 3 EV, multiplies linear light by 2 to that power, folded into the matrix of
  white balance, so it costs nothing more.
* **Whites, Highlights, Midtones, Shadows,** -2 to 2 EV, are gains for zones measured in stops below
  white. Whites rises about white; the others are bells about -1.25, -2.5 and -5 EV. They overlap: a
  zone that moves 2 EV while its neighbours stay needs about 1.3 EV of width, or the curve turns back.
  Narrower zones would need smaller ranges. Together they are held rising.
* **Blacks** sets the black point, up to 2 % of white, or lifts the darkest tones along a toe.
* **Contrast** is an S-curve about middle gray from -10 EV to white, two halves of logistic curves,
  as powers were flat or vertical at white.
* All of it is one table of gains by log2 of the pixel's tone (`ToneGains`), from -16 to 8 EV. R, G and
  B are scaled together, keeping hue.
* **The shoulder** (`shoulder.h`) brings what exposure and tone raise past white back under it. Cut
  off, half a sky went white at +1 EV, and orange around the sun went to light pink, as fitting by
  chroma keeps hue and lightness. Above 0.5 in linear light each channel is pressed by itself, so
  that the brightest tone the edit can make ends at white; orange then goes to white by way of gold,
  as on film. 15 % of the luminance is mixed into the channels before and taken out after, the idea
  of AgX, which keeps strong colours from ending at pure yellow and cyan. Compared on a sunset with
  clipping per channel, with half the hue kept in Oklab, which looked nearly the same for more work,
  and with 35 % mixed in, which was paler. Nothing raised past white, nothing changed: a full AgX or
  ACES transform was not taken, as it changes the contrast of the whole picture, which a JPEG
  already has from its camera. It costs some strength of Exposure and Whites in the lights. White
  balance alone does not start it. Float pictures keep what lies past white, so they take none.
  What still leaves the range is fitted by chroma.
* **Open: what a pixel's tone is read from.** It is the brightest channel now. Luminance takes a
  saturated blue for a shadow, so lifting shadows pushes it out of range and bleaches it; the
  brightest channel never does, but treats saturated colours as lighter than they look. `ToneNorm`
  keeps luminance as the other choice, to be settled on photos of a blue sky and yellow flowers.
* **The graph** (`ToneGraphView`) shows exposure, tone and the shoulder as one curve on axes in stops,
  flat along the top where it clips, over the tones before (an area) and after (an outline). Tones are counted again
  only when the picture, its white balance or the norm changes, and then moved along the curve, so it
  follows a slider at once. Each 8- or 16-bit value is spread over the tones it stands for, as whole
  counts drew a comb in the shadows. While a zone's slider is pointed at or held, the graph shades
  how much of it acts on each tone. Under it lie two strips that touch, the gray in over the gray out,
  so each column is one row of a lookup table and no change looks like one gradient; then the input's
  numbers in EV. The output's grid has no numbers, as they crowded the curve.

## Local tone and Clarity

The two parts of the edit that read a pixel's surroundings (`core/color/local_tone.h`). Both read
one base: an edge-keeping guided filter (He, Sun and Tang, 2010) of luminance before the edit, in
the domain ln(1 + 100 Y) / ln 101, a logarithm that runs straight below about 6.6 stops under
white, so noise in deep shadows is not stretched. The base is computed on a grid of at most 1536
pixels a side, with a radius of 1/40 of the long edge and edges kept from about 0.7 stops, and read
back for each pixel's own luminance, so its edges stay where the picture has them (`guided_filter.h`).
These settings are not shown.

* **Local,** 0 to 100 %, makes the zones and Contrast read the base's tone rather than the pixel's,
  scaled by the pixel's own white balance and exposure: a lifted shadow is lifted as a whole and
  keeps its texture, which the global curve flattens. Blacks still read the pixel, so the black
  point stays where it is set. Tone is split for this into two tables whose product is the one
  used alone, and on a flat area Local gives what the global curve gives. Alone, with no zone
  moved, it changes nothing.
* **Clarity,** -100 to 100, multiplies the detail, the pixel's log against the base, by 2 to its
  value: 100 doubles the stops of detail, -100 takes them away. It acts most at middle gray after
  exposure, a bell 2 stops wide, so blacks and whites keep their place; detail under 0.02 stops,
  mostly grain, is shrunk rather than raised; no pixel moves more than 2 stops. An edge of 5 stops
  moves by at most a quarter of a stop beside it, from the filter's averaging, where an unsharp
  mask of the same radius would leave a halo.
* **Local is dropped** (December 2026): what it did was hardly to be seen, as it changes only where the
  zones read their tone, which shows only with a zone moved far. It is not in the panel, its value stays
  0, and its code is to be removed. Clarity has a section of its own, Local contrast, where the Detail
  tab's controls will go.
* **The preview** makes the base on a worker from the smallest level that still fills its grid,
  once for a picture, the first time the edit reads it, and hands the shader its coefficients as a
  float texture. The shader reads them between the grid's places as Apply does, placed by the
  view's zoom and scroll, or by the level's texels with sharp resampling, and makes the same gains
  from the same tables of tone, split in two. Until the base arrives the preview leaves both out.
* In Apply the base is computed from the picture itself. On a 24 MP 8-bit picture Clarity adds
  about as much again as the edit without it; see performance-notes.md.

## Haze

The dark channel prior of He, Sun and Tang (2009), `core/color/haze.h`. In linear light a hazy
picture is I = J t + A (1 - t): the scene seen through haze of the airlight's colour A, of which a
share 1 - t is added with distance. The darkest channel of a patch of a clear scene is near black,
so what lifts it is haze. It is read on the same grid as the base of Local tone: the airlight is the
mean colour of the haziest 0.1 %, the dark channel of I / A over patches of 1/48 of the long edge
is smoothed by the guided filter along the picture's edges, and read back for each pixel through the
base of Local tone, held between 0 and 1. Read through the pixel's own luminance, or let past 0 in
deep shadow, it took lit leaves for hazier than their shadows and lifted foliage to a flat middle
green, as a photo of distant trees showed; the base has the big edges, as trees against the sky, and
no texture. J = (I - A) / t + A brings the scene back, first in the linear stage, on the light as
it came.

* **Haze,** -100 to 100: at 100 t = 1 - 0.95 d, as He leaves a little; below 0 t passes 1 and haze
  is added. The prototype took 0.9 with t down to 0.25, which stretched the haziest places four
  times and darkened sky and distance hard.
* **Haze limit,** 1.2 to 2.5 times, 2 at first: the most the haziest places are stretched, t held to
  at least its inverse. It is what keeps the effect from being too strong. The range is
  where it does something: at 1.2 it holds back haze over 18 % thick, at 2.5 only over 63 %, which a
  photo of distant hills had nowhere. Thicker haze leaves too little of the scene to bring back.
* **Spare sky,** 0 to 100 %, 50 at first: a blue sky has no dark channel either and is taken for
  thick haze. Colours near the airlight's, by a bell 0.4 wide in linear light, keep more of their
  haze, raised towards t = 1 after the limit.
* **The brightness is kept:** taking haze away darkens the picture, so the result is multiplied by
  the gain that keeps the mean log luminance of 4096 samples of the grid where it was. Haze then
  changes contrast and colour rather than exposure. The preview takes the same gain from the same
  samples.
* Haze is a slider of Local contrast, under Clarity, until the Detail tab. Its map rides in
  the base's texture, below the base; alpha stays 1, as an upload premultiplied a float texture by it.

## Black and White

Edit > Black and White (Shift+A) is a panel of its own over the same edit, with a mix of colours to
gray in it (`core/color/gray_mix.h`). A panel apart, as a gray picture has no use for white balance,
saturation or colour tables, and colours to gray would be one section too many in Adjust.

* **Neutral is Grayscale > Perceptual Lightness:** the gray is the cube of Oklab's L. The one-click
  commands stay for a gray without questions, Luma as JPEG has it among them.
* **Eight colours,** red, orange, yellow, green, cyan, blue, violet and magenta, each up to 3 EV up or
  down, at their hues in Oklab. A hue between two takes both, by shares along a cosine that make 1
  together, so a sky of many blues shows no line where one slider ends.
* **Grays hold still.** The gain fades with chroma *over lightness*, from 0.12 down to 0.01: by chroma
  alone, a dark blue would count as gray and the same sky would be filtered in the light and not in
  the shadow. 0.05 is added to the lightness, or the colour noise of near-black would count as colour.
* **Filters** (yellow, orange, red, green, blue) are only starting values of the eight, chosen for
  what the glass is used for, not computed from its transmission. No filter dims the whole picture,
  as grays hold still.
* **Haze comes before the mix,** as it is known by the darkest channel of the colours; in gray there
  is only brightness, and a white wall counts as haze. Its slider stands after Clarity all the same, as in
  Adjust Colours: one looks for it among its like, not at its place in the order of the steps. It goes
  on, off and back with that section, and a gray picture has it disabled.
* **Clarity reads the mixed gray,** its base too. By the picture's own luminance, sky and leaves can be
  equal where a red filter sets them 2 EV apart, and the edge the filter makes was then taken for
  detail and exaggerated, or lost.
* **The base while a colour is dragged:** the preview makes it again on a worker, one at a time and
  always for the latest mix. Until it arrives the shader keeps the old base and measures detail by
  the mix *that base was made with*, so the two always agree, while the gray shown follows the hand.
  The haze's maps do not depend on the mix and are kept.
* **Area contrast,** -100 to 100, raises the difference of whole areas, hills from fog or clouds from sky,
  and leaves texture. It is the base of Clarity against that base filtered again over 1/6 of the long
  edge; at 100 twice the difference is added, below 0 it is only taken away, or areas would turn over.
  Its bell is 3.5 stops wide, as skies lie far from middle gray.
  It bends towards white as Dark areas does, but by the tone of the area, or of a pixel over half a stop above
  it: by each pixel's own, texture in light areas lost a third of its depth. A bright sky over houses went all
  white without a bend, and a fade by the room under white, tried before, burnt out 6 % of a street, now 3 %. A
  smoother map with surroundings of a like tone glowed less beside a house, but put a dark halo around small
  things on a roof and lost the road against the pavement. Areas of a photo are a stop or two
  apart, so only more than 2 stops counts as an edge. With 0.35 stops, tried first, faint hills gained but
  real ones by a sixth, which was hardly seen. A plain guided filter then glows by a stop beside an
  edge of 4 stops, so the lines of its windows are averaged by how well they fit
  (`fittedCoefficients`). Measured on made-up pictures, with the difference added once:

  | Filter | Hills of ±0.3 EV | ±1.2 EV | Glow at a 4 EV edge |
  | --- | --- | --- | --- |
  | guided, edges from 0.35 stops | 1.68 × | 1.16 × | 0.09 EV |
  | guided, from 2 stops | 1.87 × | 1.76 × | 1.01 EV |
  | by fit, from 2 stops | 1.87 × | 1.76 × | 0.15 EV |
  | blur | 1.75 × | 1.75 × | 1.54 EV |

  The edit can hold it for colour pictures too; only this panel shows it so far.
* **Dark areas** and **Light areas,** -100 to 100, make areas darker than the middle, and lighter ones, darker
  or lighter as a whole: a street lifted under its sky, or a pale sky darkened until its clouds show. One
  curve for the whole picture cannot do it, as Shadows and Highlights show: a gray is to move differently in the
  sky and on a white car in the shade.
  M is how light the surroundings are, as shown, from a base of its own: over 1/9 of the long edge, edges
  from 2.5 stops, its windows averaged by how well they fit, so that roofs hardly glow. In linear light,
  ln(Y / (1 - Y)) moves: in dark tones that is an exposure, and it bends towards white. Black and white hold
  still, nothing is cut off and tones keep their order. Dark areas moves it by 3 in black surroundings, 4.3
  stops, and fades out at M = 0.56; Light areas by 1.7 in white ones, 2.5 stops, and fades out at 0.15, so that a
  sky darkened takes a little from the street too. Ending both at 0.56 left the street untouched, which looked
  cut out.
* **Dark areas adds texture as it lightens,** 0.65 of the pixel's distance from its surroundings on the same scale.
  Lifted evenly, an area brightens faster than it gains contrast and looks flat. Darkening adds none.
* **Light areas gives texture back as it lightens:** the bend towards white left a third of the depth of faint texture
  on snow at level 220, at 100. A pixel's distance from its surroundings grows by what the bend takes there, at most
  3 times, so texture is kept, not added. It fades past a distance of 1 on that scale, so a tree on
  snow is not darkened.
* **Tried and left out:** polynomials of the pixel and its surroundings, which need many numbers that say nothing about
  why; a plain exposure, which cuts off whites; and M in linear light or in stops, which put the middle of what is
  seen in the wrong place.
* **On Picture:** a press takes the mean colour of a spot of 9 points and dragging it up or down moves
  that hue, a stop for 100 points, by the two sliders it lies between. It is a mode with a button, as
  Pick Gray is, because a drag otherwise moves the picture. A gray spot says that no filter moves it.

## Saturation and vibrance

* Both act on Oklab chroma, which assumes sRGB. Saturation is an even gain.
* **Vibrance** raised lets chroma grow in proportion to its room, the distance to the most chroma
  sRGB has at that lightness and hue, so dull colours gain most and nothing leaves the range.
  Lowered, strong colours lose most, at most half.
* **Protect skin tones,** on by default, has vibrance act at a third on skin. The weight looks at hue
  and chroma only, never lightness, so that dark skin is spared as light skin is (Xiao et al., Skin
  Research and Technology 2017): full at Oklab hue 50 degrees and none 30 away; full to chroma 0.12
  and none from 0.2. It is a box because it also holds back wood, brick and autumn leaves.
* Colours pushed out of range have their chroma reduced at the same lightness and hue until they fit.
  This is always on. Clipping channels was a choice, "Fit strong colours by chroma" off, and was taken
  out: it turns hues and flattens strong colours. Brown autumn trees at +1 EV and 200 % saturation
  came out red when clipped, as their blue, already near none, was cut off at 0, and golden, the
  hue they had, when fitted. With the shoulder the choice hardly showed but in strong saturation, so it only
  asked a question with one good answer. The price: where a colour is already at the edge of the
  range, Saturation does little more.

## Colour tables

* `.cube` files with 3D tables of 2 to 129 points a side, or 1D ones, applied to the samples as stored
  with tetrahedral interpolation, which keeps grays gray when the table does.
* Strength mixes the result with the colour before it, as looks are often made strong.
* Tables come by name from a folder set in Settings, Viewing, with its subfolders, in a searched list;
  the wheel steps through them to compare. "Load .cube..." takes one from elsewhere, and the first
  sets the folder while none is set.

## Preview

* While adjusting, a shader (`assets/shaders/color_preview.frag`) runs the same stages from one
  half-float lookup image (`color_lut`): 4096 samples for tone, 256 for the curves. Clarity and Local
  read a second texture, the base's coefficients (above). Apply computes on
  the CPU at full precision, and the preview stays until the result replaces it.
* The edit works in the picture's own RGB, as Apply does. The tiles are converted for the screen, so
  the shader takes them back by a matrix first and converts the result after. Working in the
  screen's RGB fitted colours to the screen's range: a green of Display P3 turned bluish in the
  preview alone.
* Tiles are in linear light and unclipped, for deep pictures always and for 8-bit ones while Adjust is
  open, so lowering Exposure brings back what lies past the screen's white or its colours. Tiles
  clipped for the screen first, which is what `IV_LINEAR_PREVIEW=0` gives, turn it into even gray. The
  clipped path stays for pictures whose profile is made of tables, which clips by itself.
* It runs on every backend of Qt's RHI (Direct3D, Vulkan, Metal, OpenGL). With OpenGL it needs 3.3 or
  ES 3.0, as it reads the lookup image with `texelFetch`. The software renderer has no shaders and
  shows no preview; Apply still works.

## Known limitations

* Every stage decodes with the sRGB curve, so with another, such as Adobe RGB's, the preview is a
  level or two off.
* For images with more than 8 bits under auto contrast the preview is approximate: it works on the
  stretched values, and the range is worked out again after applying.
* Fitting by chroma keeps lightness, so a saturated blue that is lifted can turn almost gray. The known
  remedy, Ottosson's projection towards L 0.5 or the cusp, is a change to `intoGamut` and its copy in
  the shader. The cut is hard, so extreme gradients show a crease where it starts.
* Film-look tables made for camera log footage look too bright and contrasty on ordinary photos.
* The chosen table is cleared each time the tool opens.
