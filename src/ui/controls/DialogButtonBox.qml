import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import ImageViewerKit

// A dialog's buttons, as many dialogs have them below their content. Fusion kept them 6 pixels
// from the window's edge, under content kept 16 from it, so they sat cramped in the corner. Here
// they keep the dialog's margin at the sides and below; above, the content's own margin parts
// them from it. A box laid out inside the content sets its padding to 0.
T.DialogButtonBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    spacing: Theme.panelSpacing
    padding: Theme.dialogPadding
    topPadding: 0  // as a footer, which is all the program uses
    alignment: Qt.AlignRight

    delegate: Button { }

    contentItem: ListView {
        implicitWidth: contentWidth
        implicitHeight: Theme.controlHeight
        model: control.contentModel
        spacing: control.spacing
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        snapMode: ListView.SnapToItem
    }

    background: Item { }
}
