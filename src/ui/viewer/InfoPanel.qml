pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// The histogram and the details of the image in a view.
Rectangle {
    id: panel

    required property ImageView view
    property var files: []  // the names of the photo's files; listed when there are several
    property bool logScale: Preferences.histogramLogScale
    property bool fitRange: Preferences.histogramFitRange

    width: 320
    color: Theme.panel

    // Keeps the mouse from reaching the image underneath.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: (wheel) => wheel.accepted = true
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.panelMargin
        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollFeel.enabled: true

        ScrollBar.vertical: AppScrollBar {}

        ColumnLayout {
            id: content
            width: parent.width
            spacing: 4

            HistogramView {
                id: histogramView
                Layout.fillWidth: true
                Layout.preferredHeight: 158
                histogram: panel.view.histogram
                logScale: panel.logScale
                fitRange: panel.fitRange
                displayLow: panel.view.displayLow
                displayHigh: panel.view.displayHigh
                labelFont.pointSize: Theme.smallSize
                labelFont.family: Qt.application.font.family
                labelColor: Theme.textMuted
            }

            Label {
                Layout.fillWidth: true
                text: histogramView.description
                color: Theme.textMuted
                font.pointSize: Theme.smallSize
                elide: Text.ElideRight
            }

            RowLayout {
                CheckBox {
                    text: "Log scale"
                    checked: panel.logScale
                    onToggled: Preferences.histogramLogScale = checked
                }
                CheckBox {
                    text: "Fit range"
                    checked: panel.fitRange
                    onToggled: Preferences.histogramFitRange = checked
                }
            }

            Repeater {
                model: panel.view.details

                delegate: ColumnLayout {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool startsSection: index === 0 || panel.view.details[index - 1].section !== modelData.section

                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        visible: row.startsSection
                        Layout.topMargin: 8
                        text: row.modelData.section
                        font.bold: true
                        color: Theme.onImage
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            Layout.preferredWidth: 90
                            Layout.alignment: Qt.AlignTop
                            text: row.modelData.label
                            color: Theme.textMuted
                        }
                        Label {
                            id: valueLabel
                            readonly property string link: row.modelData.link ?? ""

                            Layout.fillWidth: true
                            text: row.modelData.value
                            color: link ? Theme.link : row.modelData.reduced ? Theme.warning : Theme.onImage
                            font.underline: linkArea.containsMouse
                            wrapMode: Text.WrapAnywhere

                            MouseArea {
                                id: linkArea
                                objectName: "detailLink"
                                width: Math.min(parent.width, valueLabel.contentWidth)
                                height: parent.height
                                enabled: valueLabel.link !== ""
                                hoverEnabled: true
                                cursorShape: valueLabel.link ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: Qt.openUrlExternally(valueLabel.link)
                            }
                            ToolTip.visible: linkArea.containsMouse
                            ToolTip.delay: 600
                            ToolTip.text: "Open in OpenStreetMap, Mapy.com, Google Maps and other maps"
                        }
                    }
                }
            }

            Label {
                visible: panel.files.length > 1
                Layout.topMargin: 8
                text: "Files"
                font.bold: true
                color: Theme.onImage
            }
            Label {
                objectName: "photoFiles"
                visible: panel.files.length > 1
                Layout.fillWidth: true
                text: panel.files.join("\n")
                color: Theme.onImage
                wrapMode: Text.WrapAnywhere
            }
        }
    }
}
