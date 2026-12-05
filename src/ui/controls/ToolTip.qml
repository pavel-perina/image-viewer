import QtQuick
import QtQuick.Templates as T

// A tip as Fusion draws it, but its words wrapped into lines of about 60 characters, a length
// comfortable to read: a tip the width of the window, as Fusion's could be, was a sentence read
// along one long line. A short tip keeps its own width. The width follows the font, so it grows
// with the text size and the screen's scale.
T.ToolTip {
    id: control

    // About 60 characters of the tip's font, in its average width.
    readonly property real lineWidth: Math.round(metrics.averageCharacterWidth * 60)

    FontMetrics {
        id: metrics
        font: control.font
    }

    x: parent ? (parent.width - implicitWidth) / 2 : 0
    y: -implicitHeight - 3

    implicitWidth: Math.min(lineWidth + leftPadding + rightPadding,
                            Math.max(implicitBackgroundWidth + leftInset + rightInset,
                                     implicitContentWidth + leftPadding + rightPadding))
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    margins: 6
    padding: 6

    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    contentItem: Text {
        text: control.text
        font: control.font
        // A path or another long word with no space in it is broken anywhere.
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        color: control.palette.toolTipText
    }

    background: Rectangle {
        color: control.palette.toolTipBase
        border.color: control.palette.toolTipText

        Rectangle {
            z: -1
            x: 1
            y: 1
            width: parent.width
            height: parent.height
            color: control.palette.shadow
            opacity: 0.5
        }
    }
}
