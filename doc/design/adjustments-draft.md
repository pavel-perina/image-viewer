# Adjustments with a Detail tab

Design proposal, of which this file keeps only what is not built: the tabs, Sharpen, Texture and Auto.
The preview in linear light, Clarity and Haze are built and described in
[adjust-colours.md](adjust-colours.md). Adjust Colours is one tool and one edit.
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
  Clarity and Texture, the transmission of Haze, and any later filter of this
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
of temperature.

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

## Build order

1. Introduce the tabs with manual Sharpen, off by default, and move Local contrast
   and Haze to Detail. Offer Amount, Radius and Threshold. Keep the iteration limit
   internal and fixed across blocks. Each iteration uses two separable Gaussian
   blurs, a guarded division and a multiplication. Start with a CPU reference in
   `iv_core`. Add Texture, the fine band, with it, since both need 100 %.
2. Try Auto separately. Ship it only if the estimates prove reliable.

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
* K. He and J. Sun (2015), [Fast Guided Filter](https://arxiv.org/abs/1505.00996).
