import QtQuick
import QtQuick.Controls
import ImageViewerKit

// A short message over the content: a frame and a filled icon in the colour of its kind on the
// dark ground of a bubble, so that it shows on any picture without shouting. One at a time: a new
// one takes the place of the last and starts its time again. It goes after a time that grows with
// its length, waits while the mouse is over it, and goes at once when clicked.
Control {
    id: notice

    property string kind: "info"  // info, warning or error
    property string text
    property real maxTextWidth: 480
    // In milliseconds: long enough to read, the longer the text the longer.
    property int duration: Math.max(6000, 4000 + 60 * text.length)
    readonly property color kindColor: kind === "error" ? Theme.danger : kind === "warning" ? Theme.warning : Theme.accent

    function show(newKind, newText) {
        kind = newKind
        text = newText
        timer.restart()
    }
    function hide() { text = "" }

    visible: text !== ""
    hoverEnabled: true
    padding: 8
    rightPadding: 12

    background: Rectangle {
        color: Theme.bubble
        radius: Theme.controlRadius
        border.width: 1
        border.color: notice.kindColor
    }
    contentItem: Row {
        spacing: 8
        // Filled, as in a message box, with the sign cut out of it.
        ThemedIcon {
            objectName: "noticeIcon"
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 20
            implicitHeight: 20
            name: "message-" + notice.kind
            ink: notice.kind === "error" ? Theme.dangerFill : notice.kind === "warning" ? Theme.warningFill : Theme.accent
        }
        Label {
            objectName: "noticeText"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, notice.maxTextWidth)
            text: notice.text
            textFormat: Text.PlainText
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.onImageBright
        }
    }

    Timer {
        id: timer
        interval: notice.duration
        running: notice.visible && !notice.hovered
        onTriggered: notice.hide()
    }
    TapHandler { onTapped: notice.hide() }
}
