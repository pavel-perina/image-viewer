import QtQuick
import ImageViewerKit

// The track of a slider that shows the colours it passes through, as stops of {colour, outside}
// with what sRGB cannot show hatched: rounded like an ordinary slider's track, and as long as the
// handle's path, so the colour under the handle's centre is its value.
SliderGroove {
    id: track

    property var stops: []

    implicitWidth: 160
    thickness: 8

    ColorRamp {
        id: ramp
        anchors.fill: parent
        radius: height / 2
        stops: track.stops
        hatch: Theme.rampHatch
        opacity: track.control.enabled ? 1 : 0.45
        transform: Scale {
            origin.x: ramp.width / 2
            xScale: track.control.mirrored ? -1 : 1
        }
    }
}
