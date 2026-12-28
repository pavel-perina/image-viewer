# Interface

How the shared parts of the interface behave. How they look is in [visual-style.md](visual-style.md), and
the panels of the tools in [tools.md](tools.md).

## The style module

* `ImageViewerStyle` (`src/ui/controls`) falls back to Fusion through the import
  `QtQuick.Controls.Fusion/auto`, and its own version is 6.0 for that: `auto` asks Fusion for the
  importing module's version, and Fusion has no 1.0. An import without a version is not taken as a
  fallback at all, and every control not redone then comes from Basic.
* No other style can be chosen. `QT_QUICK_CONTROLS_STYLE` did that once, to compare, but the others
  have larger controls, in which the panels overflow, and the packages carried 22 MB of them.
* `AppDialog` declares its `DialogButtonBox`, as the one Qt makes for `standardButtons` comes from
  Fusion whatever the style. A box laid out inside the content, as in Settings, sets its padding to
  0.
* `DecimalSpinBox` counts in hundredths, as Qt's SpinBox counts in whole numbers. It is not named
  DoubleSpinBox, which newer Qt has.
* A gallery of the controls in their states is part of the tests, and is saved as a picture with
  `IV_GALLERY_PNG`.

## Keys go to what has the focus

* A pane's frame shows where keys act, whatever is selected elsewhere. Delete acts on files only while
  the thumbnails have the keys; the folder tree handles its own and asks; fields keep it for text.
  Commands chosen in the menu act on their selection.

## Dialogs in the window, and menus

* Dialogs are drawn inside the window, which the system does not decorate, so `AppDialog` brings
  a frame, title bar and shadow. Messages share `MessageBox`: caption, text, an icon for info,
  question, warning or error, and buttons, with Enter, Esc and Ctrl+C as in standard message boxes.
  Enter pressing the default button comes from `AppDialog`, for any dialog that names one, as the
  options of Save As do. In Resize the keys start in the width: one Enter takes the number typed and
  resizes, as Undo is there for a slip, and at the picture's own size it only closes.
  The icon is Tabler's filled one, in the accent for info and questions and in the warning or
  danger fill for the others, the sign cut out of it: filled shapes stay clean at 32 pixels,
  where lines drawn for 24 would blur.
* Qt Quick menus neither show shortcuts nor grow with their items, so `AppMenuItem` shows the
  action's shortcut dimmed on the right, as `KeyNames` writes it for the system, and `AppMenu`
  takes the width of its widest item.

## Large dialogs are windows of their own

* The file chooser is a `DialogWindow`: a real window marked a dialog (`Qt.Dialog`), modal to
  the window it belongs to, which the system decorates, moves and resizes, and which may leave
  the main window or go to another screen. 
* Short questions (Replace the file?, the name of a folder, messages) stay in the window as an
  `AppDialog`: they need no room and should not wander off. Others move when they need resizing.
* It has the calls of an `AppDialog` (`open()`, `close()`, `opened`). Its size is kept in the
  settings by a name of its own (one for every file chooser), and fitted to the screen. It is
  placed over the middle of its window where the system allows; on Wayland the compositor places
  it.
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

## Settings

* Pages: Appearance, Thumbnails, Viewing, Behaviour. One draft in C++ serves them all: switching pages
  keeps edits, Apply saves a checkpoint, Cancel, Esc and closing return to it, and Reset touches its
  own page. Only Appearance previews before Apply, as a temporary palette in the whole program.
* One Settings window at a time; a second request activates it. A change saved elsewhere meanwhile
  merges into untouched fields.
* What is used while working stays where the work is and has no page: sorting and hidden folders while
  browsing, the histogram's options beside it. Sharp resampling and dithering are always on.
* **Thumbnails:** the image box is square, 160 by default, or 200, 240, 320, 400, as a square fits
  both orientations alike. The page previews the size with two cells drawn as the browser draws
  them. Thumbnails on disk are keyed by their longest edge, so changing the size or the palette
  clears nothing. Clearing the cache is confirmed and at once; Cancel cannot bring it back.
* **Viewing:** what is behind transparency, colour management and the display's profile, 8 or 10 bits,
  and the folder of colour tables. Output depth takes a restart, and the depth really given is shown
  apart from the one asked for. A profile is read and checked on a worker before Apply; a bad one
  keeps the previous choice and nothing is saved by half.
* **Behaviour:** habits that are neither looks nor viewing. Not called Personalization, which on
  Windows means themes.
* **Esc in the viewer** first ends a tool or comparison, then full screen. After that, by default, it
  closes the window if the program was started on a picture and the browser has not been shown since,
  as quick viewers do, and otherwise goes back to the browser; or always one of the two. Esc in the
  browser does nothing, so a stray press never closes the program.
* **Confirm exit**, off by default, asks Yes or No before the window closes, however it is closed.
  It does not ask again after the question about unsaved edits, which is confirmation enough, and
  a running file job asks its own question first.
* `AppScrollArea` scrolls Settings and the tool panels, with a fixed gutter at the right, and scrolls
  a field reached by Tab into view. In Settings the bar stays visible while the content overflows; in
  tool panels it fades.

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

## Choosing a typeface, and filtering lists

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

## Colour chooser

* One chooser, `ColorChooser`, an item any panel or dialog can hold, and `ColorChooserDialog`
  around it where there is no room. Annotations and Frame use it.
* Sliders for R, G and B and for Oklch lightness, chroma and hue, all linked, each with a
  number box beside it, and a hex field. No two-dimensional fields: instead each slider's
  track is drawn anew as the colour changes, showing what moving that slider alone would
  give (`channelRamp`, `core/util/color_choice.h`). That shows most of what a field would, in far
  less room.
* Oklch, as its steps look even and lightness, chroma and hue are how people adjust a colour.
  Colours sRGB cannot show are hatched on the tracks; set there, chroma is reduced until it
  fits, keeping lightness and hue, as the palette does (`fromOklch`). Chroma goes to 0.37,
  a little past the most sRGB has.
* A gray keeps the hue last set, so that its hue slider does not jump to 0. Lightness,
  chroma and hue stay as set even past sRGB, the colour then having less chroma, so a slider
  stays where it was dragged. `ColorChoice` (`kit/color/color_choice_model.h`) holds this, and
  `ColorRamp` draws a track, hatched in a colour from `Theme`.
* It opens by clicking the swatch of a `ColorField`. No caret beside the field, which would
  be clutter on every colour; a double click stays for selecting the text, as in any field.
* The slider with its colour track is a QML component of its own, `GradientSlider`, which
  draws the colours C++ gives it, so other panels can use it too. The annotation swatches stay,
  as presets: `ColorSwatches`, shared by the chooser and the annotation panel, whose hex field
  is now a `ColorField`. The chooser shows the colour before and after, and says when sRGB
  cannot show what the sliders ask, keeping its room so the dialog does not change height.

## Coasting after a touchpad swipe (2026-12-05)

* The thumbnails, the file chooser's lists and every `AppScrollArea` (settings pages, tool
  panels) coast on after a quick touchpad swipe, as browsers and GTK programs do. libinput,
  which reads touchpads on Linux, sends the swipe and its end but no coasting; each program
  adds its own, and Qt's Flickable does not. `ScrollFeel`, attached to a Flickable,
  measures the swipe's speed when the fingers leave and starts the Flickable's own flick with
  it, so that it slows by `flickDeceleration` and a click stops it like any flick. The next
  swipe stops it too.
* The speed is the slope at the last step of a parabola fitted to the last 100 ms of the
  swipe, as Android and Chromium measure a fling, so that a short quick swipe, still speeding
  up as the fingers leave, coasts from the speed it reached rather than its average. The flick
  starts half as fast again, up to 8000 px/s: from the swipe's own speed, and under the
  Flickable's greatest of 2500 px/s, which is meant for touch screens, it coasted too short a
  way next to a browser.
* A touchpad is told by the phases of its swipe; a mouse wheel sends none.
  A swipe that ends slower than 200 px/s, or after the fingers stood 50 ms, stays where it was
  left, so that placing a view exactly is not spoiled.
* Where the system coasts itself (macOS) Qt delivers that as wheel events of their own phase;
  seeing one, `ScrollFeel` stops its flick and stays out of the way from then on.
  Windows' precision touchpads send wheel steps without phases, which are left as they are.
* It is on without a setting, as in GTK. The Flickable's constant slowing is a start; browsers
  slow more like friction, and an animation of our own replaces the flick if it feels wrong.
* Menus and short lists, which a swipe does not carry far, are left without it.

## The mouse wheel in lists (2026-12-28)

* A notch scrolls the thumbnails by a row, and other lists and panels by 120 pixels, with the system
  at its usual three lines a notch, and in proportion at others, up to what is in view. Qt's 72
  pixels were a quarter of a large thumbnail.
* Notches add up, each in a glide of 150 ms, with no greatest speed. Qt holds the wheel to the
  2500 px/s meant for touch screens, so a fast turn gained little in a large folder.
* `ScrollFeel` does this too, for whole notches alone (multiples of 120). Smaller steps, which
  Windows' touchpads send, are left to Qt. A key, the scroll bar or a swipe ends the glide.
