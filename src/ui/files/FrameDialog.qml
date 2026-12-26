pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// Up to three frames around the image, outer first, each a width and a colour, then a shadow
// on white or on transparency. Applied as an edit, so it can be undone.
AppDialog {
    id: dialog
    objectName: "frameDialog"

    required property ImageView view

    readonly property size framed: visible ? view.framedSize(FrameSettings.look) : Qt.size(0, 0)
    readonly property string problem: visible ? view.frameProblem(FrameSettings.look) : ""

    title: "Frame"
    width: Math.min(420, parent.width - 32)
    standardButtons: Dialog.Ok | Dialog.Cancel

    onAccepted: {
        if (problem === "")
            view.frameImage(FrameSettings.look)
    }

    component FrameRow: RowLayout {
        id: frameRow
        required property string label
        required property string name
        property int value
        property color colour
        signal widthSet(int value)
        signal colourSet(color colour)
        Layout.fillWidth: true
        spacing: Theme.panelSpacing
        Label { text: frameRow.label; Layout.fillWidth: true }
        SpinBox {
            objectName: frameRow.name + "Width"
            editable: true
            from: 0
            to: 1000
            value: frameRow.value
            onValueModified: frameRow.widthSet(value)
        }
        ColorField {
            objectName: frameRow.name + "Colour"
            Layout.preferredWidth: 120
            colour: frameRow.colour
            onPicked: (colour) => frameRow.colourSet(colour)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.panelSpacing

        Label {
            text: "Widths in pixels; 0 leaves a frame out."
            color: Theme.textMuted
        }
        FrameRow {
            label: "Outer"; name: "frameOuter"
            value: FrameSettings.outerWidth; colour: FrameSettings.outerColour
            onWidthSet: (value) => FrameSettings.outerWidth = value
            onColourSet: (colour) => FrameSettings.outerColour = colour
        }
        FrameRow {
            label: "Middle"; name: "frameMiddle"
            value: FrameSettings.middleWidth; colour: FrameSettings.middleColour
            onWidthSet: (value) => FrameSettings.middleWidth = value
            onColourSet: (colour) => FrameSettings.middleColour = colour
        }
        FrameRow {
            label: "Inner"; name: "frameInner"
            value: FrameSettings.innerWidth; colour: FrameSettings.innerColour
            onWidthSet: (value) => FrameSettings.innerWidth = value
            onColourSet: (colour) => FrameSettings.innerColour = colour
        }
        NumberRow {
            label: "Shadow"
            boxName: "frameShadow"
            to: 100
            value: FrameSettings.shadow
            onModified: (value) => FrameSettings.shadow = value
        }
        RowLayout {
            Layout.fillWidth: true
            enabled: FrameSettings.shadow > 0
            Label { text: "Background"; Layout.fillWidth: true }
            ComboBox {
                objectName: "frameBackground"
                model: ["White", "Transparent"]
                currentIndex: FrameSettings.transparent ? 1 : 0
                onActivated: (index) => FrameSettings.transparent = index === 1
            }
        }
        Label {
            objectName: "frameResult"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: dialog.problem ? Theme.danger : Theme.textMuted
            text: dialog.problem ? dialog.problem
                  : "Now " + dialog.view.imageWidth + " × " + dialog.view.imageHeight
                    + ", framed " + dialog.framed.width + " × " + dialog.framed.height + " pixels"
        }
    }

    Component.onCompleted: standardButton(Dialog.Ok).enabled = Qt.binding(() => dialog.problem === "")
}
