import QtQuick
import QtQuick.Controls
import ImageViewer

// What can be done to only the RAWs or only the JPEGs of photos that have both, for the menu bar and
// the file menu alike.
AppMenu {
    id: menu

    required property FileActions actions
    required property bool raw

    title: raw ? "RA&W Only" : "JPE&G Only"
    enabled: actions.pairTargets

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
