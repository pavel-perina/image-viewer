# Adjustments with a Detail tab

A proposal, not built: two tabs, Sharpen, Texture and Auto. What exists, Clarity and Haze among it, is in
[adjust-colours.md](adjust-colours.md).

## Two tabs, one tool

* **Colour** holds White balance, Exposure and tone, Colour and the Colour table, as now. **Detail** holds
  Sharpen, Local contrast (Clarity and Texture) and Haze.
* The command becomes **Edit > Adjustments**, still on **A** and opening on Colour. "Adjust Colours" stays
  as a search alias.
* Both tabs share one draft, one preview, Original, Cancel and Apply, and make one undo step. Reset acts on
  the open tab. A tab is marked when something in it changes the picture.
* Tabs group controls by task. The order of processing is fixed, whichever tab was used first.
* Leaving Colour ends Pick gray. Switching keeps the zoom, the position and each tab's scroll.

## Sharpen and Texture

* **Sharpen** undoes a slight blur: Richardson–Lucy on linear luminance, with the gain carried back to RGB.
  **Amount** blends it in, **Radius** is the blur's standard deviation in source pixels, and **Threshold**
  leaves out flat areas by local contrast. The number of iterations is fixed. Off by default.
* **Texture** raises or lowers the finest detail: what a small guided filter of log luminance leaves out.
* Both read the picture as it enters the tool, so neither changes what the other measures. Strong Texture
  with Sharpen has to be checked for too much fine contrast.
* Sharpening for output stays with Resize, as its radius is in the pixels of the result.

## Preview

* They look at a pixel's neighbours, so they run on the CPU as cancellable jobs and keep their results. The
  shader only applies them, and moving a colour slider computes nothing again. A new Amount only blends
  again; a new Radius computes Sharpen again and leaves Texture alone.
* They need 100 %. Below that the panel says so and offers to zoom; Apply always computes them in full.
* At 100 % the visible area is computed in one or a few large blocks. Richardson–Lucy needs a margin of 2Nh
  pixels a side for N iterations and a blur of half-width h, too much to repeat for every tile.
* Neighbours are weighted by alpha, so hidden colours do not leak in.

## Auto

Fills in visible values that can be changed, measured once on the picture entering the tool and stored
with the edit. To be shipped only if it proves reliable.

* **Radius:** a blurred step fitted across several isolated, sharp, unclipped edges. If they do not agree,
  it is left alone and Auto says so.
* **Threshold:** just above the variation in several nearly flat patches.

## Order and checks

1. The tabs, with Sharpen set by hand and Texture; Local contrast and Haze move to Detail.
2. Auto, tried separately.

Checks: blocks against the whole picture, across their seams; halos, grain, JPEG blocks and clipped lights;
gray pictures and transparent edges; that dragging Exposure computes no filter again; and Auto on edges
of known blur.

Papers: W. H. Richardson (1972), [Bayesian-Based Iterative Method of Image Restoration](https://doi.org/10.1364/JOSA.62.000055);
L. B. Lucy (1974), [An iterative technique for the rectification of observed distributions](https://adsabs.harvard.edu/pdf/1974AJ.....79..745L).
