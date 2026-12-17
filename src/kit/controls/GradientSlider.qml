import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewerKit

// A slider whose track shows the colours it passes through, as stops of {colour, outside}
// from ColorChoice, with what sRGB cannot show hatched; and a number box beside it.
RowLayout {
    id: row

    required property string label
    property var stops: []
    property real value: 0
    property real from: 0
    property real to: 255
    property real stepSize: 1
    property int decimals: 0
    // The name the number box is found by; the slider is found by it with "Slider" added.
    property string boxName

    // The user set a value, by the slider or the box.
    signal modified(real value)

    spacing: Theme.panelSpacing

    Label {
        text: row.label
        Layout.preferredWidth: 14
    }
    Slider {
        id: slider
        objectName: row.boxName + "Slider"
        Layout.fillWidth: true
        from: row.from
        to: row.to
        stepSize: row.stepSize
        value: row.value
        onMoved: row.modified(value)
        // Rounded like an ordinary slider's track, and as long as the handle's path.
        background: SliderGroove {
            control: slider
            implicitWidth: 160
            thickness: 8

            ColorRamp {
                id: ramp
                anchors.fill: parent
                radius: height / 2
                stops: row.stops
                hatch: Theme.rampHatch
                opacity: slider.enabled ? 1 : 0.45
                transform: Scale {
                    origin.x: ramp.width / 2
                    xScale: slider.mirrored ? -1 : 1
                }
            }
        }
    }
    DecimalSpinBox {
        objectName: row.boxName
        Layout.preferredWidth: 96
        decimals: row.decimals
        realFrom: row.from
        realTo: row.to
        realStepSize: row.stepSize
        realValue: row.value
        onRealValueModified: (value) => row.modified(value)
    }
}
