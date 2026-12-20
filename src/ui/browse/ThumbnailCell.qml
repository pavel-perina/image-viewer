import QtQuick
import QtQuick.Controls
import ImageViewer

// What one picture looks like in a grid or list of thumbnails: the thumbnail, its name under
// it, and the highlight when it is chosen. Whoever uses it adds taps and drags as children.
// For a thumbnail size w × h, the cell is w + 2 × Theme.thumbnailPadding wide and
// h + Theme.thumbnailPadding + Theme.thumbnailNameHeight high.
Item {
    id: cell

    property string name
    property string marked      // the name with what a filter matched marked, or empty
    property string thumbnail   // an image://thumbnails/ address, from the model
    property string badge       // what there is beside the picture, such as "RAW +1", or empty
    property var files: []      // the names of all the photo's files, for the badge's tip
    property bool selected
    property bool current       // framed, as the image shown large, chosen or not
    property bool keysHere: true  // the list has the keys; paler highlight while not
    // The thumbnail, for whoever wants a picture of it, such as a drag.
    readonly property alias thumbnailImage: thumbnailImage
    // Where the thumbnail is fitted, centred.
    readonly property alias pictureArea: thumbnailArea

    signal failed()  // the thumbnail could not be made

    SelectionBackground {
        anchors.fill: parent
        anchors.margins: 2
        selected: cell.selected
        focused: cell.keysHere
        subtle: true
    }

    Rectangle {
        anchors.fill: parent
        // Both states stay visible: selection outside, the current image just inside.
        anchors.margins: cell.selected ? 5 : 2
        visible: cell.current
        radius: Theme.controlRadius - 1
        color: "transparent"
        border.width: 2
        border.color: Theme.onImageBright
    }

    Item {
        id: thumbnailArea
        anchors.fill: parent
        anchors.margins: Theme.thumbnailPadding
        anchors.bottomMargin: Theme.thumbnailNameHeight

        // Made at the size it is shown, one pixel for one, so nothing filters it again.
        // Centring rounds to whole pixels, which keeps that exact.
        Image {
            id: thumbnailImage
            objectName: "thumbnailImage"
            anchors.centerIn: parent
            asynchronous: true
            // From the cell, as the area has no size yet when this starts loading.
            sourceSize: Qt.size(Math.max(1, cell.width - 2 * Theme.thumbnailPadding),
                                Math.max(1, cell.height - Theme.thumbnailPadding - Theme.thumbnailNameHeight))
            source: cell.thumbnail
            onStatusChanged: if (status === Image.Error) cell.failed()
        }
    }

    Label {
        anchors.centerIn: thumbnailArea
        objectName: "thumbnailFailure"
        visible: thumbnailImage.status === Image.Error
        text: visible ? ThumbnailStore.failureText(cell.thumbnail) : ""
    }

    // In the corner of the cell rather than of the picture, so that badges line up from one to the next.
    Rectangle {
        objectName: "thumbnailBadge"
        visible: cell.badge !== ""
        anchors.right: thumbnailArea.right
        anchors.top: thumbnailArea.top
        width: badgeText.implicitWidth + 8
        height: badgeText.implicitHeight + 2
        radius: Theme.controlRadius - 1
        color: Theme.badge

        Label {
            id: badgeText
            anchors.centerIn: parent
            text: cell.badge
            color: Theme.onImage
            font.pointSize: Theme.smallSize
        }
        HoverHandler { id: badgeHover }
        ToolTip.visible: badgeHover.hovered
        ToolTip.delay: 600
        ToolTip.text: cell.files.join("\n")
    }

    Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 6
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
        // Plain text unless a filter marks it, as styled text costs more to lay out.
        textFormat: cell.marked !== "" ? Text.StyledText : Text.PlainText
        text: cell.marked !== "" ? cell.marked : cell.name
    }
}
