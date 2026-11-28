import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

SettingsPage {
    id: page
    required property SettingsDraft draft
    readonly property bool pendingEdits: cacheLimit.pendingEdit
    onVisibleChanged: { if (visible) ThumbnailStore.measure() }

    ThumbnailCacheDialogs { id: cacheDialogs; objectName: "settingsCacheDialogs" }
    ColumnLayout {
        id: form
        width: page.availableWidth
        spacing: Theme.panelSpacing * 2
        Label { text: "Thumbnails"; font.pointSize: Theme.titleSize }
        Label {
            Layout.fillWidth: true
            text: "Image size and storage for the browser."
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.panelSpacing
            Label { text: "Image size"; Layout.preferredWidth: 144 }
            ComboBox {
                objectName: "thumbnailSizeChoice"
                Layout.fillWidth: true
                // Squares, which fit pictures of either orientation alike. A size saved before,
                // not in the list, still shows by displayText.
                model: [
                    {label: "160 × 160 (default)", size: Qt.size(160, 160)},
                    {label: "200 × 200", size: Qt.size(200, 200)},
                    {label: "240 × 240", size: Qt.size(240, 240)},
                    {label: "320 × 320", size: Qt.size(320, 320)},
                    {label: "400 × 400", size: Qt.size(400, 400)}
                ]
                textRole: "label"
                currentIndex: model.findIndex(item => item.size.width === page.draft.thumbnailSize.width && item.size.height === page.draft.thumbnailSize.height)
                displayText: currentIndex >= 0 ? currentText : page.draft.thumbnailSize.width + " × " + page.draft.thumbnailSize.height
                onActivated: index => page.draft.thumbnailSize = model[index].size
                Accessible.name: "Thumbnail image size"
            }
        }
        Label {
            Layout.fillWidth: true
            text: "Pictures fit inside this size; filenames and padding are extra."
            color: Theme.textMuted
            font.pointSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }
        // Two cells as the browser draws them at the chosen size, a wide and a tall picture,
        // made smaller only when they do not fit the page, and then said so.
        ListFrame {
            id: preview
            objectName: "thumbnailPreview"
            Layout.fillWidth: true
            implicitHeight: cells.height * cells.scale + note.implicitHeight + 3 * Theme.panelMargin

            readonly property size picture: page.draft.thumbnailSize
            readonly property real fit: Math.min(1, (width - 2 * Theme.panelMargin) / cells.width)

            Row {
                id: cells
                objectName: "thumbnailPreviewCells"
                x: Theme.panelMargin
                y: Theme.panelMargin
                spacing: Theme.panelSpacing
                scale: preview.fit
                transformOrigin: Item.TopLeft

                Repeater {
                    model: [{name: "landscape.jpg", aspect: 3 / 2}, {name: "portrait.jpg", aspect: 2 / 3}]
                    ThumbnailCell {
                        id: cell
                        required property var modelData
                        width: preview.picture.width + 2 * Theme.thumbnailPadding
                        height: preview.picture.height + Theme.thumbnailPadding + Theme.thumbnailNameHeight
                        name: modelData.name
                        // A stand-in picture, fitted as a thumbnail is.
                        Rectangle {
                            objectName: "previewPicture"
                            readonly property real boxWidth: cell.pictureArea.width
                            readonly property real boxHeight: cell.pictureArea.height
                            readonly property bool wide: cell.modelData.aspect > boxWidth / boxHeight
                            width: Math.round(wide ? boxWidth : boxHeight * cell.modelData.aspect)
                            height: Math.round(wide ? boxWidth / cell.modelData.aspect : boxHeight)
                            x: cell.pictureArea.x + Math.round((boxWidth - width) / 2)
                            y: cell.pictureArea.y + Math.round((boxHeight - height) / 2)
                            color: Theme.raised
                            border.color: Theme.paneFrame
                            ThemedIcon {
                                anchors.centerIn: parent
                                width: Theme.toolIconSize; height: Theme.toolIconSize
                                name: "view-image"
                                ink: Theme.textMuted
                            }
                        }
                    }
                }
            }
            Label {
                id: note
                objectName: "thumbnailPreviewNote"
                x: Theme.panelMargin
                y: cells.y + cells.height * cells.scale + Theme.panelMargin
                width: preview.width - 2 * Theme.panelMargin
                text: preview.fit < 1 ? "Shown at " + Math.round(preview.fit * 100) + " %; the browser draws them at full size."
                                      : "Shown at the size the browser draws them."
                color: Theme.textMuted
                font.pointSize: Theme.smallSize
                wrapMode: Text.WordWrap
            }
        }
        RowLayout {
            spacing: Theme.panelSpacing
            Label { text: "Cache limit"; Layout.preferredWidth: 144 }
            DecimalSpinBox {
                id: cacheLimit
                objectName: "thumbnailCacheLimit"
                Layout.preferredWidth: 128
                decimals: 0
                realFrom: 1; realTo: 65536; realStepSize: 64
                live: false
                Binding on realValue { value: page.draft.thumbnailCacheMiB }
                onRealValueModified: value => page.draft.thumbnailCacheMiB = value
                Accessible.name: "Thumbnail cache limit in MiB"
            }
            Label { text: "MiB" }
        }
        Label {
            objectName: "thumbnailUsage"
            Layout.fillWidth: true
            text: ThumbnailStore.busy ? "Updating cache usage…"
                  : !ThumbnailStore.measuredOnce ? "Cache usage not measured"
                  : ThumbnailStore.available ? "Used: " + ThumbnailStore.usageText : "Thumbnail cache unavailable"
            color: ThumbnailStore.measuredOnce && !ThumbnailStore.available ? Theme.warning : Theme.textMuted
            wrapMode: Text.WordWrap
        }
        Button {
            objectName: "clearThumbnailCacheButton"
            text: "Clear cache…"
            enabled: !ThumbnailStore.busy && ThumbnailStore.measuredOnce && ThumbnailStore.available
            onClicked: cacheDialogs.requestClear()
        }
        Label {
            Layout.fillWidth: true
            text: "Clearing asks first; thumbnails will be rebuilt as needed.\nCancel cannot restore a cleared cache."
            color: Theme.textMuted
            font.pointSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }
    }
}
