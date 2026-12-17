import QtQuick
import ImageViewerKit

// What text, combo and spin boxes stand on, so that they look alike: base, an edge in mid that
// lightens under the mouse, and the accent's ring for keyboard focus, outside the edge.
Rectangle {
    id: field

    required property bool lightEdge
    required property bool focusRing

    implicitWidth: 140
    implicitHeight: Theme.controlHeight
    radius: Theme.controlRadius
    color: enabled ? Theme.base : Theme.buttonDisabled
    border.width: 1
    border.color: !enabled ? Theme.buttonDisabled : lightEdge ? Theme.light : Theme.mid

    Rectangle {
        anchors.fill: parent
        anchors.margins: -2
        radius: Theme.controlRadius + 2
        visible: field.focusRing
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
    }
}
