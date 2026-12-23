# Visual style

How the program looks, as built. Colours and shared sizes are in `src/kit/look/Theme.qml`, the
controls in `src/ui/controls` and `src/kit/controls`; where this file and they differ, they are right
and this file needs correcting.

## The idea

* **The picture is the brightest and most eye-catching thing on the screen.** Panels are dark,
  flat and neutral gray; the accent, green by default, is used sparingly.
* **Neutral around pictures.** Surfaces have no tint by default, as a tint that looked gray on one
  monitor was plainly green on another. The surround of the picture and the squares behind
  transparency are fixed grays whatever the palette, as a tint there shifts how colours look.
* **Calm until used.** Tool bar buttons are icons alone until the mouse is over them; what lies on
  the picture fades or stays away while nothing moves.

## Colours

* A page takes its colours from `Theme`. Hue, accent strength, surface tint and interface
  brightness determine the palette (`core/util/palette`).
* Interface brightness adds the same offset to the Oklab lightness of all surfaces, in
  thousandths from −20 to 60. Zero keeps the original palette. Enabled text, accents and
  the picture surround stay fixed. Disabled labels lighten with brighter surfaces so
  they remain readable on disabled buttons.
* Dark only. A light look would be a second set of lightnesses.

| For | Role |
| --- | --- |
| The window, tool bars | `window` |
| Lists, text fields, anything sunk | `base` |
| A dialog over the window | `raised` |
| Tool panels and the info panel | `panel` |
| A band or card | `surfaceTop` to `surfaceBottom` |
| Text; captions and secondary values; unavailable | `text`; `textMuted`; `textDisabled` |
| Focus, ticks, filled part of a slider | `accent` |
| Under the mouse | `hover`, a light layer over whatever is there |
| Warnings, dangers | `warning`, `danger`; `warningFill`, `dangerFill` for the filled icons of messages |

* Fixed on purpose, not following the palette: the surround and the surrounds to judge a picture
  against while editing, warnings and dangers, folders, annotation colours, graphs, and everything drawn on pictures, which has to show on photographs:
  light lines over a wider dark one (`toolLine`, `toolOutline`).
* Painted C++ items get colours from `Theme` through `OverlayStyle` or properties.
* `ThemePalette` gives every role of Qt's palette too. One left out would come from the system's
  theme: white menus over dark panels on a light desktop.

## Controls

Our own Qt Quick Controls style, `ImageViewerStyle`, on Qt's templates: the behaviour is Qt's, the
look ours. Controls it does not have come from Fusion in our palette. Pages write `Button` and the
like, so a control is restyled in one place. Nothing is copied from Qt's styles, for their licences.

* **States are layers on a base,** not a drawing per combination: lighter under the mouse, darker
  while pressed, dimmed when disabled, and a 2 px ring in the accent, outside the edge, for keyboard
  focus.
* **Buttons, by what pressing does:**
  * the default (`highlighted`: Apply, Save) is filled with the accent; one per dialog;
  * the ordinary one (Cancel, Reset) has a soft gradient, an edge and a light line inside the top;
  * the quiet one (`flat`) is text in the accent, for actions on the side.
* **Fields** (text, combo and spin boxes, the path bar) look alike: `base`, an edge in `mid`, the
  corners and height of a button.
* **Check boxes and radio buttons** show clearly when they are off: an edge on `base`; on, the box is
  filled with the accent and has a dark tick. Round marks are for one of a group, also in menus.
  The unchecked edge stays uniform so the top remains visible at small sizes. Only the inside
  gets a slight gradient, recessed when off and raised when on. Menu marks stay flat.
* **Sliders** have a 6 px groove with round ends, `base` in a `dark` edge, filled with the accent
  up to a light round handle. A slight gradient raises the handle. The accent rings it under the
  mouse and fills it while pressed. Colour sliders have the same handle over an 8 px ramp of the
  same shape, its edge outside the colours. Both tracks run from the first to the last place of
  the handle's centre, so that it reaches each end and the colour under it is its value.
* **Tool bar buttons** are flat: a light layer under the mouse, a stronger one pressed, and a tint
  and edge of the accent when on, so that on never looks like pressed. Groups are parted by a line
  in `mid`, the bar from the page by one in `dark`.
* **Menus** keep a column at the left for a mark or icon, so all words start at one place, and show
  shortcuts dimmed at the right. The menus have no icons.
* **Tips** wrap at about 60 characters.
* **Notices** (`Notice`), short messages over the picture, are a `bubble` with a 1 px frame and a
  filled icon in the colour of their kind: `accent` for information, `warning`, `danger`. The
  colour is in the frame and the icon, not the ground, so that a notice shows on any photograph
  without shouting. One at a time, gone after a time that grows with the text, which waits while
  the mouse is over it; a click dismisses it. Several of one sort are named in one notice, never
  stacked.
* **What does not apply is greyed, not hidden,** so that rows below stay put and it is seen what
  another choice would offer.

## Lists, panes and selection

* Lists stand on `ListFrame`: `base`, rounded, a thin quiet frame that turns to the accent at half
  strength while the list has the keys. So the frame says where keys act, and the selection
  what they act on. At full strength it was too bright around a large pane.
* `SelectionBackground` is the selection everywhere (rows, trees, thumbnails): a translucent fill of
  the accent with a thin edge, weaker without the keys but still easy to find. Thumbnails get less
  fill than rows, so that the picture dominates.
* The current image has a neutral frame of its own, apart from selection and focus.
* `PaneHeader` captions panes and sections alike: the words at the left, muted, brighter with
  focus, and the caret at the right. Sections of a tool's panel stand on a raised band.
* A 1 px line in `dark` separates the viewer's info or tool panel from the image, as on
  the tool bars. This keeps the boundary visible when the panel matches the image surround.
* Between panes is a gap of the window's colour, the same across as down, with a line only under
  the mouse.

## Sizes

In logical pixels, from `Theme`; a number that lays out one page alone stays in that page.

| What | Size |
| --- | --- |
| Height of buttons and fields (`controlHeight`) | 28, a multiple of 4 so that it is whole at 125 % |
| Corners (`controlRadius`) | 4 |
| A control's edge to its text (`controlPadding`) | 12 |
| Between panes (`paneGap`), content inside a frame (`paneInset`) | 8, 4 |
| A dialog's margin, round content and buttons alike (`dialogPadding`) | 16 |
| Tool panel: width, margin, between rows | 300, 12, 8 |
| Icons on the tool bar; small ones in panels | 24; 16 |

## Text

* Inter, embedded, at the size the system asks for; a panel's heading is a point larger
  (`titleSize`), hints and captions a point smaller (`smallSize`). No italics. What Inter lacks comes
  from the system's fonts.
* Tabular figures everywhere, so that numbers changing under the mouse keep still and line up.
  Numbers typed in have no group separators.
* A middle dot stands between facts in one line: the status bars, the lines under the preview,
  Compare's caption. Two spaces on each side, or one in the small lines of a narrow pane. Not a
  drawn line, as some of these lines wrap.
* Drawn by the platform's own rasteriser (`NativeTextRendering`), as Qt Quick's default is soft at
  these sizes and mixed sharp and soft text in one window. So text is never scaled by animation.
* British English: Colour, Anticlockwise.

## Icons

* One colour each. The SVGs draw in `currentColor`, which `ThemedIcon` replaces with the colour it is
  given: the text's on buttons, dimmed when disabled. So a light look would get dark icons from the
  same files.
* From Tabler Icons (MIT), outlined, on a 24 grid: a set drawn as one keeps size, weight and corners
  alike, which matters more than aligning each to pixels. Copied one by one into a folder per set
  with its licence. Our own drawings are for what no set has.
* Message boxes use filled icons at 32, where lines drawn for 24 would blur.
* An icon on the tool bar stands in place of the text, which with the shortcut becomes the tip and
  still names the button for accessibility.
