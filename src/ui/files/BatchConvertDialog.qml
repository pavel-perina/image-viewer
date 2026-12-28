pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// Copies of many photos by one set of rules, with the name each will get shown beside them.
// Nothing can be started while any name clashes, and nothing is ever replaced.
DialogWindow {
    id: dialog

    required property BrowseContext context

    readonly property var types: context.saveTypes()
    readonly property int typeIndex: Math.max(0, types.findIndex(type => type.extensions[0] === settings.extension))
    readonly property var rules: ["keep", "long", "short", "box", "percent"]

    objectName: "batchConvertDialog"
    title: "Batch Convert"
    sizeKey: "batchConvert"
    initialWidth: 960
    initialHeight: 700
    minimumWidth: 720
    minimumHeight: 420

    function start(paths) {
        saving.load()
        plan.start(paths)
        open()
    }

    // As BrowseContext.convert takes it.
    function recipe() {
        return {
            rule: settings.rule,
            edge: settings.rule === "short" ? settings.shortEdge : settings.longEdge,
            width: settings.boxWidth, height: settings.boxHeight,
            percent: settings.percent,
            exactRatio: settings.exactRatio,
            enlarge: !settings.keepSmall,
            sharpening: settings.sharpening,
            gray: settings.gray,
            frame: settings.frame && FrameSettings.summary !== "" ? FrameSettings.look : undefined
        }
    }

    function convert() {
        convertButton.forceActiveFocus()  // a number being typed counts too
        if (!plan.ready || context.busy)
            return
        saving.remember()
        context.convert(plan.files(), plan.outputFolder, recipe(), saving.options())
        close()
    }

    onVisibleChanged: {
        if (!visible)
            plan.start([])
    }

    Settings {
        id: settings
        category: "BatchConvert"
        property string folder: "export"
        property string pattern: "{name}"
        property int counterStart: 1
        property int counterDigits: 3
        property bool numberTaken: false
        property string rule: "keep"
        property int longEdge: 2048
        property int shortEdge: 1080
        property int boxWidth: 1920
        property int boxHeight: 1080
        property int percent: 50
        property bool keepSmall: true
        property bool exactRatio: true
        property int sharpening: 1  // none, standard, high
        property bool gray: false
        property bool frame: false
        property string extension: "jpg"
    }

    BatchPlan {
        id: plan
        objectName: "batchPlan"
        folder: settings.folder
        pattern: settings.pattern
        counterStart: settings.counterStart
        counterDigits: settings.counterDigits
        numberTaken: settings.numberTaken
        extension: dialog.types[dialog.typeIndex].extensions[0]
    }

    property FileChooser folderChooser: null
    Component {
        id: folderChooserComponent
        AppFileChooser {
            title: "Folder for the Copies"
            mode: "folder"
            onChosen: (path) => settings.folder = path
        }
    }

    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.panelSpacing
        font.weight: Font.DemiBold
    }
    // Usual sizes of screens and sites, as nobody counts pixels one by one.
    component EdgeBox: NumberCombo {
        choices: [480, 600, 720, 800, 1024, 1080, 1280, 1440, 1600, 1920, 2048, 2160, 2560, 3072, 3840, 4096, 5120]
        Accessible.name: "Pixels"
    }
    component CountBox: SpinBox {
        editable: true
        from: 1
        to: 100000
        textFromValue: (value) => String(value)
        valueFromText: (text) => parseInt(text) || from
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.panelSpacing

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.dialogPadding

            AppScrollArea {
                Layout.preferredWidth: 380
                Layout.fillHeight: true

                ColumnLayout {
                    width: parent.width
                    spacing: Theme.panelSpacing

                    Heading { text: "Folder"; Layout.topMargin: 0 }
                    RowLayout {
                        Layout.fillWidth: true
                        TextField {
                            objectName: "batchFolder"
                            Layout.fillWidth: true
                            text: settings.folder
                            placeholderText: "The folder of the originals"
                            Accessible.name: "Folder"
                            onTextEdited: settings.folder = text
                        }
                        Button {
                            text: "Choose..."
                            onClicked: {
                                if (!dialog.folderChooser)
                                    dialog.folderChooser = folderChooserComponent.createObject(dialog)
                                dialog.folderChooser.start(plan.newFolder ? dialog.context.directory : plan.outputFolder, "")
                            }
                        }
                    }
                    Label {
                        objectName: "batchOutputFolder"
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAnywhere
                        color: Theme.textMuted
                        text: dialog.context.nativePath(plan.outputFolder) + (plan.newFolder ? " (new)" : "")
                    }

                    Heading { text: "Name" }
                    TextField {
                        id: patternField
                        objectName: "batchPattern"
                        Layout.fillWidth: true
                        text: settings.pattern
                        Accessible.name: "Name"
                        onTextEdited: settings.pattern = text
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: plan.parts()
                            Button {
                                required property string modelData
                                objectName: "batchPart" + modelData
                                text: modelData.slice(1, -1)
                                focusPolicy: Qt.NoFocus  // the field keeps its place
                                onClicked: {
                                    patternField.remove(patternField.selectionStart, patternField.selectionEnd)
                                    patternField.insert(patternField.cursorPosition, modelData)
                                    settings.pattern = patternField.text
                                }
                            }
                        }
                    }
                    RowLayout {
                        visible: plan.usesCounter
                        Label { text: "Counter from" }
                        CountBox {
                            objectName: "batchCounterStart"
                            from: 0
                            value: settings.counterStart
                            onValueModified: settings.counterStart = value
                        }
                        Label { text: "digits" }
                        CountBox {
                            to: 9
                            value: settings.counterDigits
                            onValueModified: settings.counterDigits = value
                        }
                    }
                    CheckBox {
                        objectName: "batchNumberTaken"
                        text: "Add a number to names already taken"
                        checked: settings.numberTaken
                        onToggled: settings.numberTaken = checked
                        hoverEnabled: true
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: "If photo.jpg is taken, by another photo or in the folder, the copy becomes photo (1).jpg, then photo (2).jpg"
                    }

                    Heading { text: "Picture" }
                    RowLayout {
                        Layout.fillWidth: true
                        ComboBox {
                            objectName: "batchRule"
                            Layout.fillWidth: true
                            model: ["Keep the size", "Long edge", "Short edge", "Fit in", "Percent"]
                            currentIndex: Math.max(0, dialog.rules.indexOf(settings.rule))
                            Accessible.name: "Size"
                            onActivated: (index) => settings.rule = dialog.rules[index]
                        }
                        EdgeBox {
                            objectName: "batchLongEdge"
                            visible: settings.rule === "long"
                            value: settings.longEdge
                            onModified: (value) => settings.longEdge = value
                        }
                        EdgeBox {
                            visible: settings.rule === "short"
                            value: settings.shortEdge
                            onModified: (value) => settings.shortEdge = value
                        }
                        EdgeBox {
                            visible: settings.rule === "box"
                            value: settings.boxWidth
                            Accessible.name: "Width"
                            onModified: (value) => settings.boxWidth = value
                        }
                        Label { text: "×"; visible: settings.rule === "box" }
                        EdgeBox {
                            visible: settings.rule === "box"
                            value: settings.boxHeight
                            Accessible.name: "Height"
                            onModified: (value) => settings.boxHeight = value
                        }
                        NumberCombo {
                            visible: settings.rule === "percent"
                            to: 1000
                            choices: [10, 20, 25, 33, 50, 66, 75, 150, 200]
                            value: settings.percent
                            onModified: (value) => settings.percent = value
                        }
                    }
                    RowLayout {
                        visible: settings.rule !== "keep"
                        Label { text: "Sharpening" }
                        ComboBox {
                            objectName: "batchSharpening"
                            Layout.fillWidth: true
                            model: ["None", "Standard", "High"]
                            currentIndex: settings.sharpening
                            Accessible.name: "Sharpening"
                            onActivated: (index) => settings.sharpening = index
                        }
                    }
                    CheckBox {
                        visible: settings.rule !== "keep"
                        text: "Don't enlarge"
                        checked: settings.keepSmall
                        onToggled: settings.keepSmall = checked
                    }
                    CheckBox {
                        objectName: "batchExactRatio"
                        visible: settings.rule !== "keep"
                        text: "Round to an exact ratio"
                        checked: settings.exactRatio
                        onToggled: settings.exactRatio = checked
                        hoverEnabled: true
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: "Some cameras are a few pixels off 4:3 or 3:2 and give 1440 × 1081. A thin strip at the edges is cut off for 1440 × 1080. Other pictures keep their ratio."
                    }
                    CheckBox {
                        objectName: "batchGray"
                        text: "Grayscale"
                        checked: settings.gray
                        onToggled: settings.gray = checked
                    }
                    CheckBox {
                        objectName: "batchFrame"
                        enabled: FrameSettings.summary !== ""
                        text: "Frame" + (enabled ? " (" + FrameSettings.summary + ")" : "")
                        checked: settings.frame
                        onToggled: settings.frame = checked
                        hoverEnabled: true
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: "As last set in Frame of the Edit menu"
                    }

                    Heading { text: "Format" }
                    ComboBox {
                        objectName: "batchFormat"
                        Layout.fillWidth: true
                        model: dialog.types.map(type => type.label)
                        currentIndex: dialog.typeIndex
                        Accessible.name: "Format"
                        onActivated: (index) => {
                            saving.remember()
                            settings.extension = dialog.types[index].extensions[0]
                            saving.load()
                        }
                    }
                    SaveOptionsPanel {
                        id: saving
                        Layout.fillWidth: true
                        format: dialog.context.saveFormat("x." + plan.extension)
                        category: "BatchConvertFormat"
                        srgbAtFirst: true
                    }
                }
            }

            ListFrame {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: list
                    objectName: "batchRows"
                    anchors.fill: parent
                    anchors.margins: Theme.paneInset
                    clip: true
                    ScrollFeel.enabled: true
                    spacing: Theme.panelSpacing
                    model: plan
                    currentIndex: -1
                    ScrollBar.vertical: AppScrollBar {
                        id: listScroll
                        autoHide: false
                    }

                    delegate: RowLayout {
                        id: entry
                        required property string name
                        required property string thumbnail
                        required property string newName
                        required property string problem
                        required property bool fileTime
                        width: list.width - listScroll.thickness
                        spacing: Theme.panelSpacing

                        Image {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            source: entry.thumbnail
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label {
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                font.weight: Font.DemiBold
                                color: entry.problem !== "" ? Theme.danger : Theme.text
                                text: entry.newName !== "" ? entry.newName : "–"
                            }
                            Label {
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                color: Theme.textMuted
                                text: entry.name
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                elide: Text.ElideRight
                                color: entry.problem !== "" ? Theme.danger : Theme.warning
                                text: entry.problem !== "" ? entry.problem : entry.fileTime ? "No date taken; uses the date of the file" : ""
                            }
                        }
                    }
                }
            }
        }

        Label {
            visible: plan.mayHavePages
            Layout.fillWidth: true
            color: Theme.textMuted
            text: "Of files with several pages, the first is converted."
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                objectName: "batchStatus"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: plan.problem !== "" || plan.clashes > 0 ? Theme.danger : Theme.textMuted
                text: plan.status
            }
            Button {
                id: convertButton
                objectName: "batchConvertButton"
                text: "Convert"
                highlighted: true
                enabled: plan.ready && !dialog.context.busy
                onClicked: dialog.convert()
            }
            Button {
                text: "Cancel"
                onClicked: dialog.close()
            }
        }
    }
}
