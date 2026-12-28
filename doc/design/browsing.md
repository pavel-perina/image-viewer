# Browsing and files

Folders, thumbnails, the file chooser and what is done with files.

## Selection, order and folders

* The selection belongs to `BrowseContext`, so each tab or panel has its own and tools read
  it from there. It is separate from the current image: Ctrl+click can remove the current
  image from the selection, while it stays shown in the preview. Moving to another image
  selects only that one, including moving in the large view.
* A new scan changes only the rows that differ, so the grid keeps its scroll position when a
  file is deleted. A changed order, such as a new sort key, resets the model. The current image
  and the selection are kept by name. If the current image is gone, the one that took its place
  becomes current.
* Sorting is by name, date modified, date taken, size or type, ascending or descending, and is
  remembered. Rating waits for a reader of it.
* Date taken is the time the camera's clock showed, not turned into one zone: most cameras do not
  write theirs while phones do, and a trip's photos would come apart. A photo without one goes by
  when its file was modified, not created, as copying makes that the time of the copy. The times are
  read on a worker and kept beside the thumbnails, with the same check of the file's time and size,
  also that a file has none. The first time, a folder just opened is shown by what is known, and
  the rows move once, when every time is read; a folder shown already keeps its order until then.
* The path bar lists subfolders on a worker, so a slow network folder cannot stop the window.
  It lists them in a scrolling popup rather than a menu, which creates an item for every
  folder. History belongs to `BrowseContext`, and returns to the image that was current.
* Open in File Manager on a breadcrumb opens that folder without leaving the current view.
  On the empty part of the path bar it opens the current folder, just as Copy Path uses it.
* Going straight to a folder, as from the command line, makes `QFileSystemModel` know only the
  chain leading to it, so the tree could not reach anything beside it. `readParentsOf` reads the
  parents in full, in the background, and the folder is then centred as they fill in above it.
* The tree's model watches every folder it has read, until it goes, and reads one again on each change
  in it. It is given an icon provider that looks nothing up, as Qt's asked for the icon and the type
  of every file each time, on the UI thread: with `/tmp` in the tree, which a browser changes ten
  times a second, the idle program took a tenth of a core. Now it takes less than a hundredth.
* Revealing a folder in the tree is not in the background: `QFileSystemModel` asks the shell
  about each folder on the way, on this thread, a noticeable part of the start on Windows. So the
  browser's tree reveals only while it is shown, and only once the window has drawn what the start
  gave it (`windowDrawn` in `Main.qml`, the first `afterAnimating` after the start, or a second
  without one for a window started minimised). Started on a picture, it reads nothing until the
  browser is shown. Measured with VTune: the rest of the start is Qt's (every installed font read
  for the fallbacks, a Direct3D 9 query for QTBUG-50371, the Direct3D 11 device) and stays.
* The buttons to move around stand apart from the path, with arrows unlike its carets, because
  they looked like part of it. One star holds favourites and recent folders, kept by `FolderLists`.
* The folders and the preview each have a caption (`PaneHeader`), so they read as panes alike.
  Only the preview collapses, and its caret is at the right, so that both captions start at one
  place; the tree collapsing would leave nothing to browse by.

## Thumbnails

* Thumbnails are made with Magic Kernel Sharp 2013 from a stored level with at least twice the
  pixels, at the size they are shown, because a second resize would undo the sharpening. They
  never enlarge, so a tiny image stays tiny in its cell.
* A flat image is reduced directly from its pixels, without generating levels, which is faster
  (about 120 ms against 220 ms for 20 megapixels) and at least as clean. Only one too large to
  hold at once (512 MB) goes through generated levels, which are built a tile at a time.
* A JPEG is decoded at half its size where that still has twice the thumbnail's pixels, which takes
  about half the time: 88 ms against 190 for 12 megapixels, 150 to 240 against 360 to 460 for 25.
  The cost is that libjpeg halves encoded values rather than light: on seven photos the thumbnails
  differ from those of the whole picture by 0.5 to 1.1 levels RMS. A quarter would save a little
  more and differ by 1.3 to 3.2.
* The CPU resize runs as the Magic Kernel across, the same down, then -1/4 3/2 -1/4 in each
  direction on the result. That is Magic Kernel Sharp 2013 with fewer source pixels read, and with
  the sharpening on display values, as [on screen](images.md#rendering).
* Thumbnails are kept on disk in a SQLite file under the system's cache folder, up to 512 MB, with
  the least recently used going first. They are JPEG XL at distance 0.5, which is about the size of
  JPEG at quality 92 with about 40% less RMS error, measured on two small images, and still decodes
  at over 1000 per second. A build without
  JPEG XL uses that JPEG, without chroma subsampling, and treats entries it cannot read as missing.
  Thumbnails keep alpha, stored without loss, and are drawn straight on the cell, so the selection
  shows through; squares would be noise at that size. JPEG has no alpha, so there they are on mid gray.
  Clearing the cache, in Settings, removes them all and rewrites the file, with SQLite's secure
  delete, so that neither pictures nor paths stay in its free space.
  Copies of the program running at once share it, as SQLite allows. Only a file that is damaged or
  of an older version is replaced; a locked one, or a newer version, means no cache for that run.
  A file's time and size say whether its thumbnail is still valid, and the size and colour
  settings are part of the key, as colour conversion is already in the pixels.
* A thumbnail stays until it is pushed out, even if its file was deleted, and it holds a small
  copy of the image and its path outside the folder it came from. 
* Thumbnails go through an async QML image provider on the shared work queue, below all
  other work. The newest request runs first, and Qt cancels requests when their delegate
  goes away. Qt deletes a response only after `finished()`, so `cancel()` must emit it.

## Keys in the browser

* Keys go to what has the focus. In the browser the thumbnails and the folder tree each handle the
  arrows, Home, End, PgUp, PgDown, Backspace and Enter themselves, and start with the thumbnails;
  the window's shortcuts keep only what means the same everywhere, and moving between images in
  the large view. The tree takes F2 and Del from the window's shortcuts (`Keys.onShortcutOverride`)
  for the folder, and Shift+Del too, so that it never deletes the files instead. The keys return to
  the page when a dialog closes, a tool ends or the path bar is left with Enter or Esc: a hidden
  text field otherwise keeps the focus and swallows the arrows. Moving through the tree opens
  folders without unfolding them, as file managers do; unfolding is Right.

## Hidden folders are shown by one switch

* Show Hidden Folders (Ctrl+H, as in most file managers) is one setting, kept between sessions, for
  the folder tree, the file chooser's list, the path bar's subfolder menu and the folder count in
  the status line, in the browser and the file chooser alike: a folder seen in one and missing from
  another would look like a fault. It is in the View menu rather than in Settings, to be at hand
  while browsing.
* Hidden is what the system calls it: a name starting with a dot on Linux, the hidden attribute
  on Windows. It is for folders only; hidden files, images included, stay out.
* With the switch off, a hidden folder can still be opened by typing its path. The tree then
  usually shows no current folder, as Qt's model leaves the hidden one out; now and then the
  model has been seen to list it all the same, which does no harm. The thumbnails and the path
  bar work as anywhere. Turning the switch on there reveals the folder in the tree, as the
  tree keeps following the folder it was asked to show.
* The setting reaches the parts through the browsing context: the tree and the path bar list
  hidden folders by their context's `showHiddenFolders`, which the program's window sets from
  the preference, and the file chooser by its `showHidden`, which its users set and which it
  gives its own context. None of them reads the preference, so they can be reused without it;
  and a tree and its files cannot disagree, as they go by the same context.

## File operations

* Trash uses `QFile::moveToTrash`: the Recycle Bin on Windows and the freedesktop Trash on
  Linux. The latter is a folder layout rather than a service, so it needs no particular
  desktop and works on Hyprland and Sway as on KDE and GNOME. File managers see those files
  in their trash.
* If a file cannot go to the trash, the error says so and the file stays. Shift+Del deletes
  files permanently for such cases. It always asks, naming the files, with No focused, and the
  answer applies to the files named even if the selection changes. Folders can only be trashed.
* The trash takes no confirmation, because it can be undone there. A folder does ask, as it
  can hold far more than the user sees. Home, its parents and drive roots are refused.
* One job runs at a time per `BrowseContext`, in the background and cancellable between files.
  Failures are collected per file and the rest continues. Afterwards the folder is scanned
  and new files in it become the selection.
* Existing files are never overwritten in place. On a conflict the user chooses skip, replace
  or keep both, and replace sends the old file to the trash first. A file copied onto itself
  gets a free name, and one moved onto itself stays. The question is one `TransferDialog.qml`,
  shared by the browser and the file chooser.
* The files of one photo, a RAW, its JPEG and their sidecars, go together: copying, moving, renaming
  and trashing the picture shown takes them all. Which they are is told by their names
  (`core/util/file_groups`). When its RAW or JPEG cannot be moved, copied
  or renamed, what was done is put back; a sidecar that fails is only reported, as the photo is
  worth more than its settings. The answer on a conflict applies to it as one: Keep Both gives all its files one free name, as camera numbers
  repeat and a JPEG would end up beside another photo's RAW. Skip leaves the photo out when a file
  there is a different one, and brings what is missing when the others were copied before.
* Photos of one name from different folders, pasted together, are both brought, the second under a
  free name, whatever the answer: that was about the files there before.
* One entry of the list is one photo, with a badge for what is beside the picture shown: `RAW`, `XMP`,
  or `RAW +2`. Its tip and the info panel name the files, and the status line counts both photos and
  files. A RAW alone is listed too, even one nothing can show, so that it is not lost sight of.
* The status line ends with how many files are not shown, such as videos and notes: a card with only
  videos looked empty otherwise, ready to be formatted. Hidden files are not counted.
* Pictures pair by one stem, only a RAW with a JPEG, as `trip.png` and `trip.tif` may be different
  pictures. A JPEG XL stands in for the JPEG when there is none, so that converting does not split the
  pair. Several RAW files of one stem all join, such as a DNG made from an RW2; of `photo.jpg` and
  `photo.jpeg` only the first does, as hiding the other would look as if it was lost.
* Sidecars are `.xmp` and `.pp3`. One named after a file in full, `photo.RW2.xmp`, belongs to that file; one
  named by the stem, `photo.xmp`, to the photo, or to its RAW when they are not grouped, as editors
  write it for that. One without its picture is not shown. Names are compared without regard to case.
* View > Group RAW and JPEG, also in Settings > Behaviour and on at first, can be turned off; then each
  is an entry of its own.
* RAW Only and JPEG Only copy, trash or delete that part of the photos. Removing passes over photos
  that do not have both, so it never removes a photo whole. Sidecars named after the whole photo
  stay with what is left. RAW Only also has Open With, for one photo, so that the system offers the
  programs for the RAW; Open With on the photo itself opens the JPEG.
* Files pasted or dropped from elsewhere are taken as given, nothing is added to them. When the
  source folder has more of the same photos, a notice says so; not after RAW Only or JPEG Only, as
  that part was asked for, nor for files the target has already.
* Turning a JPEG in place, or changing its metadata, leaves its RAW as it is, and the dialogs say so.
* Copies keep the modification time, so they still sort by when they were taken. A copy of a
  read-only file can be written, as the attribute says where it came from, a CD or a locked photo
  in a camera, not what the copy is for. A moved file keeps it.
* Folders can be created, renamed and trashed from the tree, but not yet copied or moved.
* The folder is watched and scanned again 200 ms after changes stop coming in. F5 does it
  by hand, for network folders that do not report changes.
* A folder does not report a file in it growing, so a picture found while another program still
  writes it would keep "Invalid image file". A file whose thumbnail failed is therefore watched
  itself, and the folder scanned again when the file has been left alone for 5 s; its new time
  makes its thumbnail be asked for again. Asking the system whether a file is open for writing
  would mean asking over and over, in a different way on each system. At most 100 files are
  watched, as a folder may be full of damaged ones.
* Thumbnails drag out as files (`text/uri-list`), the selection or the one under the pointer, to
  any application or to a folder of the tree. The drag is a copy unless Ctrl, Shift or the other
  side asks for a move, as in file managers. It is started by `BrowseContext::dragFiles` rather
  than Qt Quick's `Drag`, which offers no default action and so makes a move the default. A move
  is never finished here by deleting: the other side moves the file, or it stays a copy, as with
  Explorer moving between disks.
* Files dropped on a folder of the tree are copied there, or moved when the drop asks for it,
  through the same path as Copy To and Move To. The other side is always told it was a copy, so
  that it never deletes a file that was skipped here. The folder the files are all in already,
  and a folder dropped into itself, are refused. Dropped on the rest of the browser, files go the
  same way into the folder shown. A folder dropped there opens instead, as folders cannot be
  copied yet, and a file dropped on the large view opens. Over the tree only a folder takes a
  drop.

## File chooser

* Opening, saving, Copy To and Move To, the display profile and `.cube` files all use a chooser
  of our own (`FileChooser.qml`) rather than the system's or Qt's dialog. The dialogs those give
  differ per platform and behaved badly where it matters: choosing another type left the
  extension of the name as it was, and the save button acted on a folder selected in the list,
  opening it rather than saving.
* It is a modal window of its own (see "Large dialogs" in [interface.md](interface.md)). Its parts
  come from the browser: the path bar with its crumbs, subfolder menus and history (with its own
  browsing context, and without adding the folders to the recent ones), and the folder tree, made
  only while the chooser is shown since each tree watches the file system. On the left above the
  tree are the places (`FolderLists::places`: home and its usual folders, the disks, leaving out
  what the system mounts for itself and parts of the system disk such as Btrfs subvolumes), the
  favourites and the recent folders.
* The files come from `FolderListing`, a list model of one folder read in the background and
  again when the folder changes: folders first, hidden entries left out, names in natural order,
  the type from the MIME database. `FileListView.qml` shows it either as names in columns that
  scroll sideways (brief) or as rows of name, size, type and date with headers that sort
  (details); the choice is remembered. It is meant to serve elsewhere too, such as a list view
  in the browser.
* Saving takes the name typed, in the folder shown, and nothing else. A file clicked in the list
  only fills in the name. Choosing another type replaces the extension of the name with the
  type's, or adds it; typing a known extension chooses its type; a name without a known one gets
  the type's. A name of a folder opens that folder and leaves the file name as it was. An
  existing file is replaced only after asking, and saying no keeps the chooser open.
* Folders can be made, renamed, moved to the trash and opened in the system's file manager from
  the chooser as from the browser: the folder tree's menu, F2 and Delete, and a New Folder button
  by the path bar (Ctrl+Shift+N). Both use one `FolderMenu.qml`, with its `NameDialog.qml` and
  trash question, acting on their own `BrowseContext`, so the two cannot drift apart. A folder
  made in the chooser is opened at once, as that is where the user means to save; the browser
  stays where it is. Problems from these jobs show in the chooser's problem line.
* The list of files has a menu too (right click, or the Menu key), `ChooserEntryMenu.qml`: on a
  file Open With (where the system has a chooser of applications), Copy, Cut, Rename and Move
  to Trash; on a folder Rename and Move to Trash, asked as in the tree; on any of them and
  between them Paste, New Folder, Open in File Manager for the folder shown, and Show Hidden
  Folders. Files go to the trash unasked, as in the browser. Copy, Cut and Paste work as the
  browser's, for the one file current, as a file is often found in the wrong folder while
  choosing; folders are not copied, as in the browser. F2, Delete, Ctrl+C, Ctrl+X and Ctrl+V do
  the same while the list has the keys, and never from the name field or the list's filter,
  where they edit the text; the menu shows
  these keys without owning them, as an action's shortcut would act on whatever entry the menu
  was last opened on. `OpenWith` uses only Qt and core, and joined the reusable files for this.
* Show Hidden Folders is the program's one switch here too (Ctrl+H, except in a text field).
  The chooser reads no preference: it asks with `showHiddenRequested`, and `AppFileChooser.qml`,
  the chooser as the program uses it everywhere, turns the preference.
* Opening: Enter or a double click opens a folder or opens the file; the button does the same
  for a name typed or the entry selected. Choosing a folder chooses the folder selected, else the
  one shown, and the button names it.
* Types are given as `{label, extensions}` rather than filter strings, so nothing parses labels.
* The browser has the same places at the end of the star menu in the path bar, under a heading
  that folds them away and is remembered, rather than as a panel of their own.
* Not yet: selecting several files, typing to jump to a name, icons other than a drawn folder,
  and `~` for the home folder in a typed name.

## Clipboard

* Copy puts files on the clipboard as URLs, also in the format file managers on GNOME look for.
  A single file is also added as an image, in sRGB and at most 16384 pixels along its longer
  edge. It is decoded on a worker and added a moment later, because clipboard managers ask for
  the data at once, and decoding then would stop the main thread.
* Paste with files copies them into the current folder. Otherwise it saves the image as a new file
  named after the time, such as `2026-12-24_125959.png`, adding `_1` if taken. It is always a PNG.
* Cut puts the files on the clipboard marked as cut, as file managers do: `cut` in GNOME's format,
  `application/x-kde-cutselection` for KDE, and the "Preferred DropEffect" of a move on Windows.
  Nothing happens to them until they are pasted, and it is the application that pastes which
  moves them. No image is added, as the files are to go. Pasting files cut here or in a file
  manager moves them into the current folder and empties the clipboard, as they are no longer
  where it says.

## Open With uses the system application chooser

* File and the image context menu share one action for a single image. The existing unsaved
  changes prompt runs before passing the on-disk file to an app that may edit it.
* Windows uses the Shell chooser. Linux calls the OpenURI portal through Qt D-Bus. The
  desktop supplies the choices and launches the selected app. Separate source files keep the
  Shell and D-Bus dependencies in their respective builds.
* On Linux the action starts hidden. The app checks for OpenURI version 3 or newer, which
  supports requesting the chooser, and checks again when the portal service changes owners.
  The host supplies the AppChooser backend for both native and AppImage builds. The request
  uses an X11 parent window ID when available. Wayland uses the permitted empty parent.
* Both portal calls, the version check and OpenFile, wait 300 ms, not D-Bus's 25 seconds.
  The portal answers them at once; the chooser itself comes later as a signal, which has no
  limit. A portal that hangs would otherwise hold the item busy, or hidden, for 25 seconds.

## Known limitations

* Sorting exists but is hidden in View > Sort By; the browser shows no control for it, nor what the
  order is.
* The grid lists images only, not subdirectories. A file renamed to an unsupported extension
  leaves the grid, though it is still on disk.
* On Windows file operations are little tried (see `doc/building-windows.md`). A file that
  another program holds open cannot be renamed or trashed there; the view's own open TIFF allows
  it.
* Replace sends the old file to the trash before copying. If the copy then fails, the old file
  is in the trash and the error names the file.
