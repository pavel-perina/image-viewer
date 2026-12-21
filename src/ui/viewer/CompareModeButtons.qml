import QtQuick
import QtQuick.Controls
import ImageViewer

// How pictures are compared: one alone, over each other on either side of a line, or side by side;
// and for a picture being edited, Original, shown while held, with the picture alone. One group of
// the bar while editing, and over a comparison of files; the page it acts on says what is possible.
Row {
    id: group

    // "one", "over" or "side".
    property string mode: "one"
    property bool canCompare: true
    property bool offersOriginal: true
    property string originalText: "Original (hold)"
    readonly property alias originalHeld: originalButton.pressed

    signal chosen(string mode)

    spacing: 0

    component ModeButton: IconButton {
        required property string value
        // Not checkable, so that a second click leaves the mode on: one of them always holds.
        checked: group.mode === value
        enabled: group.canCompare || value === "one"
        focusPolicy: Qt.NoFocus
        onClicked: group.chosen(value)
    }

    ModeButton { objectName: "modeOneButton"; value: "one"; iconName: "view-image"; text: "One Picture" }
    ModeButton { objectName: "modeOverButton"; value: "over"; iconName: "before-after"; text: "Over Each Other" }
    ModeButton { objectName: "modeSideButton"; value: "side"; iconName: "side-by-side"; text: "Side by Side" }
    // Shows the original while held down, with one picture only, as with two it is there already.
    IconButton {
        id: originalButton
        objectName: "modeOriginalButton"
        text: group.originalText
        iconName: "show-original"
        visible: group.offersOriginal
        enabled: group.canCompare && group.mode === "one"
        focusPolicy: Qt.NoFocus
    }
}
