import QtQuick
import ImageViewer

// The picture, and a second one to compare it with: over each other on either side of a line, or
// side by side. The same for before and after editing and for comparing files; what is shown on
// the second, and when, is for the page to say. Fill the room the picture has.
Item {
    id: comparison

    // The picture shown, which tools draw on, and the one it is compared with.
    readonly property alias main: surface
    readonly property alias other: otherSurface
    readonly property alias splitter: compareSplitter
    // Whether the second picture is shown at all, and how.
    property bool comparing: false
    property bool sideBySide: false
    // Shows the first picture alone, as when holding a key to see the original.
    property alias firstOnly: compareSplitter.firstOnly
    property alias firstLabel: compareSplitter.firstLabel
    property alias secondLabel: compareSplitter.secondLabel
    property alias showsCamera: compareSplitter.showsCamera
    property bool sharp: true
    readonly property bool showingSideBySide: comparing && sideBySide

    property alias source: surface.source
    property alias histogramEnabled: surface.histogramEnabled
    property alias wheelNavigates: surface.wheelNavigates
    property alias preparingAdjustments: surface.preparingAdjustments
    property alias otherWheelNavigates: otherSurface.wheelNavigates

    // The other picture, under the main one and shown left of the line, or the left half.
    ImageSurface {
        id: otherSurface
        objectName: "otherSurface"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: comparison.showingSideBySide ? surface.x - 2 : comparison.width
        visible: comparison.comparing
        scrollBarsVisible: comparison.showingSideBySide
        sharp: comparison.sharp
    }

    ImageSurface {
        id: surface
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        // Side by side it takes the right half, less half of the parting of 2 pixels.
        x: comparison.showingSideBySide ? Math.round((comparison.width + 2) / 2) : 0
        width: comparison.width - x
        sharp: comparison.sharp
    }

    CompareSplitter {
        id: compareSplitter
        objectName: "compareSplitter"
        anchors.fill: parent
        first: otherSurface
        second: surface
        sideBySide: comparison.showingSideBySide
        active: comparison.comparing && otherSurface.view.status === ImageView.Ready
                && surface.view.status === ImageView.Ready
                && otherSurface.view.imageWidth === surface.view.imageWidth
                && otherSurface.view.imageHeight === surface.view.imageHeight
        linked: comparison.comparing
    }
}
