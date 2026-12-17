import QtQuick
import QtQuick.Templates as T
import ImageViewerKit

// The track of a slider, ordinary or of colours: its inside spans exactly the path of the handle's
// centre, so the handle reaches both ends and the colour under its centre is its value. A 1 px
// edge lies outside it, so that it never covers a colour ramp. Put the inside in it.
Item {
    id: groove

    required property T.Slider control
    required property int thickness  // with the edge
    readonly property bool horizontal: control.horizontal

    implicitWidth: horizontal ? 200 : 16
    implicitHeight: horizontal ? 16 : 200
    width: horizontal ? Math.max(0, control.availableWidth - control.handle.width) : thickness - 2
    height: horizontal ? thickness - 2 : Math.max(0, control.availableHeight - control.handle.height)
    x: control.leftPadding + (control.availableWidth - width) / 2
    y: control.topPadding + (control.availableHeight - height) / 2

    Rectangle {
        anchors.fill: parent
        anchors.margins: -1
        radius: groove.thickness / 2
        color: Theme.dark
    }
}
