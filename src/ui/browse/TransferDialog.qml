pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import ImageViewer

// Copies or moves files into a folder, first asking whether to skip, keep both or replace when
// files of the same names are there. Shared by the browser and the file chooser.
MessageBox {
    id: dialog
    objectName: "transferDialog"
    kind: "question"

    required property BrowseContext context
    property var paths: []
    property string folder
    property bool moving: false
    property int conflicts: 0

    function transfer(paths, folder, moving) {
        const conflicts = context.conflictCount(paths, folder)
        if (conflicts > 0) {
            dialog.paths = paths
            dialog.folder = folder
            dialog.moving = moving
            dialog.conflicts = conflicts
            dialog.open()
        } else if (moving) {
            context.moveTo(paths, folder, BrowseContext.SkipExisting)
        } else {
            context.copyTo(paths, folder, BrowseContext.SkipExisting)
        }
    }

    function choose(conflict) {
        close()
        if (moving)
            context.moveTo(paths, folder, conflict)
        else
            context.copyTo(paths, folder, conflict)
    }

    title: "Files Already Exist"
    text: (paths.length === 1 ? "This file already exists in\n" : conflicts + " of " + paths.length + " files already exist in\n")
          + folder + "\n\nReplacing sends the existing files to the trash."
    onOpened: conflictCancel.forceActiveFocus()

    footer: DialogButtonBox {
        Button {
            text: "Skip"
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dialog.choose(BrowseContext.SkipExisting)
        }
        Button {
            text: "Keep Both"
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dialog.choose(BrowseContext.KeepBoth)
        }
        Button {
            text: "Replace"
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dialog.choose(BrowseContext.ReplaceExisting)
        }
        Button {
            id: conflictCancel
            text: "Cancel"
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: dialog.close()
        }
    }
}
