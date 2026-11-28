pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

DialogWindow {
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
    property bool applying: false
    readonly property bool zoneEdit: operation === BrowseContext.ChangeTimeZone
    readonly property bool driftEdit: operation === BrowseContext.FixTimeDrift
    readonly property bool timeEdit: zoneEdit || driftEdit
    readonly property int missingCount: rows.filter(row => row.noApplicableMetadata).length

    objectName: "metadataDialog"
    title: zoneEdit ? "Change Time Zone" : driftEdit ? "Fix Time Drift"
           : operation === BrowseContext.RemoveGeolocation ? "Remove Geolocation" : "Remove Metadata"
    sizeKey: "metadata"
    initialWidth: 520
    initialHeight: 360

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

    // A setting changed: the files read stay, only the proposed times are worked out again.
    function edited() {
        refresh.stop()
        context.updateMetadataPreview(settings())
    }

    // Reads the files, once, when the dialog opens; waits for another file job to end first.
    function preview() {
        pending = context.busy
        if (!pending)
            context.previewMetadataEdit(paths, page, operation, settings())
    }

    function settings() {
        return {
            setOffset: zoneMode.currentIndex === 1,
            source: sourceZone.text,
            target: targetZone.text,
            seconds: correction.value
        }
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

    // A zone being typed is not complete at every letter; wait for a pause before showing
    // what it gives, so half a name does not flash an error. Other settings show at once.
    Timer {
        id: refresh
        interval: 300
        onTriggered: dialog.edited()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.panelSpacing

        GridLayout {
            visible: dialog.zoneEdit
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
                placeholderText: "Camera time zone (blank uses EXIF offset)"
                onTextEdited: refresh.restart()
                onAccepted: dialog.edited()
            }
            Label { text: "Target" }
            TextField {
                id: targetZone
                objectName: "metadataTargetZone"
                Layout.fillWidth: true
                placeholderText: "Europe/Prague or +01:00"
                onTextEdited: refresh.restart()
                onAccepted: dialog.edited()
            }
        }

        GridLayout {
            visible: dialog.driftEdit
            columns: 2
            Layout.fillWidth: true

            Label { text: "Add seconds" }
            SpinBox {
                id: correction
                objectName: "metadataDriftSeconds"
                from: -604800
                to: 604800
                editable: true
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
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.panelSpacing
            model: dialog.rows
            ScrollBar.vertical: AppScrollBar {
                id: resultScroll
                autoHide: false
            }

            delegate: ColumnLayout {
                required property var modelData
                width: results.width - resultScroll.thickness
                spacing: 0
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: parent.modelData.name
                    font.weight: Font.DemiBold
                }
                // The labels in a column of their own, so that both times start alike.
                GridLayout {
                    id: times
                    readonly property var row: parent.modelData
                    visible: dialog.timeEdit && (row.original || row.proposed)
                    columns: 2
                    columnSpacing: Theme.panelSpacing
                    rowSpacing: 0
                    Label { text: "Original" }
                    Label { objectName: "metadataOriginalTime"; text: times.row.original }
                    Label { text: "Proposed"; visible: !!times.row.proposed }
                    Label { objectName: "metadataProposedTime"; text: times.row.proposed; visible: !!times.row.proposed }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: parent.modelData.noApplicableMetadata ? Theme.warning : Theme.text
                    text: parent.modelData.status
                }
            }
        }
        DialogButtonBox {
            Layout.fillWidth: true
            padding: 0
            Button {
                objectName: "metadataApplyButton"
                text: "Apply"
                highlighted: true
                enabled: !dialog.context.busy && dialog.changedCount > 0
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    // The unsaved-changes prompt belongs to the main window. Make it reachable
                    // and keep the checked preview for the callback if the user proceeds.
                    dialog.applying = true
                    dialog.close()
                    dialog.applying = false
                    dialog.guard(() => dialog.context.applyMetadataEdit())
                }
            }
            Button {
                text: "Cancel"
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            onRejected: dialog.close()
        }
    }

    onVisibleChanged: {
        if (visible)
            return
        refresh.stop()
        pending = false
        if (!applying)
            invalidate()
    }
}
