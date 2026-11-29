pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import ImageViewerKit

// The names a FuzzyListModel lets through, best first, with the letters matched in bold and
// underlined, and the one marked as the current item. For a field that keeps the keys and moves
// the mark from there (SearchCombo, SuggestField); a click takes a row.
ListView {
    id: list

    // Rows shown at most before the list scrolls.
    property int rowsShown: 12
    // Each name drawn in the font of that name, for a list of font families.
    property bool namesInTheirFont: false
    // The font of the names otherwise, the field's.
    property font font: Qt.application.font
    readonly property int rowHeight: 26

    // A row was clicked.
    signal taken(int row)

    // Page Up and Page Down, passed on by the field that has the keys. Returns whether the key
    // was one of them.
    function pageKey(key) {
        const page = Math.max(1, Math.floor(height / rowHeight) - 1)
        if (key === Qt.Key_PageDown)
            currentIndex = Math.min(count - 1, currentIndex + page)
        else if (key === Qt.Key_PageUp)
            currentIndex = Math.max(0, currentIndex - page)
        else
            return false
        return true
    }

    implicitHeight: Math.min(count, rowsShown) * rowHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    highlightMoveDuration: 0
    ScrollBar.vertical: AppScrollBar {}

    Label {
        anchors.centerIn: parent
        visible: list.count === 0
        text: "Nothing fits"
        color: Theme.textMuted
    }

    delegate: Rectangle {
        id: row
        required property int index
        required property string text
        required property string marked
        readonly property bool current: ListView.isCurrentItem

        width: ListView.view.width
        height: list.rowHeight
        radius: 2
        color: current ? Theme.highlight : rowHover.hovered ? Theme.hover : "transparent"

        Label {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            textFormat: Text.StyledText
            text: row.marked
            color: row.current ? Theme.highlightedText : Theme.text
            font.family: list.namesInTheirFont ? row.text : list.font.family
        }
        HoverHandler { id: rowHover }
        MouseArea {
            anchors.fill: parent
            onClicked: list.taken(row.index)
        }
    }
}
