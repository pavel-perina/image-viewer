pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// White balance, exposure and tone in stops, saturation and a colour table from a .cube
// file, shown over the picture by the view's shader while they change and applied as one edit.
// The sections are stacked in the order they apply; each can be collapsed, reset alone, or
// switched off while keeping its values. A gray picture takes exposure and tone only.
ToolPanel {
    id: panel

    title: "Adjust Colours"
    applyName: "adjustApply"
    applyEnabled: panel.changes
    extraText: "Reset"
    onExtraRequested: panel.reset()

    required property ImageView view
    // While the tool is open; only then do changes show over the picture.
    property bool active: false

    // White balance: the temperature of the light in kelvins and its tint, 6500 and 0 leaving
    // the picture as it is. The slider moves evenly in mireds, a million over kelvins, as the eye
    // sees about the same change for each.
    property real temperature: 6500
    property real tint: 0
    // In stops, linear light times 2 to this power; for gray pictures too.
    property real exposure: 0
    // Picking something neutral on the picture, and the patch a click takes, in pixels.
    property bool picking: false
    property int patchSize: kept.patchSize
    property string pickMessage: ""

    // Tone in stops: gains for zones of tones, in EV; Blacks and Contrast from -100 to 100.
    property real contrast: 0
    property real highlights: 0
    property real midtones: 0
    property real shadows: 0
    property real whites: 0
    property real blacks: 0
    // Percent: how much the zones and Contrast read a pixel's surroundings rather than the pixel.
    property real local: 0
    // -100 to 100: the contrast of detail against its surroundings.
    property real clarity: 0
    // -100 to 100: haze taken away, or added below 0; the most the haziest places are stretched,
    // times; and in percent, how much colours near the haze's, mostly sky, are spared.
    property real haze: 0
    property real hazeLimit: 2
    property real hazeSky: 50
    property real saturation: 100  // percent
    // Kept between images, as it is a way of working rather than part of one picture's look.
    property bool gamutMap: true
    property string message: ""

    // Sections switched off keep their values but are left out.
    property bool whiteOn: true
    property bool toneOn: true
    property bool oklabOn: true
    property bool detailOn: true
    property bool lookOn: true
    property real vibrance: 0
    property bool protectSkin: true
    property real cubeStrength: 100

    readonly property bool whiteInUse: !view.grayImage && (temperature !== 6500 || tint !== 0)
    readonly property bool toneInUse: exposure !== 0 || contrast !== 0 || highlights !== 0 || midtones !== 0 || shadows !== 0
                                      || whites !== 0 || blacks !== 0 || local !== 0
    readonly property bool detailInUse: clarity !== 0 || haze !== 0 || hazeLimit !== 2 || hazeSky !== 50
    readonly property bool oklabInUse: !view.grayImage && (saturation !== 100 || vibrance !== 0)
    readonly property bool lookInUse: !view.grayImage && view.colorCubeName !== "" && cubeStrength > 0

    // A section switched off gives the values that leave the picture alone.
    readonly property var settings: ({
        temperature: whiteOn ? temperature : 6500, tint: whiteOn ? tint : 0, exposure: toneOn ? exposure : 0,
        contrast: toneOn ? contrast / 100 : 0, highlights: toneOn ? highlights : 0, midtones: toneOn ? midtones : 0,
        shadows: toneOn ? shadows : 0, whites: toneOn ? whites : 0, blacks: toneOn ? blacks / 100 : 0,
        local: toneOn ? local / 100 : 0, clarity: detailOn ? clarity / 100 : 0,
        haze: detailOn ? haze / 100 : 0, hazeLimit: hazeLimit, hazeSky: hazeSky / 100,
        saturation: oklabOn ? saturation / 100 : 1,
        vibrance: oklabOn ? vibrance / 100 : 0, protectSkin: protectSkin,
        gamutMap: gamutMap, cube: lookOn, cubeStrength: cubeStrength / 100
    })
    readonly property bool changes: (whiteOn && whiteInUse) || (toneOn && toneInUse) || (detailOn && detailInUse)
                                    || (oklabOn && oklabInUse) || (lookOn && lookInUse)

    function start() {
        view.clearColorCube()
        reset()
    }

    function reset() {
        resetWhite()
        resetTone()
        resetDetail()
        resetOklab()
        resetLook()
        whiteOn = true
        toneOn = true
        detailOn = true
        oklabOn = true
        lookOn = true
        picking = false
    }

    function resetWhite() {
        temperature = 6500
        tint = 0
        pickMessage = ""
    }

    function resetTone() {
        exposure = 0
        contrast = 0
        highlights = 0
        midtones = 0
        shadows = 0
        whites = 0
        blacks = 0
        local = 0
    }

    function resetDetail() {
        clarity = 0
        haze = 0
        hazeLimit = 2
        hazeSky = 50
    }

    function resetOklab() {
        saturation = 100
        vibrance = 0
        protectSkin = true
    }

    function resetLook() {
        message = ""
        cubeStrength = 100
        tableName = ""
        view.clearColorCube()
        preview()
    }

    // The table chosen from the folder's list, by its name there; empty for none, or for one
    // loaded from elsewhere.
    property string tableName
    // Wheel turns not yet a whole notch, as touchpads send them in small steps.
    property real wheelTurn: 0

    ColorTableList {
        id: tables
        objectName: "colorTables"
        folder: Preferences.colorTablesFolder
    }

    // A table of the folder by its name, or none for "".
    function useTable(name) {
        if (name === "") {
            message = ""
            tableName = ""
            view.clearColorCube()
        } else {
            message = view.loadColorCube(tables.urlOf(name))
            if (message === "")
                tableName = name
        }
        preview()
    }

    function preview() {
        if (active)
            view.previewColors(settings)
    }

    function apply() {
        view.adjustColors(settings)
    }

    onSettingsChanged: preview()
    // The graph of tone is measured only while the panel is open.
    Binding {
        target: panel.view
        property: "toneGraphEnabled"
        value: panel.active
    }
    onActiveChanged: if (!active) picking = false

    Connections {
        target: panel.view
        function onGrayPicked(result) {
            if (!panel.picking)
                return
            if (result.error) {
                panel.pickMessage = result.error
                return
            }
            panel.temperature = Math.round(result.temperature)
            panel.tint = Math.round(result.tint * 10) / 10
            panel.whiteOn = true
            panel.pickMessage = result.clamped ? "Beyond what white balance reaches: set as near as it goes." : ""
        }
    }

    // Kept as a way of working: which sections are folded, and the size of the patch.
    Settings {
        id: kept
        category: "Adjust"
        property bool whiteCollapsed: false
        property bool toneCollapsed: false
        property bool oklabCollapsed: false
        property bool detailCollapsed: false
        property bool lookCollapsed: false
        property int patchSize: 5
    }

    // The chooser of a colour table: made on first use, and kept so that it opens where it was
    // left. It is made by hand, so that it is not one of the rows of the panel.
    property FileChooser cubeDialog: null

    function chooseCube() {
        if (!cubeDialog)
            cubeDialog = cubeChooser.createObject(panel)
        cubeDialog.start("", "")
    }

    Component {
        id: cubeChooser
        AppFileChooser {
            title: "Load a Colour Table"
            types: [{ label: "Colour tables", extensions: ["cube"] }, { label: "All files", extensions: [] }]
            onChosen: (path) => {
                panel.message = panel.view.loadColorCube(urlOf(path))
                if (panel.message === "") {
                    panel.tableName = tables.nameOf(path)
                    // The first table loaded shows where the user keeps them.
                    if (Preferences.colorTablesFolder === "")
                        Preferences.colorTablesFolder = path.substring(0, path.lastIndexOf("/"))
                }
                panel.preview()
            }
        }
    }

    ToolSection {
        objectName: "adjustWhite"
        title: "White balance"
        collapsed: kept.whiteCollapsed
        onCollapseToggled: kept.whiteCollapsed = !kept.whiteCollapsed
        inUse: panel.whiteInUse
        switchable: true
        on: panel.whiteOn
        available: !panel.view.grayImage
        unavailableText: "Not for gray pictures"
        switchTip: "Off leaves white balance out and keeps its values"
        onSwitched: (on) => panel.whiteOn = on
        onResetRequested: panel.resetWhite()

        // Kelvins grow to the right, as in other programs, and the slider moves evenly in mireds.
        SliderRow {
            objectName: "adjustTemperature"
            label: "Temperature (K)"
            value: panel.temperature
            defaultValue: 6500
            from: 2000
            to: 15000
            stepSize: 50
            kind: SliderScale.Reciprocal
            stops: WhiteBalanceRamps.temperature()
            onModified: (value) => panel.temperature = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            objectName: "adjustTint"
            label: "Tint"
            value: panel.tint
            from: -100
            to: 100
            decimals: 1
            stops: WhiteBalanceRamps.tint()
            onModified: (value) => panel.tint = value
            onDoneEditing: panel.doneEditing()
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "adjustPickGray"
                focusPolicy: Qt.NoFocus
                text: "Pick Gray"
                // Shown pressed while picking, by the panel's state alone: a checkable button
                // would set its own state and lose the binding, and then look pressed after a
                // reset had stopped the picking.
                checked: panel.picking
                onClicked: {
                    panel.picking = !panel.picking
                    panel.pickMessage = ""
                }
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: panel.picking ? "Stop picking (Esc)"
                                            : "Click something that should be neutral, or drag a rectangle over it; click again or press Esc to stop"
            }
            Item { Layout.fillWidth: true }
            ComboBox {
                objectName: "adjustPatchSize"
                focusPolicy: Qt.NoFocus
                model: ["1 px", "5 px", "11 px", "21 px"]
                readonly property var sizes: [1, 5, 11, 21]
                currentIndex: Math.max(0, sizes.indexOf(panel.patchSize))
                onActivated: (index) => kept.patchSize = sizes[index]
            }
        }
        Label {
            objectName: "adjustPickMessage"
            visible: panel.pickMessage !== ""
            text: panel.pickMessage
            color: Theme.warning
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }

    // Exposure, then one curve on a pixel's tone in linear light right after it, so what exposure
    // pushed past white is still there for Whites and Highlights to bring back. Exposure is
    // applied with white balance, in one matrix, but set here, with the graph that shows it.
    ToolSection {
        objectName: "adjustTone"
        title: "Exposure and tone"
        collapsed: kept.toneCollapsed
        onCollapseToggled: kept.toneCollapsed = !kept.toneCollapsed
        inUse: panel.toneInUse
        switchable: true
        on: panel.toneOn
        switchTip: "Off leaves exposure and tone out and keeps their values"
        onSwitched: (on) => panel.toneOn = on
        onResetRequested: panel.resetTone()

        // Exposure and tone as one curve, in stops, over the tones before and after.
        ToneGraphView {
            objectName: "toneGraph"
            Layout.fillWidth: true
            Layout.preferredHeight: 110
            graph: panel.view.toneGraph
            // Where the slider pointed at acts.
            zone: whitesRow.engaged ? "whites" : highlightsRow.engaged ? "highlights"
                : midtonesRow.engaged ? "midtones" : shadowsRow.engaged ? "shadows"
                : blacksRow.engaged ? "blacks" : ""
        }
        // A gain in linear light, as a camera's: +1 is twice the light, black stays black.
        SliderRow {
            objectName: "adjustExposure"
            label: "Exposure (EV)"
            value: panel.exposure
            from: -3
            to: 3
            stepSize: 0.01
            decimals: 2
            onModified: (value) => panel.exposure = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            objectName: "adjustContrast"
            label: "Contrast"
            value: panel.contrast
            from: -100
            to: 100
            onModified: (value) => panel.contrast = value
            onDoneEditing: panel.doneEditing()
        }
        // From the lightest zone down, as white is at the top of the graph.
        SliderRow {
            id: whitesRow
            objectName: "adjustWhites"
            label: "Whites (EV)"
            value: panel.whites
            from: -2
            to: 2
            stepSize: 0.01
            decimals: 2
            onModified: (value) => panel.whites = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            id: highlightsRow
            objectName: "adjustHighlights"
            label: "Highlights (EV)"
            value: panel.highlights
            from: -2
            to: 2
            stepSize: 0.01
            decimals: 2
            onModified: (value) => panel.highlights = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            id: midtonesRow
            objectName: "adjustMidtones"
            label: "Midtones (EV)"
            value: panel.midtones
            from: -2
            to: 2
            stepSize: 0.01
            decimals: 2
            onModified: (value) => panel.midtones = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            id: shadowsRow
            objectName: "adjustShadows"
            label: "Shadows (EV)"
            value: panel.shadows
            from: -2
            to: 2
            stepSize: 0.01
            decimals: 2
            onModified: (value) => panel.shadows = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            id: blacksRow
            objectName: "adjustBlacks"
            label: "Blacks"
            value: panel.blacks
            from: -100
            to: 100
            onModified: (value) => panel.blacks = value
            onDoneEditing: panel.doneEditing()
        }
        // The zones read from a pixel's surroundings: a shadow is lifted as a whole and keeps its
        // texture. Blacks still read the pixel.
        SliderRow {
            objectName: "adjustLocal"
            label: "Local (%)"
            value: panel.local
            from: 0
            to: 100
            onModified: (value) => panel.local = value
            onDoneEditing: panel.doneEditing()
        }
    }

    // What reads a pixel's surroundings beyond the zones: the contrast of detail, and haze.
    ToolSection {
        objectName: "adjustDetail"
        title: "Local contrast"
        collapsed: kept.detailCollapsed
        onCollapseToggled: kept.detailCollapsed = !kept.detailCollapsed
        inUse: panel.detailInUse
        switchable: true
        on: panel.detailOn
        switchTip: "Off leaves local contrast out and keeps its values"
        onSwitched: (on) => panel.detailOn = on
        onResetRequested: panel.resetDetail()

        // Detail against its surroundings, most at middle tones; strong edges are kept as they are.
        SliderRow {
            objectName: "adjustClarity"
            label: "Clarity"
            value: panel.clarity
            from: -100
            to: 100
            onModified: (value) => panel.clarity = value
            onDoneEditing: panel.doneEditing()
        }
        // Haze taken away by the dark channel of the picture: distance gains contrast and colour,
        // the brightness is kept. Below 0 haze is added.
        SliderRow {
            objectName: "adjustHaze"
            label: "Haze"
            value: panel.haze
            from: -100
            to: 100
            onModified: (value) => panel.haze = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            objectName: "adjustHazeLimit"
            label: "Haze limit (×)"
            enabled: panel.haze !== 0
            value: panel.hazeLimit
            defaultValue: 2
            from: 1.2
            to: 2.5
            stepSize: 0.1
            decimals: 1
            onModified: (value) => panel.hazeLimit = value
            onDoneEditing: panel.doneEditing()
        }
        SliderRow {
            objectName: "adjustHazeSky"
            label: "Spare sky (%)"
            enabled: panel.haze > 0
            value: panel.hazeSky
            defaultValue: 50
            from: 0
            to: 100
            onModified: (value) => panel.hazeSky = value
            onDoneEditing: panel.doneEditing()
        }
    }

    ToolSection {
        objectName: "adjustOklab"
        title: "Colour"
        collapsed: kept.oklabCollapsed
        onCollapseToggled: kept.oklabCollapsed = !kept.oklabCollapsed
        available: !panel.view.grayImage
        unavailableText: "Not for gray pictures"
        inUse: panel.oklabInUse
        switchable: true
        on: panel.oklabOn
        switchTip: "Off leaves these out and keeps their values"
        onSwitched: (on) => panel.oklabOn = on
        onResetRequested: panel.resetOklab()

        SliderRow {
            objectName: "adjustSaturation"
            label: "Saturation (%)"
            enabled: !panel.view.grayImage
            value: panel.saturation
            defaultValue: 100
            from: 0
            to: 200
            onModified: (value) => panel.saturation = value
            onDoneEditing: panel.doneEditing()
        }

        // Livelier dull colours and the strong ones left alone, so nothing is pushed out of range;
        // lowering tames the strong ones most.
        SliderRow {
            objectName: "adjustVibrance"
            label: "Vibrance"
            enabled: !panel.view.grayImage
            value: panel.vibrance
            from: -100
            to: 100
            onModified: (value) => panel.vibrance = value
            onDoneEditing: panel.doneEditing()
        }
        CheckBox {
            objectName: "adjustProtectSkin"
            focusPolicy: Qt.NoFocus
            enabled: !panel.view.grayImage && panel.vibrance !== 0
            text: "Protect skin tones"
            checked: panel.protectSkin
            onToggled: panel.protectSkin = checked
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: "Vibrance acts at a third on the hues and dull colours of skin, light or dark. Off "
                          + "for pictures without people, where it would hold back wood, brick and autumn leaves."
        }

        CheckBox {
            objectName: "adjustGamutMap"
            focusPolicy: Qt.NoFocus
            enabled: !panel.view.grayImage
            text: "Fit strong colours by chroma"
            checked: panel.gamutMap
            onToggled: panel.gamutMap = checked
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: "Colours pushed beyond what the image can hold, here or by white balance, lose saturation "
                          + "and keep their lightness. Off, they are clipped per channel, which shifts hue and "
                          + "flattens detail."
        }
    }

    ToolSection {
        objectName: "adjustLook"
        title: "Colour table"
        available: !panel.view.grayImage
        unavailableText: "Not for gray pictures"
        collapsed: kept.lookCollapsed
        onCollapseToggled: kept.lookCollapsed = !kept.lookCollapsed
        inUse: panel.lookInUse
        switchable: true
        on: panel.lookOn
        switchTip: "Off leaves the table out and keeps it loaded"
        onSwitched: (on) => panel.lookOn = on
        onResetRequested: panel.resetLook()

        // The tables of the folder set in Settings, found by a few letters of their names; the
        // wheel over the box goes through them, to compare looks quickly.
        RowLayout {
            Layout.fillWidth: true
            SearchCombo {
                objectName: "adjustTableChoice"
                Layout.fillWidth: true
                names: ["None"].concat(tables.names)
                currentName: panel.tableName !== "" ? panel.tableName
                             : panel.view.colorCubeName !== "" ? panel.view.colorCubeName : "None"
                onPicked: (name) => panel.useTable(name === "None" ? "" : name)
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: (event) => {
                        panel.wheelTurn += event.angleDelta.y
                        const notches = Math.trunc(panel.wheelTurn / 120)
                        if (notches !== 0) {
                            panel.wheelTurn -= notches * 120
                            panel.useTable(tables.step(panel.tableName, -notches))
                        }
                    }
                }
            }
            Button {
                objectName: "adjustLoadCube"
                focusPolicy: Qt.NoFocus
                text: "Load .cube..."
                onClicked: panel.chooseCube()
            }
        }
        Label {
            objectName: "adjustTablesHint"
            Layout.fillWidth: true
            visible: Preferences.colorTablesFolder === ""
            wrapMode: Text.Wrap
            color: Theme.textMuted
            text: "Choose a folder of colour tables in Settings to pick them here."
        }
        // Looks are often made strong, to be toned down: the table's result mixed with the colour
        // before it.
        SliderRow {
            objectName: "adjustCubeStrength"
            label: "Strength (%)"
            enabled: panel.view.colorCubeName !== ""
            value: panel.cubeStrength
            defaultValue: 100
            from: 0
            to: 100
            onModified: (value) => panel.cubeStrength = value
            onDoneEditing: panel.doneEditing()
        }
        Label {
            visible: panel.message !== ""
            text: panel.message
            color: Theme.warning
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
