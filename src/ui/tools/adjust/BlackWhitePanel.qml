pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

// Black and White: the colours turned to gray, by a filter or by how bright each is to become,
// then exposure, tone and local contrast of that gray, shown over the picture by the view's
// shader while they change and applied as one edit. Sections are stacked in the order they
// apply, but for Haze. A picture that is gray already takes all but the colours and Haze.
ToolPanel {
    id: panel

    title: "Black and White"
    applyName: "bwApply"
    applyEnabled: panel.changes
    extraText: "Reset"
    onExtraRequested: panel.reset()

    required property ImageView view
    // While the tool is open; only then do changes show over the picture.
    property bool active: false

    // Stops for each colour of GrayMixer.colours.
    property var mix: GrayMixer.filterStops(0)
    readonly property int filter: GrayMixer.filterOf(mix)
    // Colours are lightened and darkened by dragging on the picture.
    property bool picking: false
    property string pickMessage

    property alias exposure: toneSection.exposure
    property alias contrast: toneSection.contrast
    // -100 to 100: haze taken from the colours before they are mixed, then the contrast of detail and
    // of whole areas.
    property real haze: 0
    property real clarity: 0
    property real areaContrast: 0
    // -100 to 100: areas darker than the middle, and lighter, each made darker or lighter as a whole.
    property real darkAreas: 0
    property real lightAreas: 0

    // Sections switched off keep their values but are left out; the picture is gray either way.
    property bool mixOn: true
    property bool detailOn: true

    readonly property bool mixInUse: !view.grayImage && filter !== 0
    readonly property bool detailInUse: clarity !== 0 || (haze !== 0 && !view.grayImage) || areaContrast !== 0 || darkAreas !== 0 || lightAreas !== 0
    readonly property var settings: Object.assign({}, toneSection.settings, {
        grayMix: mixOn ? mix : GrayMixer.filterStops(0),
        haze: detailOn && !view.grayImage ? haze / 100 : 0,
        clarity: detailOn ? clarity / 100 : 0, areaContrast: detailOn ? areaContrast / 100 : 0,
        darkAreas: detailOn ? darkAreas / 100 : 0, lightAreas: detailOn ? lightAreas / 100 : 0,
        cube: false
    })
    readonly property bool changes: !view.grayImage || (toneSection.on && toneSection.inUse) || (detailOn && detailInUse)

    function start() {
        reset()
        preview()  // gray from the start, though no value has changed
    }

    function reset() {
        resetMix()
        toneSection.reset()
        resetDetail()
        mixOn = true
        toneSection.on = true
        detailOn = true
        picking = false
    }

    function resetMix() {
        mix = GrayMixer.filterStops(0)
        pickMessage = ""
    }

    function resetDetail() {
        clarity = 0
        haze = 0
        areaContrast = 0
        darkAreas = 0
        lightAreas = 0
    }

    function setColour(index, stops) {
        const changed = mix.slice()
        changed[index] = stops
        mix = changed
    }

    function preview() {
        if (active)
            view.previewColors(settings)
    }

    function apply() {
        view.adjustColors(settings)
    }

    onSettingsChanged: preview()
    onActiveChanged: if (!active) picking = false

    // The graph of tone is measured only while it shows.
    Binding {
        target: panel.view
        property: "toneGraphEnabled"
        value: true
        when: panel.active && !toneSection.collapsed && toneSection.zonesShown
    }

    // A drag on the picture: what colour it started on comes from a worker, so the drag may be
    // under way by then and is taken up from where it is.
    QtObject {
        id: drag
        property var from: []
        property var weights: null
        property real stops: 0

        function take() {
            if (weights)
                panel.mix = GrayMixer.moved(from, weights, stops)
        }
    }

    function dragStarted(patch) {
        drag.from = mix
        drag.weights = null
        drag.stops = 0
        pickMessage = ""
        view.pickMixColour(patch)
    }

    function dragMoved(stops) {
        drag.stops = stops
        drag.take()
    }

    Connections {
        target: panel.view
        function onMixColourPicked(result) {
            if (!panel.picking)
                return
            if (result.error) {
                panel.pickMessage = result.error
            } else if (result.presence < 0.1) {
                panel.pickMessage = "That is gray already: use Exposure and tone for it."
            } else {
                panel.mixOn = true
                drag.weights = result.weights
                if (drag.stops !== 0)
                    drag.take()
            }
        }
    }

    // Kept as a way of working: which sections are folded.
    Settings {
        id: kept
        category: "BlackWhite"
        property bool mixCollapsed: false
        property bool coloursCollapsed: true
        property bool toneCollapsed: false
        property bool zonesCollapsed: true
        property bool detailCollapsed: false
    }

    ToolSection {
        objectName: "bwMix"
        title: "Colours to gray"
        collapsed: kept.mixCollapsed
        onCollapseToggled: kept.mixCollapsed = !kept.mixCollapsed
        inUse: panel.mixInUse
        switchable: true
        on: panel.mixOn
        available: !panel.view.grayImage
        unavailableText: "The picture is gray"
        switchTip: "Off leaves the filter out and keeps its values"
        onSwitched: (on) => panel.mixOn = on
        onResetRequested: panel.resetMix()

        RowLayout {
            Layout.fillWidth: true
            Label { text: "Filter" }
            ComboBox {
                objectName: "bwFilter"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                Accessible.name: "Filter"
                // Set by hand is shown while it is so, and is not there to choose.
                model: panel.filter < 0 ? GrayMixer.filters.concat(["Custom"]) : GrayMixer.filters
                currentIndex: panel.filter < 0 ? GrayMixer.filters.length : panel.filter
                onActivated: (index) => {
                    if (index < GrayMixer.filters.length)
                        panel.mix = GrayMixer.filterStops(index)
                    currentIndex = Qt.binding(() => panel.filter < 0 ? GrayMixer.filters.length : panel.filter)
                }
                ToolTip.visible: hovered && !popup.visible
                ToolTip.delay: 600
                ToolTip.text: "Lightens its own colour and darkens those across from it, as glass before the lens would: "
                              + "yellow to red darken a blue sky more and more"
            }
            Button {
                objectName: "bwPick"
                focusPolicy: Qt.NoFocus
                text: "On Picture"
                checked: panel.picking
                onClicked: {
                    panel.picking = !panel.picking
                    panel.pickMessage = ""
                }
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: panel.picking ? "Stop (Esc)"
                                            : "Press on a colour in the picture and drag up to lighten it, down to darken it"
            }
        }
        Label {
            objectName: "bwPickMessage"
            visible: panel.pickMessage !== ""
            text: panel.pickMessage
            color: Theme.warning
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        PaneHeader {
            objectName: "bwColoursHeader"
            Layout.fillWidth: true
            text: "Colours"
            collapsible: true
            collapsed: kept.coloursCollapsed
            onToggled: kept.coloursCollapsed = !kept.coloursCollapsed
        }
        Repeater {
            model: GrayMixer.colours
            SliderRow {
                required property int index
                required property string modelData
                objectName: "bw" + modelData
                visible: !kept.coloursCollapsed
                label: modelData + " (EV)"
                value: panel.mix[index]
                from: -GrayMixer.most
                to: GrayMixer.most
                stepSize: 0.01
                decimals: 2
                onModified: (value) => panel.setColour(index, value)
                onDoneEditing: panel.doneEditing()
            }
        }
    }

    ToneSection {
        id: toneSection
        prefix: "bw"
        view: panel.view
        collapsed: kept.toneCollapsed
        onCollapseToggled: kept.toneCollapsed = !kept.toneCollapsed
        zonesFoldable: true
        zonesCollapsed: kept.zonesCollapsed
        onZonesToggled: kept.zonesCollapsed = !kept.zonesCollapsed
        onDoneEditing: panel.doneEditing()
    }

    ToolSection {
        objectName: "bwDetail"
        title: "Local contrast"
        collapsed: kept.detailCollapsed
        onCollapseToggled: kept.detailCollapsed = !kept.detailCollapsed
        inUse: panel.detailInUse
        switchable: true
        on: panel.detailOn
        switchTip: "Off leaves local contrast out and keeps its values"
        onSwitched: (on) => panel.detailOn = on
        onResetRequested: panel.resetDetail()

        // Of the gray, so that an edge the filter makes is an edge here too.
        SliderRow {
            objectName: "bwClarity"
            label: "Clarity"
            value: panel.clarity
            from: -100
            to: 100
            onModified: (value) => panel.clarity = value
            onDoneEditing: panel.doneEditing()
        }
        // Here with its like, as in Adjust Colours, though it is applied before the colours are
        // mixed, while there is colour to know haze by; so a gray picture has none to take.
        SliderRow {
            objectName: "bwHaze"
            label: "Haze"
            enabled: !panel.view.grayImage
            value: panel.haze
            from: -100
            to: 100
            onModified: (value) => panel.haze = value
            onDoneEditing: panel.doneEditing()
        }
        // Hills apart from fog, clouds from sky, with their texture as it was.
        SliderRow {
            objectName: "bwAreaContrast"
            label: "Area contrast"
            value: panel.areaContrast
            from: -100
            to: 100
            onModified: (value) => panel.areaContrast = value
            onDoneEditing: panel.doneEditing()
        }
        // A dark street lightened as a whole, its texture kept and the sky over it as it was.
        SliderRow {
            objectName: "bwDarkAreas"
            label: "Dark areas"
            value: panel.darkAreas
            from: -100
            to: 100
            onModified: (value) => panel.darkAreas = value
            onDoneEditing: panel.doneEditing()
        }
        // A pale sky darkened so that its clouds show, the street under it as it was.
        SliderRow {
            objectName: "bwLightAreas"
            label: "Light areas"
            value: panel.lightAreas
            from: -100
            to: 100
            onModified: (value) => panel.lightAreas = value
            onDoneEditing: panel.doneEditing()
        }
    }
}
