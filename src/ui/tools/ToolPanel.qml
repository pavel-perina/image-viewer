import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// What every panel of a tool is: a sheet beside the image that slides in from the right, with
// a heading, the tool's own controls, and at the bottom the buttons to apply or leave, with
// one more on the left where a tool has a use for it, such as Reset. A tool's panel derives
// from this and adds only its controls, which are laid out in a column.
Rectangle {
    id: panel

    property string title
    // In view; it slides in and out, unless the page says not to animate.
    property bool revealed: false
    property bool animated: true
    // Has been in view: what is costly to make, such as the list of the system's fonts, is made
    // then rather than with the page, at start.
    property bool shownOnce: false
    onRevealedChanged: if (revealed) shownOnce = true
    Component.onCompleted: if (revealed) shownOnce = true
    // Whether it ends in buttons at all: a tool that changes nothing has none.
    property bool buttons: true
    property string applyText: "Apply"
    property bool applyEnabled: true
    // The name the apply button is found by.
    property string applyName
    // The button on the left; none while this is empty.
    property string extraText
    // Whether the controls take all the height, as a list does; otherwise they keep to the top.
    property bool fills: false

    signal applyRequested()
    signal cancelRequested()
    signal extraRequested()
    // Enter in a field took its value, and the keys can go back to the image.
    signal doneEditing()

    // A field has the keys, so Enter is its own rather than the tool's.
    readonly property bool editing: {
        for (let item = Window.activeFocusItem; item; item = item.parent) {
            if (item === panel)
                return true
        }
        return false
    }

    default property alias content: column.data

    width: Theme.panelWidth
    color: Theme.panel
    anchors.top: parent ? parent.top : undefined
    anchors.bottom: parent ? parent.bottom : undefined
    // How far it is in, from 0 to 1. The slide animates this rather than x, so that resizing
    // the window moves the panel with the edge at once: animating x made a hidden panel trail
    // the edge into view while the window grew.
    property real shown: revealed ? 1 : 0
    Behavior on shown {
        enabled: panel.animated
        NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
    }
    x: parent ? parent.width - width * shown : 0
    visible: shown > 0

    // Keeps the mouse from reaching the image underneath.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: (wheel) => wheel.accepted = true
    }

    // The right margin is left to the scroll bar, which sits in it; the heading and the buttons
    // keep it themselves.
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.panelMargin
        anchors.rightMargin: 0
        spacing: Theme.panelSpacing

        Label {
            Layout.rightMargin: Theme.panelMargin
            text: panel.title
            font.bold: true
            font.pointSize: Theme.titleSize
        }

        // The controls scroll when the window is too low for them, between the heading and the
        // buttons, which stay. A panel that fills takes the height given and scrolls within.
        AppScrollArea {
            id: scroller
            objectName: "toolPanelScroller"
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                id: column
                // The scroll bar takes the margin, so the width is the same whether it scrolls
                // or not. Were it narrower while scrolling, a column of wrapped text that only
                // just fits could keep switching between the two widths, laid out anew each frame.
                width: scroller.availableWidth
                height: panel.fills ? scroller.height : implicitHeight
                spacing: Theme.panelSpacing
            }

        }

        RowLayout {
            Layout.fillWidth: true
            Layout.rightMargin: Theme.panelMargin
            visible: panel.buttons
            Button {
                focusPolicy: Qt.NoFocus
                visible: panel.extraText !== ""
                text: panel.extraText
                onClicked: panel.extraRequested()
            }
            Item { Layout.fillWidth: true }
            Button {
                text: "Cancel"
                onClicked: panel.cancelRequested()
            }
            Button {
                objectName: panel.applyName
                text: panel.applyText
                highlighted: true
                enabled: panel.applyEnabled
                onClicked: panel.applyRequested()
            }
        }
    }
}
