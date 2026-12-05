import QtQuick
import QtQuick.Controls
import ImageViewerKit

// A menu item that also shows its action's shortcut, a little dimmer, at the right, or the keys
// given where what it does is reached by keys elsewhere, as in a list that takes them itself.
MenuItem {
    id: item

    // Shown only; unlike an action's shortcut, they do nothing.
    property string keys: ""
    readonly property string shortcutText: action ? KeyNames.text(action.shortcut) : KeyNames.text(keys)

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding + (shortcutText ? shortcutLabel.implicitWidth + 32 : 0))

    Label {
        id: shortcutLabel
        objectName: "shortcutText"
        anchors.right: parent.right
        anchors.rightMargin: item.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        visible: text !== ""
        text: item.shortcutText
        color: item.highlighted ? palette.highlightedText : palette.windowText
        opacity: item.enabled ? 0.55 : 0.3
    }
}
