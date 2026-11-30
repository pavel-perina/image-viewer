pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewerKit

// Every command of a menu bar, found by typing a few letters of its name, its menus or its
// keywords, and run with Enter: a command palette. Each row shows the command, the menus it is in
// and its shortcut; one that cannot run now is shown greyed and does nothing. Up and Down move,
// Escape closes. It reads a hidden menu bar as well, so it also serves in full screen.
AppDialog {
    id: palette

    // The MenuBar whose commands it lists, read again each time it opens.
    property alias menuBar: commands.menuBar

    // Runs a row's command once the palette has closed, so that a command opening a dialog or
    // moving the focus finds the window as it was before the palette.
    function run(row) {
        if (row < 0 || row >= list.count || !list.itemAtIndex(row) || !list.itemAtIndex(row).available)
            return
        close()
        Qt.callLater(() => commands.trigger(row))
    }

    width: Math.min(560, parent ? parent.width - 2 * Theme.dialogPadding : 560)
    anchors.centerIn: undefined
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: Theme.dialogPadding * 3
    padding: Theme.paneInset * 2
    header: null
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Item {}  // no scrim: it is a quick look-up, not a question

    onAboutToShow: {
        field.text = ""
        commands.refresh()
        list.currentIndex = 0
    }
    onOpened: field.forceActiveFocus()

    CommandList {
        id: commands
        filter: field.text
        onModelReset: list.currentIndex = 0
    }

    contentItem: ColumnLayout {
        spacing: Theme.paneInset

        TextField {
            id: field
            objectName: "commandPaletteField"
            Layout.fillWidth: true
            placeholderText: "Type a command"
            Keys.onUpPressed: list.decrementCurrentIndex()
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onPressed: (event) => event.accepted = list.pageKey(event.key)
            Keys.onReturnPressed: palette.run(list.currentIndex)
            Keys.onEnterPressed: palette.run(list.currentIndex)
        }

        MatchList {
            id: list
            objectName: "commandPaletteList"
            Layout.fillWidth: true
            model: commands
            rowsShown: 14
            onTaken: (row) => palette.run(row)

            delegate: Rectangle {
                id: row
                required property int index
                required property string marked
                required property string path
                required property string shortcut
                required property bool available
                required property bool toggles
                required property bool on
                readonly property bool current: ListView.isCurrentItem
                readonly property color ink: current ? Theme.highlightedText : available ? Theme.text : Theme.textDisabled

                width: ListView.view.width
                height: list.rowHeight
                radius: 2
                color: current ? Theme.highlight : rowHover.hovered ? Theme.hover : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.rightMargin: 8
                    spacing: 8

                    Label {
                        Layout.preferredWidth: Theme.menuMarkWidth
                        horizontalAlignment: Text.AlignHCenter
                        text: row.toggles && row.on ? "✓" : ""
                        color: row.ink
                    }
                    Label {
                        textFormat: Text.StyledText
                        text: row.marked
                        color: row.ink
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.path
                        elide: Text.ElideRight
                        font.pointSize: Theme.smallSize
                        color: row.current ? Theme.highlightedText : Theme.textMuted
                    }
                    Label {
                        text: row.shortcut
                        color: row.current ? Theme.highlightedText : Theme.textMuted
                    }
                }
                HoverHandler { id: rowHover }
                MouseArea {
                    anchors.fill: parent
                    onClicked: palette.run(row.index)
                }
            }
        }
    }
}
