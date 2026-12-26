pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// The options of the format chosen in Save As, remembered per format, and what to do with the
// metadata. Accepting starts the save.
AppDialog {
    id: dialog
    objectName: "saveOptionsDialog"

    required property BrowseContext context
    property string source
    property int page: 0
    property var edited  // ImageView.editedImage, saved instead of the page of the file if set
    property string target
    property string format  // as BrowseContext.saveFormat gives it

    title: "Save As " + ({jpeg: "JPEG", png: "PNG", tiff: "TIFF", webp: "WebP", avif: "AVIF", jxl: "JPEG XL"}[format] ?? "")
    width: Math.min(460, parent.width - 32)
    standardButtons: Dialog.Save | Dialog.Cancel
    defaultButton: Dialog.Save

    function options() { return panel.options() }

    // The options last chosen for a format, for saving without asking.
    function storedOptions(format) { return panel.storedOptions(format) }

    onAboutToShow: panel.load()
    onAccepted: {
        panel.remember()
        context.saveAs(source, page, target, options(), edited)
        edited = undefined  // the edited picture, at full size, is not kept here
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: dialog.target.substring(dialog.target.lastIndexOf("/") + 1)
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }

        SaveOptionsPanel {
            id: panel
            Layout.fillWidth: true
            format: dialog.format
            category: "SaveAs"
        }

        Label {
            objectName: "recompressNote"
            Layout.fillWidth: true
            visible: dialog.format === "jpeg" && dialog.context.allJpeg([dialog.source])
            wrapMode: Text.Wrap
            text: "Saving a JPEG as JPEG compresses it again and loses a little quality each time."
                  + (dialog.edited ? "" : " To rotate or flip without loss, use Lossless JPEG in the Edit menu.")
        }
    }
}
