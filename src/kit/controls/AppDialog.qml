import QtQuick
import QtQuick.Controls
import ImageViewerKit

// A dialog drawn inside the main window, which the system does not decorate, so it brings its own
// frame, title bar and shadow to read as a window above the rest. With a default button, Enter
// presses it from anywhere in the dialog but another button, which it presses instead.
Dialog {
    id: dialog

    readonly property color frameColor: Theme.frame

    // Which of the standard buttons does the job: it starts in focus, filled with the accent, as
    // focus given on opening is not from the keyboard and draws no ring.
    property int defaultButton: Dialog.NoButton
    // The same for a dialog with buttons of its own in the footer: the button itself.
    property Item defaultItem: null
    // Off in a dialog that starts in a field of its own, focused in onAboutToShow.
    property bool focusDefault: true
    // A dialog may turn this on without a default.
    property bool enterPresses: defaultButton !== Dialog.NoButton || defaultItem !== null

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: Theme.dialogPadding

    function isFooterButton(item) {
        for (let parent = item; parent; parent = parent.parent) {
            if (parent === dialog.footer)
                return typeof item.click === "function"
        }
        return false
    }

    function buttonForEnter() {
        return defaultItem ? defaultItem : defaultButton !== Dialog.NoButton ? standardButton(defaultButton) : null
    }

    onOpened: {
        const button = buttonForEnter()
        if (!button)
            return
        for (let i = 0; i < footer.count; ++i)
            footer.itemAt(i).highlighted = footer.itemAt(i) === button
        if (focusDefault)
            button.forceActiveFocus()
    }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.opened && dialog.enterPresses
        autoRepeat: false  // Enter still held from the dialog before must not answer this one
        onActivated: {
            // A check box is toggled with Space, as in any dialog.
            const item = dialog.contentItem.Window.activeFocusItem
            const button = item && dialog.isFooterButton(item) ? item : dialog.buttonForEnter()
            if (!button)
                return
            // A number typed in a field counts once the field loses the keys, as on a click. That
            // may turn the button off, and then the field gets them back.
            if (button !== item)
                dialog.contentItem.forceActiveFocus()
            if (button.enabled)
                button.click()
            else if (item)
                item.forceActiveFocus()
        }
    }

    // Ours, for the style's margins: the box Qt makes itself for standardButtons is Fusion's,
    // whatever the style. standardButtons fill this one; a dialog may set a footer of its own.
    footer: DialogButtonBox {
        visible: count > 0
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    header: Rectangle {
        implicitHeight: 34
        color: Theme.raised
        radius: 4
        // Square below, where it meets the body.
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: parent.radius
            color: parent.color
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: dialog.frameColor
        }
        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: dialog.title
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
    }

    background: Item {
        // Layers growing outwards, a little darker where they overlap. No shader, so it also
        // shows on the software renderer.
        Repeater {
            model: 10
            Rectangle {
                required property int index
                readonly property int reach: 2 + index * 2
                x: -reach
                y: -reach + 4
                width: parent.width + 2 * reach
                height: parent.height + 2 * reach
                radius: 4 + reach
                color: Theme.dialogShadow
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: 4
            color: palette.window
            border.width: 1
            border.color: dialog.frameColor
        }
    }
}
