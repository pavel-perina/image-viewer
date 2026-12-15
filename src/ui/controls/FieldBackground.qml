import QtQuick
import ImageViewerKit

// The upper edge casts a short shadow into the field. Light catches the lower lip.
Rectangle {
    id: field

    required property bool lightEdge
    required property bool focusRing

    implicitWidth: 140
    implicitHeight: Theme.controlHeight
    radius: Theme.controlRadius
    color: enabled ? Theme.light : Theme.buttonDisabled
    gradient: enabled && !lightEdge ? rim : null

    Gradient {
        id: rim
        GradientStop { position: 0; color: Theme.shadow }
        GradientStop { position: 0.12; color: Theme.midlight }
        GradientStop { position: 1; color: Theme.mid }
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: Theme.controlRadius - 1
        visible: field.enabled
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.shadow }
            GradientStop { position: 0.12; color: Theme.base }
            GradientStop { position: 0.87; color: Theme.base }
            GradientStop { position: 1; color: Qt.lighter(Theme.base, 1.45) }
        }
    }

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
