import QtQuick
import QtQuick.Controls
import ImageViewer

// What can be done to only the RAWs or only the JPEGs of photos that have both, for the menu bar and
// the file menu alike.
AppMenu {
    id: menu

    required property FileActions actions
    required property bool raw

    title: raw ? "RAW On&ly" : "JPE&G Only"
    enabled: actions.pairTargets

    // Not for the JPEG, which Open With on the photo itself opens.
    AppMenuItem {
        text: "Open &With..."
        visible: menu.raw && menu.actions.openWithAvailable
        height: visible ? implicitHeight : 0
        enabled: menu.actions.canOpenRawWith
        onTriggered: menu.actions.openRawWith()
    }
    MenuSeparator {
        visible: menu.raw && menu.actions.openWithAvailable
        height: visible ? implicitHeight : 0
    }
    AppMenuItem {
        text: "&Copy"
        onTriggered: menu.actions.copyPart(menu.raw)
    }
    AppMenuItem {
        text: "Move to &Trash"
        enabled: menu.actions.idle
        onTriggered: menu.actions.trashPart(menu.raw)
    }
    AppMenuItem {
        text: "&Delete Permanently..."
        enabled: menu.actions.idle
        onTriggered: menu.actions.deletePart(menu.raw)
    }
}
