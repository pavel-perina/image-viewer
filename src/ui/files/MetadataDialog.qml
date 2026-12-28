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
    readonly property bool locationEdit: operation === BrowseContext.AddLocation
    readonly property bool fileTimeEdit: operation === BrowseContext.SetFileTime
    property int hoveredRow: -1  // the list's row under the mouse, whose dot is ringed
    property string trackSummary
    property string trackProblems
    property FileChooser trackChooser: null
    readonly property int missingCount: rows.filter(row => row.noApplicableMetadata).length
    // What the zone fields suggest: shown with the country, put in the field as the name.
    readonly property var zoneLabels: context.timeZoneLabels()
    readonly property var zoneNames: context.timeZoneNames()

    objectName: "metadataDialog"
    title: zoneEdit ? "Change Time Zone" : driftEdit ? "Fix Time Drift" : locationEdit ? "Add Location from GPX"
           : fileTimeEdit ? "Set File Date to Time Taken"
           : operation === BrowseContext.RemoveGeolocation ? "Remove Geolocation" : "Remove Metadata"
    sizeKey: "metadata"
    initialWidth: 520
    initialHeight: 360

    function invalidate() {
        rows = []
        changedCount = 0
        trackSummary = ""
        trackProblems = ""
        trackView.track = undefined
        context.clearMetadataPreview()
    }

    // A recording is often kept beside the photos, so the chooser starts in their folder.
    function chooseTrack() {
        if (!trackChooser)
            trackChooser = trackChooserComponent.createObject(dialog)
        const first = paths.length > 0 ? paths[0] : ""
        trackChooser.start(first.substring(0, first.lastIndexOf("/")), "")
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
            source: locationEdit || fileTimeEdit ? cameraZone.text : sourceZone.text,
            target: targetZone.text,
            seconds: locationEdit ? clockSeconds.value : correction.value,
            replace: replaceLocation.checked
        }
    }

    Component {
        id: trackChooserComponent
        AppFileChooser {
            title: "Add a GPS Track"
            types: [{ label: "GPS tracks", extensions: ["gpx"] }, { label: "All files", extensions: [] }]
            onChosen: (path) => dialog.context.addMetadataTrack(path)
        }
    }

    Connections {
        target: dialog.context
        function onMetadataPreviewReady(rows, changedCount) {
            dialog.rows = rows
            dialog.changedCount = changedCount
        }
        function onMetadataTrackChanged(summary, problems) {
            dialog.trackSummary = summary
            dialog.trackProblems = problems
            trackView.track = dialog.context.metadataTrack()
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
            SuggestField {
                id: sourceZone
                objectName: "metadataSourceZone"
                Layout.fillWidth: true
                visible: zoneMode.currentIndex === 0
                placeholderText: "Camera time zone (blank: EXIF offset or local time)"
                names: dialog.zoneLabels
                values: dialog.zoneNames
                onTextEdited: refresh.restart()
                onPicked: dialog.edited()
                onAccepted: dialog.edited()
            }
            Label { text: "Target" }
            SuggestField {
                id: targetZone
                objectName: "metadataTargetZone"
                Layout.fillWidth: true
                placeholderText: "Europe/Prague or +01:00"
                names: dialog.zoneLabels
                values: dialog.zoneNames
                onTextEdited: refresh.restart()
                onPicked: dialog.edited()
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

        // The photos' moments in UTC are the camera's clock in its zone, corrected by the
        // seconds the clock was off; the track's are UTC already.
        GridLayout {
            visible: dialog.locationEdit || dialog.fileTimeEdit
            columns: 2
            Layout.fillWidth: true

            Label { text: "Track"; visible: dialog.locationEdit }
            RowLayout {
                visible: dialog.locationEdit
                Layout.fillWidth: true
                Label {
                    objectName: "metadataTrackSummary"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.trackSummary !== "" ? dialog.trackSummary : "None yet"
                    ToolTip.text: text
                    ToolTip.visible: summaryHover.hovered && truncated
                    HoverHandler { id: summaryHover }
                }
                Button {
                    objectName: "metadataAddTrack"
                    text: "Add Track..."
                    enabled: !dialog.context.busy
                    onClicked: dialog.chooseTrack()
                }
            }
            Label { text: "Camera zone" }
            SuggestField {
                id: cameraZone
                objectName: "metadataCameraZone"
                Layout.fillWidth: true
                placeholderText: "Blank: EXIF offset or local time; Europe/Prague or +01:00"
                names: dialog.zoneLabels
                values: dialog.zoneNames
                onTextEdited: refresh.restart()
                onPicked: dialog.edited()
                onAccepted: dialog.edited()
            }
            Label { text: "Add seconds"; visible: dialog.locationEdit }
            SpinBox {
                id: clockSeconds
                visible: dialog.locationEdit
                objectName: "metadataClockSeconds"
                from: -604800
                to: 604800
                editable: true
                onValueModified: dialog.edited()
            }
            Item { implicitWidth: 1; visible: dialog.locationEdit }
            CheckBox {
                id: replaceLocation
                visible: dialog.locationEdit
                objectName: "metadataReplaceLocation"
                text: "Replace existing locations"
                onToggled: dialog.edited()
            }
        }

        Label {
            objectName: "metadataTrackProblems"
            visible: dialog.locationEdit && dialog.trackProblems !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            text: dialog.trackProblems
        }

        Label {
            objectName: "metadataMatchCount"
            visible: dialog.locationEdit && dialog.trackSummary !== "" && dialog.rows.length > 0
            Layout.fillWidth: true
            text: qsTr("%1 of %2 photos fall on the track.").arg(dialog.changedCount).arg(dialog.rows.length)
        }

        Label {
            visible: !dialog.timeEdit && !dialog.locationEdit
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.fileTimeEdit
                  ? "Set when each file was modified to when its photo was taken. The photos themselves stay as they are."
                  : dialog.operation === BrowseContext.RemoveGeolocation
                  ? "Remove EXIF and XMP GPS data from the selected files."
                  : "Remove EXIF, XMP, and supported descriptive metadata. Keep the image’s orientation and color profile."
        }

        Label {
            objectName: "metadataBesideRaw"
            visible: dialog.paths.length > 0 && dialog.context.hasRawAndJpeg(dialog.paths)
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "Only the JPEG changes, not the RAW beside it."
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

        // The photos beside the shape of the track, so that a wrong zone or clock shows as
        // dots bunched at one end or missing.
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.panelSpacing

            // On what the browser's files stand on, each photo by its thumbnail.
            ListFrame {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: results
                    objectName: "metadataPreviewRows"
                    currentIndex: -1
                    highlightFollowsCurrentItem: false
                    anchors.fill: parent
                    anchors.margins: Theme.paneInset
                    clip: true
                    ScrollFeel.enabled: true
                    spacing: Theme.panelSpacing
                    model: dialog.rows
                    ScrollBar.vertical: AppScrollBar {
                        id: resultScroll
                        autoHide: false
                    }

                    // A row and its photo's dot point at each other: hovering a row rings its
                    // dot, and a click on either chooses the row.
                    delegate: Item {
                        id: entry
                        required property var modelData
                        required property int index
                        width: results.width - resultScroll.thickness
                        implicitHeight: entryRow.implicitHeight

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.controlRadius
                            color: entry.ListView.isCurrentItem ? Theme.listSelection
                                   : entryHover.hovered ? Theme.hover : "transparent"
                        }
                        HoverHandler {
                            id: entryHover
                            onHoveredChanged: {
                                if (hovered)
                                    dialog.hoveredRow = entry.index
                                else if (dialog.hoveredRow === entry.index)
                                    dialog.hoveredRow = -1
                            }
                        }
                        TapHandler {
                            onTapped: results.currentIndex = entry.index
                        }

                        RowLayout {
                            id: entryRow
                            width: parent.width
                            spacing: Theme.panelSpacing

                            Image {
                                objectName: "metadataThumbnail"
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 64
                                Layout.alignment: Qt.AlignTop
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                source: entry.modelData.thumbnail
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: entry.modelData.name
                                    font.weight: Font.DemiBold
                                }
                                // The labels in a column of their own, so that both times start alike.
                                GridLayout {
                                    id: times
                                    readonly property var row: entry.modelData
                                    visible: (dialog.timeEdit || dialog.locationEdit || dialog.fileTimeEdit) && (row.original || row.proposed)
                                    columns: 2
                                    columnSpacing: Theme.panelSpacing
                                    rowSpacing: 0
                                    Label { text: dialog.locationEdit ? "Taken" : dialog.fileTimeEdit ? "File date" : "Original" }
                                    Label { objectName: "metadataOriginalTime"; text: times.row.original }
                                    Label { text: dialog.locationEdit ? "Location" : dialog.fileTimeEdit ? "Time taken" : "Proposed"; visible: !!times.row.proposed }
                                    // A position opens in a choice of maps, as in the info panel.
                                    Label {
                                        id: proposedLabel
                                        readonly property string link: times.row.link ?? ""
                                        objectName: "metadataProposedTime"
                                        text: times.row.proposed
                                        visible: !!times.row.proposed
                                        color: link ? Theme.link : Theme.text
                                        font.underline: mapArea.containsMouse
                                        MouseArea {
                                            id: mapArea
                                            objectName: "metadataMapLink"
                                            anchors.fill: parent
                                            enabled: proposedLabel.link !== ""
                                            hoverEnabled: true
                                            cursorShape: proposedLabel.link ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            onClicked: Qt.openUrlExternally(proposedLabel.link)
                                        }
                                        ToolTip.visible: mapArea.containsMouse
                                        ToolTip.delay: 600
                                        ToolTip.text: "Open in OpenStreetMap, Mapy.com, Google Maps and other maps"
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    color: entry.modelData.noApplicableMetadata ? Theme.warning : Theme.text
                                    text: entry.modelData.status
                                }
                            }
                        }
                    }
                }
            }

            ListFrame {
                visible: dialog.locationEdit && dialog.trackSummary !== ""
                Layout.fillHeight: true
                Layout.preferredWidth: Math.min(height, parent.width * 0.45)

                TrackView {
                    id: trackView
                    objectName: "metadataTrackView"
                    anchors.fill: parent
                    anchors.margins: Theme.paneInset
                    lineColor: Theme.textMuted
                    gapColor: Theme.textMuted
                    photoColor: Theme.accent
                    photos: dialog.rows
                    highlighted: dialog.hoveredRow >= 0 ? dialog.hoveredRow : results.currentIndex

                    TapHandler {
                        onTapped: (point) => {
                            const index = trackView.photoAt(point.position.x, point.position.y)
                            if (index < 0)
                                return
                            results.currentIndex = index
                            results.positionViewAtIndex(index, ListView.Contain)
                        }
                    }
                }
                // A scale bar: a round distance, in the corner.
                Column {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: Theme.paneInset * 2
                    visible: trackView.scaleLength > 0
                    Label {
                        objectName: "metadataTrackScale"
                        text: trackView.scaleText
                        font.pointSize: Theme.smallSize
                        color: Theme.textMuted
                    }
                    Rectangle {
                        width: trackView.scaleLength
                        height: 2
                        color: Theme.textMuted
                    }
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
                    dialog.guard(() => dialog.context.applyMetadataEdit(Preferences.keepOriginals))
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
