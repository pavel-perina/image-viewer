# What the tools share

Tools of the large view: crop, straighten, adjust, annotate and the probe. What each does is in
[editing.md](editing.md), [adjust-colours.md](adjust-colours.md) and [viewing.md](viewing.md).

## Drawn on the image: `ImageOverlay`

* The base owns the view, the mapping between image pixels and the item, panning (the right or
  middle button, or the left one with Space held) and telling a drag from a click. Its mouse and
  key handlers are final: a tool sees only a press, drag and release of the left button, and keys
  other than Space.
* Each tool keeps its own model in C++, in pixels of the image as shown, and paints it with
  `QPainter`. Drawing in QML over a C++ model would put the geometry in two places.
* A painted item redraws its whole layer on the CPU when the view moves, which is fast enough; if it
  stops being so, the base can change how it draws without the tools changing what they draw.
* The base draws the common look, a thin line over a wider dark one and round grips. Crop and the
  probe's frame are drawn on whole device pixels instead.
* Colours come from `Theme` through one `OverlayStyle` the page fills; colours only one tool has are
  properties of that tool. Exceptions, on purpose: the magnifying glass cursor, black and white
  like a system cursor, and the number on a numbered point, dark or light by the colour under it.

## Panels: `ToolPanel`

* The base holds the background, the heading, the rows and at the bottom Cancel, Apply and one more
  button on the left for a tool that names it, so far always Reset. Apply can be renamed (Crop) and
  disabled; the probe, which changes nothing, has no buttons.
* A derived panel is a list of its controls. Only items become rows, so `Settings`, `Binding` and the
  like may sit among them; a dialog the panel opens must not be an item there.
* The rows scroll when the window is too low, while the heading and buttons stay. It scrolls only
  then, so a drag on a panel that fits is never taken for scrolling. The bar sits in the right
  margin, so the rows are as wide either way; rows that narrowed for it made wrapped text switch
  between two widths each frame.
* The page says only whether a panel is `revealed` and whether to animate. The slide animates how far
  the panel is in, from 0 to 1, not its x, which would trail the edge while the window is resized.
* The info panel is not one of these: it is no tool and has no buttons. It slides the same way.

## Sections of a panel: `ToolSection`

Adjust Colours and Black and White use them, and share the section of exposure and tone
(`ToneSection`), whose zones fold away in Black and White.

* Sections are stacked in the order their stages run, so reading order is processing order. No tabs,
  which would hide it. A click on the caption folds one; which are folded is remembered.
* A box on the caption shows the state, also folded, so the column of boxes tells which sections
  change the picture:

  | Box | Section | Reset arrow |
  | --- | --- | --- |
  | ticked | changes the picture | enabled |
  | empty, greyed | at its defaults, nothing to leave out | disabled |
  | empty | switched off, its values kept and shown greyed | enabled |

* Switching off leaves the section out of the preview and of Apply. It is a way of comparing, so it
  is not remembered, and resetting a section turns it on again.
* A section that does not apply (white balance on a gray picture) keeps a caption that folds and says
  why, with its box and controls disabled.

## Rows with a slider: `SliderRow`

* Two lines: the name and a number box that steps and can be typed in; then the slider and an
  arrow that puts the value back, enabled while it differs.
* `SliderScale` spreads the values: evenly, evenly in their reciprocal (temperature, in mireds) or in
  their logarithm.
* Arrows take a step, Page Up and Down ten, Home and End go to the ends. Enter gives the keys back
  to the picture, and Enter then applies.

## One tool at a time

* The page has one `tool`, a name or empty, so two can never be on. `leaveTool()` ends whatever is at
  work without applying it.
* While a tool is open the others cannot be started: switching straight over would drop what was done
  in the first. The probe closes on its own key.
* The window has one shortcut each for Enter and Esc, and the page decides. `applyTool()` applies, and
  `enterApplies` says when Enter may: not in the probe, nor while a field has the keys. `stepBack()`
  takes one step back (stop picking on the picture, let go of a shape, give up the tool, end a comparison) and
  says whether there was one; only if not does the window leave full screen or the image.
* Comparing goes with Adjust and Black and White, which change the look, and with no other tool.
* The rule is in QML, as it is state of the page. If it grows conditions worth testing apart, it
  moves to C++.
