import QtQuick
import QtQuick.Templates as T
import ImageViewerKit

// The accent rings the light handle on hover and fills it while pressed.
// A colour slider replaces the track and keeps the same handle.
T.Slider {
    id: slider

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitHandleWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitHandleHeight + topPadding + bottomPadding)

    padding: 4
    hoverEnabled: true

    handle: Rectangle {
        x: slider.leftPadding + (slider.horizontal ? slider.visualPosition * (slider.availableWidth - width)
                                                     : (slider.availableWidth - width) / 2)
        y: slider.topPadding + (slider.horizontal ? (slider.availableHeight - height) / 2
                                                    : slider.visualPosition * (slider.availableHeight - height))
        implicitWidth: 16
        implicitHeight: 16
        radius: width / 2
        antialiasing: true
        color: !slider.enabled ? Theme.buttonDisabled
               : slider.pressed || slider.hovered ? Theme.accent : Theme.shadow

        Rectangle {
            id: disc
            anchors.fill: parent
            anchors.margins: slider.enabled && slider.hovered && !slider.pressed ? 2 : 1
            radius: width / 2
            antialiasing: true
            readonly property color face: !slider.enabled ? Theme.textDisabled
                                          : slider.pressed ? Theme.accent : Theme.text
            readonly property bool raised: slider.enabled && !slider.pressed
            gradient: Gradient {
                GradientStop { position: 0; color: disc.raised ? Qt.lighter(disc.face, 1.12) : disc.face }
                GradientStop { position: 0.42; color: disc.face }
                GradientStop { position: 0.85; color: disc.raised ? Qt.darker(disc.face, 1.20) : disc.face }
                GradientStop { position: 1; color: disc.raised ? Qt.darker(disc.face, 1.48) : disc.face }
            }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: width / 2
            antialiasing: true
            visible: slider.visualFocus
            color: "transparent"
            border.width: 2
            border.color: Theme.accent
        }
    }

    background: SliderGroove {
        id: groove
        control: slider
        thickness: 6

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Theme.base
        }
        // Filled from the minimum to the centre of the handle: from the left, from the right when
        // mirrored, or up from the bottom.
        Rectangle {
            width: parent.width * (groove.horizontal ? slider.position : 1)
            height: parent.height * (groove.horizontal ? 1 : slider.position)
            x: groove.horizontal && slider.mirrored ? parent.width - width : 0
            y: parent.height - height
            radius: groove.horizontal ? height / 2 : width / 2
            color: slider.enabled ? Theme.accent : Theme.textDisabled
        }
    }
}
