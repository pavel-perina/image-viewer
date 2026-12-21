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
    property alias secondOnly: compareSplitter.secondOnly
    property alias firstLabel: compareSplitter.firstLabel
    property alias secondLabel: compareSplitter.secondLabel
    property alias showsCamera: compareSplitter.showsCamera
    property bool sharp: true
    readonly property bool showingSideBySide: comparing && sideBySide
    // The main picture lies over the other, which shows on one side of the line.
    readonly property bool overlaid: comparing && !sideBySide && otherSurface.view.status === ImageView.Ready
    // Side by side, one over the other where that shows the pictures larger, as panoramas are.
    readonly property bool stacked: showingSideBySide && stacksLarger(width, height, surface.view.imageWidth,
                                                                      surface.view.imageHeight, surface.fitMargin)
    function stacksLarger(roomWidth, roomHeight, imageWidth, imageHeight, margin) {
        return imageWidth > 0 && imageHeight > 0 && surface.view.stacksLarger(roomWidth, roomHeight, 2)
    }
    // The picture on a surround of its own with a margin around it, to judge it against; otherwise
    // it has the whole room, on the window's dark gray.
    property bool staged: false
    property color surroundColor: Theme.surroundGray
    property real margin: 0
    property real frameWidth: 0
    property color frameColor: Theme.pictureLine
    property bool shadow: false

    property alias source: surface.source
    property alias histogramEnabled: surface.histogramEnabled
    property alias wheelNavigates: surface.wheelNavigates
    property alias preparingAdjustments: surface.preparingAdjustments
    property alias otherWheelNavigates: otherSurface.wheelNavigates

    Rectangle {
        anchors.fill: parent
        visible: comparison.staged
        color: comparison.surroundColor
    }

    // The other picture, under the main one and shown left of the line, or the left half.
    ImageSurface {
        id: otherSurface
        objectName: "otherSurface"
        // Half the room less the parting of 2 pixels, or all of it under the main picture.
        width: comparison.showingSideBySide && !comparison.stacked ? surface.x - 2 : comparison.width
        height: comparison.stacked ? surface.y - 2 : comparison.height
        visible: comparison.comparing
        scrollBarsVisible: comparison.showingSideBySide
        sharp: comparison.sharp
        fitMargin: comparison.staged ? comparison.margin : 0
        frameWidth: comparison.staged ? comparison.frameWidth : 0
        frameColor: comparison.frameColor
        shadow: comparison.staged && comparison.shadow
    }

    ImageSurface {
        id: surface
        // Side by side it takes the right or the lower half.
        x: comparison.showingSideBySide && !comparison.stacked ? Math.round((comparison.width + 2) / 2) : 0
        y: comparison.stacked ? Math.round((comparison.height + 2) / 2) : 0
        width: comparison.width - x
        height: comparison.height - y
        sharp: comparison.sharp
        fitMargin: comparison.staged ? comparison.margin : 0
        frameWidth: comparison.staged ? comparison.frameWidth : 0
        frameColor: comparison.frameColor
        // Over the other picture, whose shadow lies under it at the same place, a second one would
        // darken it on this side of the line, being half transparent.
        shadow: comparison.staged && comparison.shadow && !comparison.overlaid
    }

    CompareSplitter {
        id: compareSplitter
        objectName: "compareSplitter"
        anchors.fill: parent
        first: otherSurface
        second: surface
        sideBySide: comparison.showingSideBySide
        stacked: comparison.stacked
        partingLine: !comparison.staged
        active: comparison.comparing && otherSurface.view.status === ImageView.Ready
                && surface.view.status === ImageView.Ready
                && otherSurface.view.imageWidth === surface.view.imageWidth
                && otherSurface.view.imageHeight === surface.view.imageHeight
        linked: comparison.comparing
    }
}
