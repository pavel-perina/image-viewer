import QtQuick
import QtQuick.Controls
import ImageViewer

// Two pictures of the same size, one each side of a line that can be dragged: the first surface
// shows left of it and the second, on top, right of it. While active their views zoom and scroll
// together. The line stays at its place in the window, whatever the zoom. Place it over the
// second surface, with the first under it at the same place.
// Side by side, each surface is given half the room, with the first on the left or on top, and the
// line only parts them; place it over both.
Item {
    id: splitter

    required property ImageSurface first
    required property ImageSurface second
    property bool active: false
    // The views zoom and scroll together, also while one loads the next picture, so that it
    // opens at the zoom and place of the other; each view links only to a picture of its size.
    property bool linked: active
    property real position: 0.5  // of the width
    // Shows the first picture alone, as when holding a key to see the original.
    property bool firstOnly: false
    // The second picture alone, with its label; the first, held, still wins over it.
    property bool secondOnly: false
    property string firstLabel: "Before"
    property string secondLabel: "After"
    property bool sideBySide: false
    property bool stacked: false  // side by side, one over the other
    // The line hides the least of the pictures where they meet, and its grip still shows.
    property real lineOpacity: 0.5
    // Side by side on a surround the pictures are parted by the surround itself, so no line.
    property bool partingLine: true
    // Each picture's focal length and exposure under its label, for pictures of a series.
    property bool showsCamera: false
    // Where the labels end, for what goes below them.
    // Where the labels end below the top of the second picture, for what goes below them.
    readonly property real labelsBottom: secondTag.y - second.y + secondTag.height

    readonly property real lineX: sideBySide ? first.width : lineAtPosition
    readonly property real lineAtPosition: {
        const dpr = Window.window ? Window.window.devicePixelRatio : 1
        return Math.round((firstOnly ? 1 : secondOnly ? 0 : position) * width * dpr) / dpr
    }

    visible: active

    Binding { target: splitter.second; property: "clipLeft"; value: splitter.lineX; when: splitter.active && !splitter.sideBySide }
    Binding { target: splitter.first.view; property: "linkedView"; value: splitter.second.view; when: splitter.linked }
    Binding { target: splitter.second.view; property: "linkedView"; value: splitter.first.view; when: splitter.linked }

    component Tag: Label {
        padding: 4
        leftPadding: 8
        rightPadding: 8
        color: Theme.onImageBright
        background: Rectangle { color: Theme.badge; radius: 3 }
    }

    function tagText(label, camera) {
        return showsCamera && camera !== "" ? label + "\n" + camera : label
    }

    Tag {
        objectName: "compareFirstLabel"
        x: 8
        y: 8
        visible: text !== "" && (splitter.stacked || splitter.lineX > width + 16)
        text: splitter.tagText(splitter.firstLabel, splitter.first.view.cameraSummary)
    }
    Tag {
        id: secondTag
        objectName: "compareSecondLabel"
        x: splitter.width - width - 8
        y: splitter.second.y + 8
        horizontalAlignment: Text.AlignRight
        visible: text !== "" && (!splitter.firstOnly || splitter.sideBySide)
                 && (splitter.stacked || splitter.width - splitter.lineX > width + 16)
        text: splitter.tagText(splitter.secondLabel, splitter.second.view.cameraSummary)
    }

    // One over the other, a line across between them.
    Rectangle {
        objectName: "compareStackedLine"
        visible: splitter.stacked && splitter.partingLine
        y: splitter.second.y - 2
        width: splitter.width
        height: 2
        color: Theme.onImage
        opacity: splitter.lineOpacity
    }

    // The line, with a grip in the middle; it alone takes the mouse.
    Item {
        id: handle
        objectName: "compareHandle"
        visible: !splitter.firstOnly && !splitter.secondOnly && !splitter.stacked
                 && (splitter.partingLine || !splitter.sideBySide)
        enabled: !splitter.sideBySide
        x: splitter.lineX - width / 2
        width: 16
        height: splitter.height

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 2
            height: parent.height
            color: Theme.onImage
            opacity: splitter.lineOpacity
        }
        Rectangle {
            anchors.centerIn: parent
            visible: !splitter.sideBySide  // a parting, with nothing to drag
            width: 16
            height: 40
            radius: 4
            color: Theme.onImage
            border.color: Theme.onImageShade
            Column {
                anchors.centerIn: parent
                spacing: 3
                Repeater {
                    model: 3
                    Rectangle { width: 6; height: 1; color: Theme.onImageShade }
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.SplitHCursor
            preventStealing: true
            property real grab: 0
            onPressed: (mouse) => grab = mouse.x - width / 2
            onPositionChanged: (mouse) => {
                const x = handle.mapToItem(splitter, mouse.x - grab, 0).x
                splitter.position = Math.max(0, Math.min(1, x / splitter.width))
            }
            onDoubleClicked: splitter.position = 0.5
        }
    }
}
