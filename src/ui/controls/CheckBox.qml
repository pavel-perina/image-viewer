import QtQuick
import QtQuick.Templates as T
import QtQuick.Shapes
import ImageViewerKit

// A box that shows when it is off, not only when it is on: a clear edge on the colour of a
// field. On, it is filled with the accent and holds a dark tick; partly on, a dark bar.
T.CheckBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    padding: 4
    spacing: 8

    readonly property bool on: checkState !== Qt.Unchecked

    indicator: ChoiceIndicator {
        objectName: "checkBoxIndicator"
        button: control
        chosen: control.on
        radius: 3

        // The tick, when on.
        Shape {
            anchors.fill: parent
            visible: control.checkState === Qt.Checked
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: control.enabled ? Theme.base : Theme.textDisabled
                strokeWidth: 2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 3.5; startY: 8.5
                PathLine { x: 6.5; y: 11.5 }
                PathLine { x: 12.5; y: 4.5 }
            }
        }
        // The bar, when partly on.
        Rectangle {
            anchors.centerIn: parent
            width: 8
            height: 2
            radius: 1
            visible: control.checkState === Qt.PartiallyChecked
            color: control.enabled ? Theme.base : Theme.textDisabled
        }
    }

    contentItem: Text {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? Theme.text : Theme.textDisabled
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
}
