import QtQuick
import QtQuick.Controls
import ImageViewer

// What the picture being edited is shown on: the surround, from a menu, and the line and the shadow
// around it. One group of the bar while editing, apart from how pictures are compared. The target
// has the properties surround ("room", "black", "gray" or "white"), frameWidth and frameShadow.
Row {
    id: group

    required property QtObject target
    // How wide the line around the picture is when turned on here.
    property int lineWidth: 1

    spacing: 0

    IconButton {
        id: surroundButton
        objectName: "surroundButton"
        text: "Surround"
        iconName: "surround"
        focusPolicy: Qt.NoFocus
        checked: menu.visible
        onClicked: menu.open()

        AppMenu {
            id: menu
            y: surroundButton.height
            AppMenuItem {
                objectName: "surround-room"
                text: "&Whole Room"
                checkable: true
                autoExclusive: true  // one surround at a time, so shown as radio buttons
                checked: group.target.surround === "room"
                onTriggered: group.target.surround = "room"
            }
            AppMenuItem {
                objectName: "surround-black"
                text: "&Black"
                checkable: true
                autoExclusive: true  // one surround at a time, so shown as radio buttons
                checked: group.target.surround === "black"
                onTriggered: group.target.surround = "black"
            }
            AppMenuItem {
                objectName: "surround-gray"
                text: "&Middle Gray"
                checkable: true
                autoExclusive: true  // one surround at a time, so shown as radio buttons
                checked: group.target.surround === "gray"
                onTriggered: group.target.surround = "gray"
            }
            AppMenuItem {
                objectName: "surround-white"
                text: "W&hite"
                checkable: true
                autoExclusive: true  // one surround at a time, so shown as radio buttons
                checked: group.target.surround === "white"
                onTriggered: group.target.surround = "white"
            }
        }
    }
    IconButton {
        objectName: "pictureLineButton"
        text: "Line Around the Picture"
        iconName: "picture-line"
        checkable: true
        checked: group.target.frameWidth > 0
        enabled: group.target.surround !== "room"
        focusPolicy: Qt.NoFocus
        onClicked: group.target.frameWidth = checked ? group.lineWidth : 0
    }
    IconButton {
        objectName: "pictureShadowButton"
        text: "Shadow"
        iconName: "picture-shadow"
        checkable: true
        checked: group.target.frameShadow
        enabled: group.target.surround !== "room"
        focusPolicy: Qt.NoFocus
        onClicked: group.target.frameShadow = checked
    }
}
