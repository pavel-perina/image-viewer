import QtQuick
import QtQuick.Templates as T
import ImageViewerKit

// The inside of the groove spans exactly the path of the handle centre.
// Keep the bevel outside it so it never shades a colour ramp.
Item {
    id: groove

    required property T.Slider control
    required property int thickness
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
        gradient: Gradient {
            orientation: groove.horizontal ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0; color: Theme.shadow }
            GradientStop { position: 0.65; color: Theme.dark }
            GradientStop { position: 1; color: Theme.mid }
        }
    }
}
