pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewerKit

// A combo box for a long list of names: it opens with a field on top to type a few letters
// in, fzf style, and the names that fit below it, best first, with the letters matched in
// bold and underlined. Up and Down move, Enter takes the name marked, Escape leaves the
// choice as it was. Nothing in it is about what the names are; the matching is
// FuzzyListModel's.
ComboBox {
    id: control

    // The names to choose from, in the order to show while nothing is typed.
    property var names: []
    // The name chosen, shown in the closed box. It need not be one of the names.
    property string currentName
    // Each name drawn in the font of that name, for a list of font families.
    property bool namesInTheirFont: false
    // Rows shown at most before the list scrolls.
    property int rowsShown: 12

    // A name was taken from the list.
    signal picked(string name)

    displayText: currentName
    model: []

    FuzzyListModel {
        id: matches
        items: control.names
        filter: field.text
        // The best fit is the one marked; with nothing typed, the current name.
        onModelReset: list.currentIndex = filter === "" ? Math.max(0, rowOf(control.currentName)) : 0
    }

    function take(row) {
        const name = matches.textAt(row)
        if (name === "")
            return
        popup.close()
        control.picked(name)
    }

    popup: Popup {
        objectName: "searchComboPopup"
        y: control.height
        width: Math.max(control.width, 260)
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 420)
        padding: 4
        margins: 8

        onAboutToShow: {
            field.text = ""
            list.currentIndex = Math.max(0, matches.rowOf(control.currentName))
        }
        onOpened: {
            list.positionViewAtIndex(list.currentIndex, ListView.Center)
            field.forceActiveFocus()
        }

        background: Rectangle {
            color: Theme.base
            border.width: 1
            border.color: Theme.frame
        }

        contentItem: ColumnLayout {
            spacing: 4

            TextField {
                id: field
                objectName: "searchComboField"
                Layout.fillWidth: true
                placeholderText: "Type to find"

                Keys.onUpPressed: list.decrementCurrentIndex()
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onPressed: (event) => event.accepted = list.pageKey(event.key)
                Keys.onReturnPressed: control.take(list.currentIndex)
                Keys.onEnterPressed: control.take(list.currentIndex)
                Keys.onEscapePressed: control.popup.close()
            }

            MatchList {
                id: list
                objectName: "searchComboList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: matches
                rowsShown: control.rowsShown
                namesInTheirFont: control.namesInTheirFont
                font: control.font
                onTaken: (row) => control.take(row)
            }
        }
    }
}
