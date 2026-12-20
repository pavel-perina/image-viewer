import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// How the program acts, as a matter of habit rather than of looks.
SettingsPage {
    id: page
    required property SettingsDraft draft

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.panelSpacing * 2
        Label { text: "Behaviour"; font.pointSize: Theme.titleSize }
        Label {
            Layout.fillWidth: true
            text: "How the program responds, to suit your habits."
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.panelSpacing
            Label { text: "Esc in the viewer"; Layout.preferredWidth: 144 }
            ComboBox {
                objectName: "escapeChoice"
                Layout.fillWidth: true
                model: [ {label: "Depends on how it was started", choice: "auto"},
                         {label: "Goes back to the browser", choice: "browser"},
                         {label: "Closes the window", choice: "close"} ]
                textRole: "label"
                currentIndex: model.findIndex(item => item.choice === page.draft.escapeAction)
                onActivated: index => page.draft.escapeAction = model[index].choice
                Accessible.name: "Esc in the viewer"
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 144 + Theme.panelSpacing
            text: "Started on a picture, as from a file manager, Esc closes the window until you go to the browser; "
                  + "otherwise it goes back to the browser. Esc first ends a tool or full screen, and closing asks about unsaved edits."
            visible: page.draft.escapeAction === "auto"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        CheckBox {
            objectName: "confirmExitCheck"
            text: "Confirm exit"
            checked: page.draft.confirmExit
            onToggled: page.draft.confirmExit = checked
        }
        CheckBox {
            objectName: "keepOriginalsCheck"
            text: "Keep the original of a file changed in place"
            checked: page.draft.keepOriginals
            onToggled: page.draft.keepOriginals = checked
        }
        Label {
            Layout.fillWidth: true
            text: "Before a lossless rotation or a metadata edit, the file as it was stays beside it as "
                  + "photo.jpg_original, the name exiftool uses. The first one is kept, so it remains the file as it came."
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        CheckBox {
            objectName: "joinRawAndJpegCheck"
            text: "Group RAW and JPEG"
            checked: page.draft.joinRawAndJpeg
            onToggled: page.draft.joinRawAndJpeg = checked
        }
        Label {
            Layout.fillWidth: true
            text: "A camera RAW and the JPEG of the same name are one photo: shown once, by the JPEG, and copied, "
                  + "moved, renamed and deleted together. Also in the View menu."
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
    }
}
