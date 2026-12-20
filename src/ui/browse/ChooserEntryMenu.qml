pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import ImageViewer

// What can be done from the file chooser's list, from its menu or its keys: open a file with
// another program, copy or cut a file, rename or trash a file or folder, and in the folder
// shown, paste, make a folder, open it in the file manager and show hidden folders or not. Folders are made and trashed
// through the chooser's FolderMenu, so that they are asked about as in its tree. Files go to
// the trash without asking, as in the browser, as the trash gives them back. The keys shown are
// taken by the list and the chooser, as an action's shortcut would act on whatever entry the
// menu was last opened on.
Item {
    id: root

    required property BrowseContext context
    required property NameDialog names
    required property FolderMenu folders
    // Whether files may be changed now: not while others are being moved.
    property bool idle: true
    property bool showHidden: false

    signal showHiddenRequested(bool show)
    // An entry renamed, under its new name, for the list to keep it current.
    signal renamed(string name)
    signal failed(string message)

    // `entry` is a row of the FolderListing, or an empty object for the folder shown.
    function popup(entry) {
        menu.entry = entry ?? ({})
        menu.popup()
    }

    function rename(entry) {
        if (!root.idle || !entry || !entry.path)
            return
        root.names.ask(entry.isFolder ? "Rename Folder" : "Rename", entry.name, (name) => {
            const problem = root.context.rename(entry.path, name)
            if (!problem)
                root.renamed(name)
            return problem
        })
    }

    function trash(entry) {
        if (!root.idle || !entry || !entry.path)
            return
        if (entry.isFolder)
            root.folders.trash(entry.path)
        else
            root.context.trash(root.context.photoFiles([entry.path]))
    }

    // Files only, as in the browser.
    function copy(entry, cut) {
        if (!entry || !entry.path || entry.isFolder || (cut && !root.idle))
            return
        if (cut)
            FileClipboard.cutFiles(root.context.photoFiles([entry.path]))
        else
            FileClipboard.copyFiles(root.context.photoFiles([entry.path]), entry.path)
    }

    // As in the browser: files that were cut are moved and the clipboard emptied, and an image
    // becomes a new file.
    function paste() {
        if (!root.idle || root.context.directory === "")
            return
        const files = FileClipboard.files()
        if (files.length === 0) {
            root.context.pasteImage()
        } else if (FileClipboard.isCut()) {
            FileClipboard.clear()
            transferDialog.transfer(files, root.context.directory, true)
        } else {
            transferDialog.transfer(files, root.context.directory, false)
        }
    }

    TransferDialog {
        id: transferDialog
        objectName: "chooserConflictDialog"
        context: root.context
    }

    OpenWith {
        id: openWith
        onFailed: (message) => root.failed(message)
    }

    AppMenu {
        id: menu
        objectName: "chooserEntryMenu"
        property var entry: ({})
        readonly property bool hasEntry: entry.path !== undefined
        readonly property bool hasFile: hasEntry && !entry.isFolder
        parent: Overlay.overlay

        AppMenuItem {
            objectName: "chooserOpenWithItem"
            text: "Open &With..."
            visible: menu.hasFile && openWith.available
            height: visible ? implicitHeight : 0
            enabled: !openWith.busy
            onTriggered: openWith.choose(menu.entry.path, root.Window.window)
        }
        MenuSeparator {
            visible: menu.hasFile && openWith.available
            height: visible ? implicitHeight : 0
        }
        AppMenuItem {
            objectName: "chooserCopyItem"
            text: "&Copy"
            keys: "Ctrl+C"
            visible: menu.hasFile
            height: visible ? implicitHeight : 0
            onTriggered: root.copy(menu.entry, false)
        }
        AppMenuItem {
            objectName: "chooserCutItem"
            text: "Cu&t"
            keys: "Ctrl+X"
            visible: menu.hasFile
            height: visible ? implicitHeight : 0
            enabled: root.idle
            onTriggered: root.copy(menu.entry, true)
        }
        AppMenuItem {
            objectName: "chooserPasteItem"
            text: "&Paste"
            keys: "Ctrl+V"
            enabled: root.idle && FileClipboard.canPaste && root.context.directory !== ""
            onTriggered: root.paste()
        }
        MenuSeparator {}
        AppMenuItem {
            objectName: "chooserRenameItem"
            text: "&Rename..."
            keys: "F2"
            visible: menu.hasEntry
            height: visible ? implicitHeight : 0
            enabled: root.idle
            onTriggered: root.rename(menu.entry)
        }
        AppMenuItem {
            objectName: "chooserTrashItem"
            text: menu.entry.isFolder ? "Move to &Trash..." : "Move to &Trash"
            keys: "Del"
            visible: menu.hasEntry
            height: visible ? implicitHeight : 0
            enabled: root.idle
            onTriggered: root.trash(menu.entry)
        }
        MenuSeparator {
            visible: menu.hasEntry
            height: visible ? implicitHeight : 0
        }
        AppMenuItem {
            objectName: "chooserNewFolderItem"
            text: "&New Folder..."
            keys: "Ctrl+Shift+N"
            enabled: root.idle && root.context.directory !== ""
            onTriggered: root.folders.createIn(root.context.directory)
        }
        // Explorer on Windows, Dolphin, Files or whatever the desktop opens folders with.
        AppMenuItem {
            objectName: "chooserFileManagerItem"
            text: "&Open in File Manager"
            enabled: root.context.directory !== ""
            onTriggered: Qt.openUrlExternally(root.context.urlFromPath(root.context.directory))
        }
        MenuSeparator {}
        AppMenuItem {
            objectName: "chooserHiddenItem"
            text: "Show &Hidden Folders"
            keys: "Ctrl+H"
            checkable: true
            checked: root.showHidden
            // The click turned the mark already; it shows the switch again once asked to turn it.
            onTriggered: {
                root.showHiddenRequested(checked)
                checked = Qt.binding(() => root.showHidden)
            }
        }
    }
}
