# Adjustments with a Detail tab

Design proposal. Today [Adjust Colours](adjust-colours.md) is one tool and one edit.
Keep that workflow as the tool grows. Rename the command to **Edit > Adjustments**,
keep **A**, and open on **Colour**. Keep “Adjust Colours” as a search alias in
the command palette. Someone correcting exposure reaches the same controls in
the same number of steps.

## One panel, two tabs

| Tab | Sections, top to bottom |
| --- | --- |
| **Colour** | White balance, Exposure and tone, Colour, Colour table |
| **Detail** | Sharpen, Local contrast, Haze |

Reuse the body of `AdjustPanel.qml` as the first tab. Keep its sections together,
including Pick gray, the tone graph, the table chooser and the remembered folds.
The surrounding `ToolPanel` owns the title, tabs, Original comparison, Cancel and
Apply. Keep each tab's scroll position. Leave Pick gray mode on switching out of
Colour so a click on the picture can once again start a pan.

* One draft and one preview span both tabs. Mark a tab when any enabled section
  changes the picture. Keep the existing section switches and reset arrows so one
  effect can be compared in the context of all the others.
* Reset affects the open tab. Resetting Colour leaves the Detail preview active.
* Original shows the picture on entering the tool. Apply commits both tabs as one
  undo step. Cancel discards both. With every section neutral, skip the edit.
* Detail offers a quick way to inspect the picture at 100% and return to the
  previous view. Switching tabs by itself keeps the zoom and position.

## Reading order and processing order

The [panel rule](tools.md#sections-of-a-panel-toolsection) currently puts every
section in processing order. Grouping by task makes exposure easy to find and
keeps the existing panel together. Tabs choose which controls to show. The order
in which the user visits them has no effect on the pixels.

For example, lift the shadows, switch to Detail and raise Clarity. Back on Colour,
lower exposure. The midtone emphasis follows the newly exposed picture as the
slider moves. The expensive filters keep their results.

The tone graph counts the picture entering Adjustments, using the existing
white balance and tone norm for the measurement. It illustrates the tone
controls. Changing Detail leaves those counts alone, even when the preview
changes visibly.

## Two stages, two paths

Adjustments split into two stages by cost, not by tab.

* **Restore** looks at the neighbours of each pixel: Sharpen, the bands of
  Clarity and Local tone, the transmission of Haze, and any later filter of this
  kind. It is expensive. It runs on the CPU in 32-bit floats as cancellable jobs,
  once per input and per setting it reads, and keeps its results.
* **Look** changes each pixel alone: Haze by its cached transmission, white
  balance, exposure, tone, the gain of the bands, gamut, curves, colour and the
  table. It is a chain of formulas with a few textures, so moving a slider only
  changes a uniform.

A new expensive filter adds a cache to Restore and leaves Look alone. That
keeps the sliders of Look real time however much Restore grows.

Keep two paths for Look. The preview runs it as a shader on the GPU, so a
slider redraws in milliseconds and zoom and pan reuse the tiles. Apply runs the
same steps in C++ on 32-bit floats. A CPU preview would give one
implementation and exact agreement, but a 4K view would take tens of
milliseconds a frame on many threads. Tests compare the two paths instead.

```
 picture entering the edit
   │
   ├─► Restore (CPU, float32, cached)
   │     Sharpen ─────────────► source
   │     bands (guided base) ─► band texture
   │     dark channel, A ─────► transmission texture
   │
   └─► Look (GPU shader for preview, C++ for Apply)
         source ─► Haze ─► white balance ─► exposure, tone
                ─► band gain, weighted by toned luminance
                ─► gamut, curves, colour, table ─► display
```

## Two inputs to the colour preview

Start with the picture as earlier document edits left it. Prepare two independent
inputs before display conversion, both in the coordinates of that picture.

* **Source.** Sharpen linear luminance with Richardson–Lucy, blend by local
  contrast and Amount, and carry the gain back to RGB. With Sharpen off, use the
  original pixels.
* **Bands.** Measure local contrast on the original input to the edit. Texture
  takes the fine residual from a self-guided filter on log luminance. For Clarity,
  smooth away fine grain first, then subtract a wider guided base. Keep the
  signed differences in stops in a second texture aligned with the source.
  Structure could add a wider band later.

Using the original for both branches lets Clarity cover the whole picture while
only visible tiles are sharpened. Changing Sharpen cannot change the measured
bands. Test strong Texture together with Sharpen for excessive fine contrast.

In the per-pixel pass, apply white balance, exposure and tone to the source.
Use the resulting luminance to weight Clarity towards midtones. Multiply linear
RGB by the gain from the weighted bands before gamut fitting, clipping, curves
and the remaining colour controls. A shadow lifted into the midtones now gets
the midtone weight. The CPU and shader must also apply the gain when every
Colour control is neutral.

Exposure adds a constant to positive log luminance away from the black floor,
so it cancels in a difference from a shift-preserving base. White balance can
change contrast substantially across coloured edges. Fixing the bands before
white balance is a deliberate choice. Check saturated edges under large changes
of temperature. The [Local tone proposal](plans.md#adjust-colours) could reuse
the guided base if its input, scale and edge sensitivity agree. Keep the base
separately when needed since a band alone does not give the local brightness.

Keep `ColorEdit` per-pixel. The combined edit supplies the precomputed band
samples at the gain step. With Detail inactive, take today's colour path and
allocate no extra image buffers. Output sharpening belongs with Resize, after
resampling, since its radius is in output pixels.

## From image RGB to preview RGB

Detail works in the picture's own linear RGB. Apply stays in image space.
For preview, a worker converts the source branch once, after sharpening and
before resampling. Follow the [display rules](images.md#colour-management)
and `ImageView`'s `previewSpace()` choice. Use screen primaries when a display
transform is active and the picture's primaries when conversion is bypassed.
The bands are scalar gains and need no profile conversion. A change of display
target invalidates the converted source, leaving the bands and restoration valid.

* Carry linear preview RGB in half floats or wider. Preserve values past white
  through the worker conversion, texture upload, resampling, exposure and tone.
  The existing wide tile passes through bounded 16-bit integers before conversion
  to half floats. Prepare the new texture directly from floating-point values.
* Give the linear path an explicit input mode. Skip the horizontal resampler's
  clamped decode and the vertical pass's clamp and encoding. Feed linear values
  directly to the colour shader, bypassing its initial clamp and decode. Encode
  once at the transition to the existing encoded controls, even with neutral
  settings. Match the preview transfer curve on input and output. Today's sRGB
  approximation for other display curves also limits preview accuracy here.
* Keep ICC processing on the worker. Check extended range with matrix profiles.
  A lookup-table profile may clip during conversion. In that case the preview
  can lose highlight detail recoverable on Apply. Verify neutral colours with
  both profile types before enabling this path. Until then pictures with a
  lookup-table profile keep today's path.
* For deep pictures under automatic contrast, reuse the display range measured
  on the picture entering the tool for all previews and Original. Recomputing
  percentiles on sharpened pixels could shift the brightness of the whole view.
  Keep the existing bypass for stretched floats. After Apply the resulting
  document gets the usual display range calculation.

## Zoom and processing blocks

* **At 100% and above**, sharpen the visible full-resolution area in one block
  or a few large blocks bounded by the working memory budget. Include all pixels
  needed by resampling. For a truncated blur of half-width h and N iterations,
  add 2Nh pixels per side for the two convolutions per iteration, plus any
  dependent filter support. At h = 6 and N = 10 a single 256 × 256 tile would
  need a 496 × 496 input, 3.75 times its area. Share that margin across tiles,
  trim it after processing and cut display tiles from the interior. Use Apply's
  boundary rule at the picture edges. Compute Texture independently at full
  resolution with its own margin.
* **Below 100%**, show a reduced preview. For the first version omit Sharpen
  and fine Texture when using reduced source levels. When either is active,
  say “View at 100% to preview Sharpen and Texture” and offer the zoom action.
  Keep Clarity visible at fit. Apply always computes the full-resolution edit.
* **Clarity at every zoom** uses one whole-picture grid. Store the radius as a
  fraction of the long edge of the picture entering the edit so a batch scales
  with image size. Resolve it in source pixels before choosing the grid. Try
  1/40 of the long edge as a starting point. Choose the grid spacing from
  the source dimensions and filter radius, use full size for small radii and
  anchor the grid at the image origin. Preview and Apply use the same reduction,
  radius rounding and interpolation. Sample the resulting band in picture
  coordinates so panning cannot move it.
* **Alpha and gray.** Compute luminance from straight colour, weight neighbourhood
  samples by alpha and normalize by valid coverage. Ignore hidden RGB, guard
  empty windows and preserve alpha. Premultiply for display. Run Detail directly
  on the single channel of a gray picture.

## Keeping the sliders interactive

At a fixed viewport with the needed inputs cached, the following work suffices.

| Change | Work |
| --- | --- |
| Colour controls | Update uniforms or lookup data and redraw |
| Texture or Clarity amount | Update a shader uniform and redraw |
| Local contrast radius | Rebuild only the affected band and its dependencies |
| Sharpen amount or threshold | Reblend the cached restoration and refresh the source |
| Sharpen radius | Recompute the restoration and blend, reusing the bands |

Build bands on first use. Key each cache by the input revision and only the
settings it reads, plus region and resolution for tiles. Keep visible textures
ahead of intermediate planes when evicting. Release caches on closing the tool.

Run CPU filters as cancellable work queue jobs. Keep showing the last complete
inputs while replacements are pending. Accept a result only for the current
input and branch settings, then draw with the latest slider values. Switching
tabs does no processing. Apply uses the current draft even during a pending job.
On the software renderer keep the existing Apply-only behaviour and make the
lack of live preview clear.

## Haze

Haze is a different kind of local contrast. It follows distance, not structure.
Use the scattering model in linear light, `I = J·t + A·(1 − t)`: scene J, airlight
colour A, transmission t falling with distance. Recover `J = (I − A) / max(t, t0) + A`.
Offer **Amount** (ω, how much of the haze to remove) and keep t0 internal.

* Estimate t from the dark channel (He, Sun and Tang, 2009): the minimum over a
  patch and over R, G and B, divided by A. Take A as the mean colour of the
  haziest 0.1 % of that channel. Work on a reduced grid, as for Clarity, and
  refine t with a guided filter guided by luminance. Store the patch and grid as
  fractions of the long edge, like the Clarity radius.
* Measure A and t once on the input to the edit and keep them with the edit.
  Then Amount only changes a uniform, and Apply and replay agree with the
  preview.
* Apply the haze step first, on linear RGB before white balance and exposure.
  The model holds for the light as it was. Clarity's bands are then measured on
  the dehazed picture, which costs a rebuild of the bands when Amount changes.
  The alternative, measuring both on the original, keeps the bands cached but
  lets Clarity re-boost the far, low-contrast parts unevenly. Decide by trying
  both on landscapes.
* The prior mistakes bright surfaces for haze. On a test landscape (sunlit dry
  meadow in front, forest and fields to 10 km, mountains behind) t was 0.91 on
  the near meadow, 0.93 on dark forest 10 km away and 0.74 on the mountains.
  The result acts mostly as a global darkening with more contrast and
  saturation, and only partly by distance. Keep the default Amount low, show the
  t map on demand as a check, and consider a cue that follows haze better: its
  blue shift and loss of saturation, measured as the colour distance to A.
* A t0 of 0.1 multiplies noise in the far parts up to ten times. Keep about 0.25
  until noise is part of the model.
* Haze removal restores contrast lost to scattered light, not resolution lost to
  turbulence. Distant lines get darker, not thinner.

## Tried on a raw file

A Python prototype of Clarity and Haze ran on a 5776 × 4336 landscape, developed
to linear sRGB without any other adjustment.

* Clarity as drafted works: log2 luminance, a self-guided base at 1/40 of the long
  edge (144 px), computed on a grid reduced four times and interpolated, an edge
  strength of 0.7 stops (eps 0.49 stops²), and a midtone weight of σ 2 stops
  around 18 % grey. The band spanned ±0.65 stops (1st to 99th percentile). Amount
  0.5 gave gains of 0.83 to 1.24 and looked natural. 1.0 gave 0.69 to 1.53 and the
  familiar overdone look. No halos appeared at tree and sky edges.
* The pre-smoothing before the band matters. Without it the band holds sensor
  grain, and Clarity turns into sharpening of noise. A self-guided filter of radius
  2 px and eps 0.15² stops² removed it.
* Gains multiply RGB, so hue stays. Perceived saturation still drops slightly where
  Clarity brightens foliage. Check this against a saturation compensation before
  adding one.
* Full-resolution CPU time in NumPy was under a minute per filter. That says
  little about C++, but it confirms that the reduced grid is needed for
  interactive radii.

## Build order

1. Prove the linear half-float preview path in isolation, with today's controls.
   Compare the same neutral picture through both paths before adding any UI.
   The worker makes linear, unclipped tiles in the preview space straight from
   floats. The colour shader and the first resampling pass take an input mode
   that skips their clamp and decode; the colour shader encodes only around
   the curves and the table, and at its output when no resampling follows. The
   tile cache is keyed by the mode. Pictures of more than 8 bits are linear
   from the start: they have half-float tiles anyway, and the linear ones cost
   no more. 8-bit pictures, whose tiles linear ones would double, get them only
   while Adjust is open. They are made in the background while the encoded
   tiles stay, and take over in one frame once they cover the view, so the
   picture does not flash as it would if the old tiles were drawn in the new
   mode. Clarity raises light past white inside the shader, so 8-bit pictures
   need no linear input for it. A setting for tests switches the path; no
   control is added. Check that values past white
   survive, that lowering exposure brings back highlights only on the linear
   path, and how long a tile and a frame take on each path. Done, and on by
   default; `IV_LINEAR_PREVIEW=0` turns it off to compare.
2. Add Clarity and [Local tone](plans.md#adjust-colours) together. Both read the
   same guided base of log luminance on a reduced grid, and both end Adjust's rule
   that each pixel is changed alone. Until Sharpen exists, show them as sections of
   the current panel, Local contrast after Exposure and tone, with no tabs. Done:
   Clarity is one amount, and Local one slider that makes the zones and Contrast
   read the base, Blacks staying with the pixel (adjust-colours.md). The filter
   needs no QRhi compute: on the grid it takes tens of milliseconds on the CPU, once
   a picture (performance-notes.md).
3. Add Haze, with its t map as a view, once the band cache has settled. Done
   without the view: Haze, Haze limit and Spare sky, on the grid of the base,
   with the brightness kept (adjust-colours.md).
4. Introduce the tabs with manual Sharpen, off by default, and move Local contrast
   and Haze to Detail. Offer Amount, Radius and Threshold. Keep the iteration limit
   internal and fixed across blocks. Each iteration uses two separable Gaussian
   blurs, a guarded division and a multiplication. Start with a CPU reference in
   `iv_core`. Add Texture, the fine band, with it, since both need 100 %.
5. Try Auto separately. Ship it only if the estimates prove reliable.

## How much can Sharpen estimate?

Offer **Auto** as a suggestion that fills in visible,
editable values. Keep **Amount** as the user's choice of how much of the result
to blend in. Put **Radius** and **Threshold** in the section with it.

The viewer receives developed pixels. The green sensor samples used by a raw
converter to estimate blur are already gone. Treat a Gaussian blur as a working
model and test the following estimates on the decoded picture.

* **Radius** is the Gaussian standard deviation in source pixels. Sample several
  isolated, high-contrast edges at full resolution. Fit a blurred step across each
  edge, rejecting clipped profiles, overshoot and poor fits. Look for agreement
  among the sharper edges. Broad edges alone could be out of focus. If support is
  weak, leave the radius alone and say that Auto could not estimate it.
* **Threshold** controls a smooth local contrast mask. Measure the same contrast
  statistic in several nearly flat, unclipped patches and place the threshold
  above most of their variation. Protect clipped highlights and near-black
  pixels. Keep the manual threshold if there are too few usable patches.

Measure once on the input to the edit, independently of zoom, viewport and
display conversion. Store the resolved values with the edit so Apply and replay
agree with the preview. A manual change lasts until the next explicit Auto.

## Checks

Force the linear path with neutral controls and compare with today's preview at
fit, 100% and above, including the direct and resampled paths. Check sRGB,
wide-gamut input, a non-sRGB display, a lookup-table profile and deep pictures
with automatic contrast. Compare before dithering and investigate any visible
colour shift. Exercise both paths with the same non-neutral exposure as well.

Compare block previews at 100% against full-frame processing across seams.
Check the Clarity band at the same picture coordinates at fit and at 100%.
Lower exposure on a sharpened bright edge to reveal any prematurely clipped
values. Include gray images and transparent borders with different hidden RGB.

Measure frame times while dragging exposure with Detail off and again with
Sharpen and Clarity active and cached. Count deconvolutions, guided filter
passes and source or band uploads during the second drag. All three counts should be zero
at a fixed viewport. Repeat for Clarity amount. Also change exposure during a pending Sharpen job and
check that the completed preview keeps the latest exposure.

Before adopting Auto, try synthetic edges with known blur, already sharpened
edges, flat fields, grain, JPEG blocks and clipped highlights. Check the estimated
radius where it is measurable and the fallback elsewhere. Check for halos and
colour shifts. Verify that changing tab order, zoom or preview region gives the
same applied pixels, and that colour-only edits still match the current tool.


## Papers

* W. H. Richardson (1972), [Bayesian-Based Iterative Method of Image Restoration](https://doi.org/10.1364/JOSA.62.000055).
* L. B. Lucy (1974), [An iterative technique for the rectification of observed distributions](https://adsabs.harvard.edu/pdf/1974AJ.....79..745L).
* K. He, J. Sun and X. Tang (2010), [Guided Image Filtering](https://doi.org/10.1007/978-3-642-15549-9_1).
* K. He, J. Sun and X. Tang (2009), [Single Image Haze Removal Using Dark Channel Prior](https://doi.org/10.1109/CVPR.2009.5206515).
* K. He and J. Sun (2015), [Fast Guided Filter](https://arxiv.org/abs/1505.00996).
