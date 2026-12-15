import QtQuick
import QtQuick.Templates as T
import ImageViewerKit

// At 16 px a shaded outline can lose its upper edge. Keep it solid and shade
// only the surface inside, leaving the tick, bar or dot to the control.
Rectangle {
    id: mark

    required property T.AbstractButton button
    required property bool chosen

    implicitWidth: 16
    implicitHeight: 16
    x: button.text ? (button.mirrored ? button.width - width - button.rightPadding : button.leftPadding)
                   : button.leftPadding + (button.availableWidth - width) / 2
    y: button.topPadding + (button.availableHeight - height) / 2
    color: !enabled ? Theme.buttonDisabled : chosen ? Theme.accent : Theme.base
    border.width: chosen && enabled ? 0 : 1
    border.color: !enabled ? Theme.textDisabled : button.hovered ? Theme.text : Theme.choiceEdge

    Rectangle {
        anchors.fill: parent
        anchors.margins: mark.border.width
        radius: mark.radius - anchors.margins
        visible: mark.enabled
        gradient: Gradient {
            GradientStop { position: 0; color: mark.chosen ? Theme.withAlpha(Theme.text, 0.35) : Theme.shadow }
            GradientStop { position: 0.43; color: mark.chosen ? Theme.accent : Theme.base }
            GradientStop {
                position: 1
                color: mark.chosen ? Theme.withAlpha(Theme.shadow, 0.16) : Theme.withAlpha(Theme.text, 0.05)
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -2
        radius: mark.radius + 2
        visible: mark.button.visualFocus
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
    }
}
