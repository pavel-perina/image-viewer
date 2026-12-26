pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// What can be done to files and folders: the actions for menus and shortcuts, and their dialogs.
Item {
    id: root

    required property BrowseContext context
    required property bool viewing
    property bool showProgress: false
    // The page shown of the target, for Save As.
    property int page: 0
    // The view whose edits Save As saves, if any.
    property ImageView editView: null
    // A tool that copies something of its own takes Ctrl+C meanwhile.
    property bool copyTakenByTool: false
    // A tool in the view, such as crop or straighten, has the keys, Del among them, and the file
    // is not to change under it.
    property bool toolActive: false
    // Menus can still act on the selection, but Delete keys need a visibly focused file pane.
    property bool fileKeysEnabled: true
    // Runs what would change or remove the file on show, once its edits are saved or given up.
    property var guard: (proceed) => proceed()

    signal saveCancelled()
    // Something to tell that needs no answer.
    signal noticed(string text)

    // The files being transferred are a part of their photos the user asked for.
    property bool partChosen: false

    // The large view shows one image, whatever was selected before entering it.
    readonly property var targetPaths: viewing ? (context.currentPath ? [context.currentPath] : []) : context.selectedPaths
    // The same with the rest of each photo, its RAW and sidecars, for what is done to the files.
    function targetFiles() {
        return context.photoFiles(targetPaths)
    }
    // For RAW Only and JPEG Only. The summary is named for when it changes: with every scan, which
    // may have found a RAW beside the same selection.
    readonly property bool pairTargets: context.summary !== "" && context.hasRawAndJpeg(targetPaths)
    readonly property bool hasTargets: targetPaths.length > 0
    readonly property bool idle: !context.busy && !toolActive
    // The lossless JPEG tools work only when every target is a JPEG, and not on an image with
    // edits in effect, as they change the file rather than what is shown.
    readonly property bool jpegTargets: context.allJpeg(targetPaths) && !(editView && editView.canUndo)
    readonly property bool metadataTargets: context.canEditMetadata(targetPaths)

    readonly property alias renameAction: renameAction
    readonly property alias trashAction: trashAction
    readonly property alias deleteAction: deleteAction
    readonly property alias copyToAction: copyToAction
    readonly property alias moveToAction: moveToAction
    readonly property alias newFolderAction: newFolderAction
    readonly property alias openFolderAction: openFolderAction
    readonly property alias openWithAction: openWithAction
    readonly property bool openWithAvailable: openWith.available
    readonly property alias copyAction: copyAction
    readonly property alias cutAction: cutAction
    readonly property alias pasteAction: pasteAction
    readonly property alias copyPathAction: copyPathAction
    readonly property alias refreshAction: refreshAction
    readonly property alias fileMenu: fileMenu
    readonly property alias rotateClockwiseAction: rotateClockwiseAction
    readonly property alias rotateAnticlockwiseAction: rotateAnticlockwiseAction
    readonly property alias rotate180Action: rotate180Action
    readonly property alias flipHorizontalAction: flipHorizontalAction
    readonly property alias flipVerticalAction: flipVerticalAction
    readonly property alias applyOrientationAction: applyOrientationAction
    readonly property alias convertToJxlAction: convertToJxlAction
    readonly property alias stripAction: stripAction
    readonly property alias askBeforeEditingAction: askBeforeEditingAction
    readonly property alias trimEdgesAction: trimEdgesAction
    readonly property alias saveAction: saveAction
    readonly property alias saveAsAction: saveAsAction
    readonly property alias batchConvertAction: batchConvertAction
    readonly property alias changeTimeZoneAction: changeTimeZoneAction
    readonly property alias fixTimeDriftAction: fixTimeDriftAction
    readonly property alias setFileTimeAction: setFileTimeAction
    readonly property alias addLocationAction: addLocationAction
    readonly property alias removeGeolocationAction: removeGeolocationAction
    readonly property alias removeMetadataAction: removeMetadataAction

    function showFolderMenu(path) {
        folderMenu.popup(path)
    }

    function showMetadata(operation) {
        metadataDialog.start(targetPaths, page, operation)
    }

    MetadataDialog {
        id: metadataDialog
        context: root.context
        guard: root.guard
    }

    // Files dropped on a folder. Moving the image shown asks first about unsaved changes.
    function drop(paths, folder, moving) {
        if (!root.idle)
            return
        partChosen = false
        if (moving)
            root.guard(() => root.transfer(paths, folder, true))
        else
            root.transfer(paths, folder, false)
    }

    function renameFolder(path) {
        folderMenu.rename(path)
    }

    function trashFolder(path) {
        folderMenu.trash(path)
    }

    function folderName(path) {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function rememberFolder(folder) {
        const others = settings.recentFolders.filter(item => item !== folder)
        settings.recentFolders = [folder].concat(others).slice(0, 8)
    }

    // Asks first if files of the same names are there.
    function transfer(paths, folder, moving) {
        transferDialog.transfer(paths, folder, moving)
    }

    function transferTo(folder, moving) {
        partChosen = false
        rememberFolder(folder)
        transfer(targetFiles(), folder, moving)
    }

    // Only the RAWs of the photos, or only their JPEGs. Removing passes over photos that do not have
    // both, so that the other part always stays.
    function copyPart(raw) {
        FileClipboard.copyPart(context.photoPart(targetPaths, raw, false))
    }

    // Unsaved edits are of the JPEG, so they do not stand in the way.
    readonly property bool canOpenRawWith: openWith.available && !openWith.busy && idle && targetPaths.length === 1
    function openRawWith() {
        openWith.choose(context.photoPart(targetPaths, true, false)[0] ?? "", root.Window.window)
    }

    function trashPart(raw) {
        const paths = context.photoPart(targetPaths, raw, true)
        guard(() => context.trash(paths))
    }

    function deletePart(raw) {
        askToDelete(context.photoPart(targetPaths, raw, true))
    }

    function askToDelete(paths) {
        // Kept from now on, so the selection cannot change what the answer applies to.
        guard(() => {
            deleteDialog.paths = paths
            deleteDialog.open()
        })
    }

    function chooseFolder(moving) {
        folderDialog.moving = moving
        const recent = settings.recentFolders
        folderDialog.start(recent.length > 0 ? recent[0] : context.directory, "")
    }

    // Files that were cut are moved, and the clipboard emptied, as they are no longer there.
    function paste() {
        const files = FileClipboard.files()
        partChosen = FileClipboard.isChosenPart()
        if (files.length === 0) {
            context.pasteImage()
        } else if (FileClipboard.isCut()) {
            const folder = context.directory
            guard(() => {
                FileClipboard.clear()
                transfer(files, folder, true)
            })
        } else {
            transfer(files, context.directory, false)
        }
    }

    // Asks first unless told not to, as the files change in place.
    function editJpegs(action, operation) {
        guard(() => editJpegsNow(action, operation))
    }

    function editJpegsNow(action, operation) {
        const paths = targetPaths
        if (!Preferences.askBeforeEditing) {
            context.editJpegs(paths, operation, Preferences.trimEdges, Preferences.keepOriginals)
            return
        }
        editDialog.paths = paths
        editDialog.operation = operation
        editDialog.title = action.text.replace("&", "")
        editDialog.open()
    }

    // The edited image over its file, after a warning that offers another name instead, with the
    // options last chosen for the format. A file that cannot be written back whole, in a format
    // there is no writer for or with more pages than the one edited, goes to Save As instead.
    function save() {
        const path = targetPaths[0]
        if (!editView || !context.saveFormat(path) || editView.pageCount > 1) {
            saveAs()
            return
        }
        overwriteDialog.path = path
        overwriteDialog.text = folderName(path) + " will be replaced by the edited image. The original cannot be "
                               + "brought back.\n\nRename saves the edited image as a new file next to it instead."
        overwriteDialog.open()
    }

    function saveEditedTo(target) {
        context.saveAs(targetPaths[0], page, target, saveOptionsDialog.storedOptions(context.saveFormat(target)),
                       editView.editedImage())
    }

    // Asks for a name in the same folder, suggesting one beside the original.
    function saveEditedAsNew(path) {
        const slash = path.lastIndexOf("/")
        const folder = path.substring(0, slash)
        const name = path.substring(slash + 1)
        const dot = name.lastIndexOf(".")
        const suggested = dot > 0 ? name.substring(0, dot) + "-edited" + name.substring(dot) : name + "-edited"
        askName("Save As New File", suggested, (newName) => {
            const problem = context.newFileProblem(folder, newName)
            if (problem)
                return problem
            if (!context.saveFormat(newName))
                return "Choose a name ending in .jpg, .png, .tif, .webp, .avif or .jxl."
            saveEditedTo(folder + "/" + newName)
            return ""
        }, () => saveCancelled())
    }

    // Edited images the user had moved on from when saving them failed, as {edited, source, text}.
    // Only these hold the edits now, so each is asked about until it is saved or given up.
    property var unsavedImages: []
    readonly property bool holdsUnsaved: unsavedImages.length > 0
    // The first of them is on its way through the Save As dialogs.
    property bool savingUnsaved: false
    // The problem of the job just ending is told by the question about the image instead.
    property bool problemTold: false

    // Not over the dialogs of another save, as the same ones would be needed; it comes after them.
    function askAboutUnsaved() {
        if (!holdsUnsaved || savingUnsaved || saveDialog.opened || saveOptionsDialog.opened || notSavedDialog.opened)
            return
        notSavedDialog.text = unsavedImages[0].text
        notSavedDialog.open()
    }

    function unsavedDone() {
        savingUnsaved = false
        unsavedImages = unsavedImages.slice(1)
        askAboutUnsaved()
    }

    function saveUnsaved() {
        const image = unsavedImages[0]
        savingUnsaved = true
        startSaveAs(image.source, 0, image.edited)
    }

    // However a save was called off: one of a held image is asked about again.
    onSaveCancelled: {
        savingUnsaved = false
        Qt.callLater(askAboutUnsaved)
    }

    // Asks for the new file in the file chooser, then for the format's options.
    function saveAs() {
        startSaveAs(targetPaths[0], page, editView ? editView.editedImage() : undefined)
    }

    function startSaveAs(path, page, edited) {
        const slash = path.lastIndexOf("/")
        const name = path.substring(slash + 1)
        const dot = name.lastIndexOf(".")
        const base = dot > 0 ? name.substring(0, dot) : name
        saveDialog.source = path
        saveDialog.page = page
        saveDialog.edited = edited
        saveDialog.start(path.substring(0, slash) || "/", context.saveFormat(path) ? name : base + ".png")
    }

    // The strip from the strip dialog, through the file chooser and the format's options, in
    // the folder shown, under a name from the time.
    function saveStrip(strip, name) {
        saveDialog.source = name
        saveDialog.page = 0
        saveDialog.edited = strip
        saveDialog.start(context.directory || "/", name)
    }

    function chooseSaveOptions(source, page, target, edited) {
        const format = context.saveFormat(target)
        if (!format) {
            problemDialog.text = root.folderName(target) + ": choose a name ending in .jpg, .png, .tif, .webp, .avif or .jxl"
            problemDialog.open()
            saveCancelled()
            return
        }
        saveOptionsDialog.source = source
        saveOptionsDialog.page = page
        saveOptionsDialog.edited = edited
        saveOptionsDialog.target = target
        saveOptionsDialog.format = format
        saveOptionsDialog.open()
    }

    function fileCountText(paths, what) {
        return paths.length === 1 ? root.folderName(paths[0]) : "these " + paths.length + " " + what
    }

    // Accept returns why a name cannot be used, or nothing; cancel, if given, runs when no name was.
    function askName(title, text, accept, cancel) {
        nameDialog.ask(title, text, accept, cancel)
    }

    Settings {
        id: settings
        category: "FileOperations"
        property var recentFolders: []
    }

    // The metadata dialog, for each thing it does.
    Action {
        id: changeTimeZoneAction
        text: "Change Time &Zone..."
        property string keywords: "date clock exif timezone"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.ChangeTimeZone)
    }
    Action {
        id: fixTimeDriftAction
        text: "Fix Time &Drift..."
        property string keywords: "date clock offset camera exif"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.FixTimeDrift)
    }
    Action {
        id: setFileTimeAction
        text: "Set &File Date to Time Taken..."
        property string keywords: "modified modification exif touch capture"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.SetFileTime)
    }
    Action {
        id: addLocationAction
        text: "Add &Location from GPX..."
        property string keywords: "gps geotag track coordinates map"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.AddLocation)
    }
    Action {
        id: removeGeolocationAction
        text: "Remove &Geolocation..."
        property string keywords: "gps coordinates privacy strip"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.RemoveGeolocation)
    }
    Action {
        id: removeMetadataAction
        text: "&Remove Metadata..."
        property string keywords: "exif strip privacy clean"
        enabled: root.idle && root.metadataTargets
        onTriggered: root.showMetadata(BrowseContext.RemoveMetadata)
    }

    Action {
        id: renameAction
        text: "&Rename..."
        shortcut: "F2"
        enabled: root.idle && root.targetPaths.length === 1
        onTriggered: {
            const path = root.targetPaths[0]
            root.guard(() => root.askName("Rename", root.folderName(path), (name) => root.context.rename(path, name)))
        }
    }
    Action {
        id: trashAction
        text: "Move to &Trash"
        property string keywords: "delete recycle bin"
        shortcut: root.fileKeysEnabled ? "Del" : ""
        enabled: root.idle && root.hasTargets
        onTriggered: {
            const paths = root.targetFiles()
            root.guard(() => root.context.trash(paths))
        }
    }
    Action {
        id: deleteAction
        text: "&Delete Permanently..."
        shortcut: root.fileKeysEnabled ? "Shift+Del" : ""
        enabled: root.idle && root.hasTargets
        onTriggered: root.askToDelete(root.targetFiles())
    }
    Action {
        id: copyToAction
        text: "&Copy To..."
        enabled: root.idle && root.hasTargets
        onTriggered: root.chooseFolder(false)
    }
    Action {
        id: moveToAction
        text: "&Move To..."
        enabled: root.idle && root.hasTargets
        onTriggered: root.guard(() => root.chooseFolder(true))
    }
    Action {
        id: newFolderAction
        text: "&New Folder..."
        shortcut: "Ctrl+Shift+N"
        enabled: root.idle && root.context.directory !== ""
        onTriggered: {
            folderMenu.createIn(root.context.directory)
        }
    }
    Action {
        id: openFolderAction
        text: "Open Containing &Folder"
        property string keywords: "reveal show in file manager explorer"
        enabled: root.context.directory !== ""
        onTriggered: Qt.openUrlExternally(root.context.urlFromPath(root.context.directory))
    }
    OpenWith {
        id: openWith
        objectName: "fileOpenWith"
        onFailed: (message) => {
            openWithProblem.text = message
            openWithProblem.open()
        }
    }
    Action {
        id: openWithAction
        text: "Open &With..."
        enabled: openWith.available && !openWith.busy && root.idle && root.targetPaths.length === 1
        onTriggered: {
            const path = root.targetPaths[0]
            root.guard(() => openWith.choose(path, root.Window.window))
        }
    }
    Action {
        id: copyAction
        text: "&Copy"
        shortcut: StandardKey.Copy
        enabled: root.hasTargets && !root.copyTakenByTool
        onTriggered: FileClipboard.copyFiles(root.targetFiles(), root.targetPaths.length === 1 ? root.targetPaths[0] : "")
    }
    Action {
        id: cutAction
        text: "Cu&t"
        shortcut: StandardKey.Cut
        enabled: root.idle && root.hasTargets
        onTriggered: FileClipboard.cutFiles(root.targetFiles())
    }
    Action {
        id: pasteAction
        text: "&Paste"
        shortcut: StandardKey.Paste
        enabled: root.idle && FileClipboard.canPaste && root.context.directory !== ""
        onTriggered: root.paste()
    }
    Action {
        id: copyPathAction
        text: "Copy Full Pat&h"
        shortcut: "Ctrl+Shift+C"
        enabled: root.hasTargets
        onTriggered: FileClipboard.copyPaths(root.targetPaths)
    }
    Action {
        id: refreshAction
        text: "&Refresh"
        shortcut: "F5"
        onTriggered: root.context.refresh()
    }

    Action {
        id: rotateClockwiseAction
        text: "Rotate 90° &Clockwise"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.RotateClockwise)
    }
    Action {
        id: rotateAnticlockwiseAction
        text: "Rotate 90° A&nticlockwise"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.RotateCounterclockwise)
    }
    Action {
        id: rotate180Action
        text: "Rotate &180°"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.Rotate180)
    }
    Action {
        id: flipHorizontalAction
        text: "Flip &Horizontally"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.FlipHorizontal)
    }
    Action {
        id: flipVerticalAction
        text: "Flip &Vertically"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.FlipVertical)
    }
    Action {
        id: applyOrientationAction
        text: "Apply EXIF &Orientation"
        property string keywords: "rotate upright autorotate"
        enabled: root.idle && root.jpegTargets
        onTriggered: root.editJpegs(this, BrowseContext.ApplyOrientation)
    }
    Action {
        id: trimEdgesAction
        text: "&Trim Edges When Needed"
        checkable: true
        checked: Preferences.trimEdges
        onToggled: Preferences.trimEdges = checked
    }
    Action {
        id: askBeforeEditingAction
        text: "&Ask Before Changing Files"
        checkable: true
        checked: Preferences.askBeforeEditing
        onToggled: Preferences.askBeforeEditing = checked
    }
    Action {
        id: convertToJxlAction
        text: "Convert to JPEG &XL..."
        property string keywords: "jxl lossless recompress"
        enabled: root.idle && root.jpegTargets && root.context.canConvertToJxl
        onTriggered: {
            const paths = root.targetPaths
            root.guard(() => {
                jxlDialog.paths = paths
                jxlDialog.open()
            })
        }
    }

    Action {
        id: stripAction
        objectName: "stripAction"
        text: "Image &Strip..."
        property string keywords: "collage join combine contact sheet"
        enabled: root.idle && root.context.selectedPaths.length >= 2
        onTriggered: stripDialog.start(root.context.selectedPaths)
    }

    Action {
        id: saveAction
        text: "&Save"
        shortcut: StandardKey.Save
        enabled: root.idle && root.viewing && root.targetPaths.length === 1 && !!root.editView && root.editView.modified
        onTriggered: root.save()
    }

    Action {
        id: saveAsAction
        text: "Save &As..."
        shortcut: "Ctrl+Shift+S"
        enabled: root.idle && root.targetPaths.length === 1
        onTriggered: root.saveAs()
    }

    // The files are read as they are on disk, so unsaved edits are asked about first.
    Action {
        id: batchConvertAction
        objectName: "batchConvertAction"
        text: "&Batch Convert..."
        property string keywords: "export resize rename format many social"
        enabled: root.idle && root.hasTargets
        onTriggered: {
            const paths = root.targetPaths
            root.guard(() => batchConvertDialog.start(paths))
        }
    }

    BatchConvertDialog {
        id: batchConvertDialog
        context: root.context
    }

    AppMenu {
        id: fileMenu
        objectName: "imageContextMenu"
        parent: Overlay.overlay
        AppMenuItem { action: cutAction }
        AppMenuItem { action: copyAction }
        AppMenuItem { action: pasteAction }
        AppMenuItem { action: copyPathAction }
        MenuSeparator {}
        AppMenuItem { action: renameAction }
        AppMenuItem { action: trashAction }
        AppMenuItem { action: deleteAction }
        PhotoPartMenu { actions: root; raw: true }
        PhotoPartMenu { actions: root; raw: false }
        MenuSeparator {}
        AppMenuItem { action: saveAction }
        AppMenuItem { action: saveAsAction }
        AppMenuItem { action: batchConvertAction }
        AppMenuItem {
            objectName: "openWithContextItem"
            action: openWithAction
            visible: root.openWithAvailable
        }
        JpegMenu { actions: root; enabled: root.idle && root.jpegTargets }
        MenuSeparator {}
        AppMenu {
            id: copyToMenu
            title: "Copy To"
            enabled: root.idle && root.hasTargets
            AppMenuItem { action: copyToAction; text: "Choose Folder..." }
            MenuSeparator { visible: settings.recentFolders.length > 0 }
            Repeater {
                model: settings.recentFolders
                AppMenuItem {
                    required property string modelData
                    text: modelData
                    onTriggered: root.transferTo(modelData, false)
                }
            }
        }
        AppMenu {
            id: moveToMenu
            title: "Move To"
            enabled: root.idle && root.hasTargets
            AppMenuItem { action: moveToAction; text: "Choose Folder..." }
            MenuSeparator { visible: settings.recentFolders.length > 0 }
            Repeater {
                model: settings.recentFolders
                AppMenuItem {
                    required property string modelData
                    text: modelData
                    onTriggered: {
                        const folder = modelData
                        root.guard(() => root.transferTo(folder, true))
                    }
                }
            }
        }
        MenuSeparator {}
        AppMenuItem { action: newFolderAction }
        AppMenuItem { action: openFolderAction }
    }

    NameDialog {
        id: nameDialog
    }

    FolderMenu {
        id: folderMenu
        context: root.context
        names: nameDialog
        idle: root.idle
    }

    AppFileChooser {
        id: saveDialog
        objectName: "saveDialog"
        property string source
        property int page: 0
        property var edited
        title: "Save As"
        mode: "save"
        types: root.context.saveTypes()
        onChosen: (path) => {
            root.chooseSaveOptions(source, page, path, edited)
            edited = undefined
        }
        onCancelled: {
            edited = undefined
            root.saveCancelled()
        }
    }

    MessageBox {
        id: overwriteDialog
        objectName: "overwriteDialog"
        property string path
        kind: "warning"
        title: "Overwrite the Original?"
        standardButtons: Dialog.Ok | Dialog.Apply | Dialog.Cancel
        focusedButton: Dialog.Cancel
        onAboutToShow: {
            standardButton(Dialog.Ok).text = "Overwrite"
            standardButton(Dialog.Apply).text = "Rename..."
        }
        onAccepted: root.saveEditedTo(path)
        onApplied: {
            close()
            root.saveEditedAsNew(path)
        }
        onRejected: root.saveCancelled()
    }

    StripBuilderDialog {
        id: stripDialog
        objectName: "stripDialog"
        onSaveRequested: (strip, name) => root.saveStrip(strip, name)
    }

    SaveOptionsDialog {
        id: saveOptionsDialog
        context: root.context
        onAccepted: {
            if (root.savingUnsaved) {
                root.context.leaveWhileSaving(root.unsavedImages[0].edited)  // if this fails too
                root.unsavedDone()
            } else {
                Qt.callLater(root.askAboutUnsaved)
            }
        }
        onRejected: {
            edited = undefined
            root.saveCancelled()
        }
    }

    AppFileChooser {
        id: folderDialog
        objectName: "folderDialog"
        property bool moving: false
        title: moving ? "Move To" : "Copy To"
        mode: "folder"
        onChosen: (path) => root.transferTo(path, folderDialog.moving)
    }

    TransferDialog {
        id: transferDialog
        objectName: "conflictDialog"
        context: root.context
    }

    MessageBox {
        id: deleteDialog
        objectName: "permanentDeleteDialog"
        kind: "warning"
        property var paths: []
        readonly property int shown: 5
        title: "Delete Permanently"
        standardButtons: Dialog.Yes | Dialog.No
        focusedButton: Dialog.No
        onAccepted: root.context.deletePermanently(paths)
        text: {
            const names = paths.slice(0, shown).map(path => root.folderName(path)).join("\n")
            const more = paths.length - shown
            return (paths.length === 1 ? "Delete this file?" : "Delete these " + paths.length + " files?")
                   + " This cannot be undone, as the trash is not used.\n\n"
                   + names + (more > 0 ? "\nand " + more + " more" : "")
        }
    }

    MessageBox {
        id: editDialog
        objectName: "jpegEditDialog"
        kind: "question"
        property var paths: []
        readonly property bool besideRaw: paths.length > 0 && root.context.hasRawAndJpeg(paths)
        property int operation: BrowseContext.RotateClockwise
        text: root.fileCountText(paths, "files") + " will change in place. Nothing is recompressed, so no "
              + "quality is lost, and the EXIF orientation is reset to match."
              + (besideRaw ? "\n\nOnly the JPEG changes, not the RAW beside it." : "")
        standardButtons: Dialog.Ok | Dialog.Cancel
        extras: [
            CheckBox {
                objectName: "trimEdgesCheck"
                text: "Trim edges that cannot be turned, up to 15 pixels"
                checked: Preferences.trimEdges
                onToggled: Preferences.trimEdges = checked
            },
            CheckBox {
                id: dontAskCheck
                objectName: "dontAskCheck"
                text: "Do not ask again"
            }
        ]
        onOpened: dontAskCheck.checked = false
        onAccepted: {
            if (dontAskCheck.checked)
                Preferences.askBeforeEditing = false
            root.context.editJpegs(paths, operation, Preferences.trimEdges, Preferences.keepOriginals)
        }
    }

    MessageBox {
        id: jxlDialog
        objectName: "jxlDialog"
        property var paths: []
        kind: Preferences.trashAfterJxl ? "warning" : "question"
        title: "Convert to JPEG XL"
        readonly property bool one: paths.length === 1
        text: "Convert " + root.fileCountText(paths, "JPEG files") + " to JPEG XL? "
              + (one ? "The picture is repacked without loss, and the new file is checked to give back the original exactly."
                     : "The pictures are repacked without loss, and each new file is checked to give back its original exactly.")
              + "\n\n"
              + (Preferences.trashAfterJxl ? (one ? "The original then goes to the trash." : "Each original then goes to the trash.")
                                        : (one ? "The original is kept." : "The originals are kept."))
        standardButtons: Dialog.Ok | Dialog.Cancel
        extras: [
            CheckBox {
                objectName: "trashOriginalsCheck"
                text: "Move the originals to the trash"
                checked: Preferences.trashAfterJxl
                onToggled: Preferences.trashAfterJxl = checked
            }
        ]
        onAccepted: root.context.convertToJxl(paths, Preferences.trashAfterJxl)
    }

    MessageBox {
        id: openWithProblem
        objectName: "openWithProblem"
        kind: "error"
        title: "Open With"
        standardButtons: Dialog.Ok
    }

    // An answer is needed, so Escape and a click outside do nothing.
    MessageBox {
        id: notSavedDialog
        objectName: "notSavedDialog"
        kind: "warning"
        title: "Edited Image Not Saved"
        closePolicy: Popup.NoAutoClose
        standardButtons: Dialog.Save | Dialog.Discard
        focusedButton: Dialog.Save
        onAboutToShow: standardButton(Dialog.Save).text = "Save As..."
        onAccepted: root.saveUnsaved()
        onDiscarded: {
            close()
            root.unsavedDone()
        }
    }

    MessageBox {
        id: problemDialog
        objectName: "problemDialog"
        kind: "error"
        title: "Some Operations Failed"
        standardButtons: Dialog.Ok
    }

    Connections {
        target: root.context
        function onEditedImageNotSaved(edited, source, problem, left) {
            if (!left)
                return
            root.problemTold = true
            const reason = problem !== "" ? "could not be saved.\n\n" + problem : "was not saved, as saving was stopped."
            root.unsavedImages = root.unsavedImages.concat([{
                edited: edited, source: source,
                text: "The edited " + root.folderName(source) + " " + reason + "\n\nSave it elsewhere, or discard the edits?"
            }])
            root.askAboutUnsaved()
        }
        function onOperationFinished(problems) {
            const told = root.problemTold
            root.problemTold = false
            if (problems.length === 0 || told)
                return
            const limit = 10
            let text = problems.slice(0, limit).join("\n")
            if (problems.length > limit)
                text += "\n\nand " + (problems.length - limit) + " more"
            problemDialog.text = text
            problemDialog.open()
        }
        function onConverted(count, folder) {
            root.noticed((count === 1 ? "1 copy" : count + " copies") + " written to " + root.context.nativePath(folder))
        }
        function onFilesLeftBehind(paths) {
            if (root.partChosen)
                return
            const name = root.folderName(paths[0])
            root.noticed(paths.length === 1 ? name + " belongs to the same photo and stayed in the source folder."
                                            : paths.length + " files of the same photos, " + name
                                              + " and others, stayed in the source folder.")
        }
    }
}
