pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

AppDialog {
    id: dialog

    required property BrowseContext context
    required property var guard
    property var paths: []
    property int page: 0
    property int operation: BrowseContext.ChangeTimeZone
    property var rows: []
    property int changedCount: 0
    // A check asked for while another file job runs; it starts when that job ends.
    property bool pending: false
    readonly property bool zoneEdit: operation === BrowseContext.ChangeTimeZone
    readonly property bool driftEdit: operation === BrowseContext.FixTimeDrift
    readonly property bool timeEdit: zoneEdit || driftEdit
    readonly property int missingCount: rows.filter(row => row.noApplicableMetadata).length

    objectName: "metadataDialog"
    title: zoneEdit ? "Change Time Zone" : driftEdit ? "Fix Time Drift"
           : operation === BrowseContext.RemoveGeolocation ? "Remove Geolocation" : "Remove Metadata"

    function invalidate() {
        rows = []
        changedCount = 0
        context.clearMetadataPreview()
    }

    function start(paths, page, operation) {
        dialog.paths = paths
        dialog.page = page
        dialog.operation = operation
        invalidate()
        open()
        preview()
    }

    // A setting changed: the old preview no longer holds, a new one follows shortly.
    function edited() {
        invalidate()
        refresh.restart()
    }

    function preview() {
        refresh.stop()
        pending = context.busy
        if (pending)
            return
        context.previewMetadataEdit(paths, page, operation, {
            setOffset: zoneMode.currentIndex === 1,
            source: sourceZone.text,
            target: targetZone.text,
            startSeconds: startCorrection.value,
            endSeconds: endCorrection.value,
            gradual: gradual.checked
        })
    }

    Connections {
        target: dialog.context
        function onMetadataPreviewReady(rows, changedCount) {
            dialog.rows = rows
            dialog.changedCount = changedCount
        }
        function onJobChanged() {
            if (dialog.pending && dialog.visible && !dialog.context.busy)
                dialog.preview()
        }
    }

    Timer {
        id: refresh
        interval: 300
        onTriggered: dialog.preview()
    }

    contentItem: ColumnLayout {
        implicitWidth: Math.min(900, Math.max(0, dialog.parent ? dialog.parent.width - 4 * Theme.dialogPadding : 900))
        spacing: Theme.panelSpacing

        GridLayout {
            visible: dialog.zoneEdit
            enabled: !dialog.context.busy
            columns: 2
            Layout.fillWidth: true

            Label { text: "Operation" }
            ComboBox {
                id: zoneMode
                objectName: "metadataZoneMode"
                Layout.fillWidth: true
                model: ["Convert to zone (keep instant)", "Set zone or offset (keep camera time)"]
                onActivated: dialog.edited()
            }
            Label { text: "Source override"; visible: zoneMode.currentIndex === 0 }
            TextField {
                id: sourceZone
                objectName: "metadataSourceZone"
                Layout.fillWidth: true
                visible: zoneMode.currentIndex === 0
                placeholderText: "Use recorded offset, or enter the camera’s zone"
                onTextEdited: dialog.edited()
                onAccepted: dialog.preview()
            }
            Label { text: "Target" }
            TextField {
                id: targetZone
                objectName: "metadataTargetZone"
                Layout.fillWidth: true
                placeholderText: "Europe/Prague or +01:00"
                onTextEdited: dialog.edited()
                onAccepted: dialog.preview()
            }
        }

        GridLayout {
            visible: dialog.driftEdit
            enabled: !dialog.context.busy
            columns: 2
            Layout.fillWidth: true

            Label { text: gradual.checked ? "Earliest photo (seconds)" : "Add seconds" }
            SpinBox {
                id: startCorrection
                objectName: "metadataDriftStart"
                from: -604800
                to: 604800
                editable: true
                onValueModified: dialog.edited()
            }
            CheckBox {
                id: gradual
                objectName: "metadataGradualDrift"
                Layout.columnSpan: 2
                enabled: dialog.paths.length > 1
                checked: false
                text: "Interpolate between the earliest and latest selected camera times"
                onToggled: dialog.edited()
            }
            Label { text: "Latest photo (seconds)"; visible: gradual.checked }
            SpinBox {
                id: endCorrection
                objectName: "metadataDriftEnd"
                from: startCorrection.from
                to: startCorrection.to
                editable: true
                visible: gradual.checked
                onValueModified: dialog.edited()
            }
        }

        Label {
            visible: !dialog.timeEdit
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.operation === BrowseContext.RemoveGeolocation
                  ? "Remove EXIF and XMP GPS data from the selected files."
                  : "Remove EXIF, XMP, and supported descriptive metadata. Keep the image’s orientation and color profile."
        }

        Label {
            objectName: "metadataChecking"
            visible: dialog.rows.length === 0 && (dialog.pending || dialog.context.busy)
            text: dialog.pending ? "Waiting for the current file operation…" : "Checking metadata…"
        }

        Label {
            visible: dialog.missingCount > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            text: qsTr("No applicable metadata in %1 of %2 files.").arg(dialog.missingCount).arg(dialog.rows.length)
        }

        ListView {
            id: results
            objectName: "metadataPreviewRows"
            visible: dialog.rows.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(240, contentHeight)
            clip: true
            spacing: Theme.panelSpacing
            model: dialog.rows
            ScrollBar.vertical: AppScrollBar {}

            delegate: ColumnLayout {
                required property var modelData
                width: results.width
                spacing: 0
                Label { text: parent.modelData.name; font.weight: Font.DemiBold }
                Label {
                    visible: dialog.timeEdit && (parent.modelData.original || parent.modelData.proposed)
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Original: " + parent.modelData.original
                          + (parent.modelData.proposed ? "     Proposed: " + parent.modelData.proposed : "")
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: parent.modelData.noApplicableMetadata ? Theme.warning : Theme.text
                    text: parent.modelData.status
                }
            }
        }
    }

    footer: DialogButtonBox {
        Button {
            objectName: "metadataApplyButton"
            text: "Apply"
            enabled: !dialog.context.busy && dialog.changedCount > 0
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                dialog.guard(() => {
                    dialog.context.applyMetadataEdit()
                    dialog.close()
                })
            }
        }
        Button {
            text: "Cancel"
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        onRejected: dialog.reject()
    }

    onClosed: {
        refresh.stop()
        pending = false
        invalidate()
    }
}
