import QtQuick
import QtQuick.Layouts
import ImageViewer

// Exposure, then one curve on a pixel's tone in linear light right after it, so what exposure
// pushed past white is still there for Whites and Highlights to bring back: the section of
// Adjust Colours and of Black and White. It keeps the values; the panel takes them from
// `settings` as previewColors reads them, and says whether the section is folded. Where the zones
// may be folded away, Exposure and Contrast stand alone, with a caption that opens the rest.
ToolSection {
    id: section

    required property ImageView view
    // What the names of its controls start with, as two panels hold one.
    required property string prefix
    property bool zonesFoldable: false
    property bool zonesCollapsed: false
    readonly property bool zonesShown: !zonesFoldable || !zonesCollapsed
    signal zonesToggled()
    signal doneEditing()

    // In stops, linear light times 2 to this power; for gray pictures too.
    property real exposure: 0
    // Tone in stops: gains for zones of tones, in EV; Blacks and Contrast from -100 to 100.
    property real contrast: 0
    property real highlights: 0
    property real midtones: 0
    property real shadows: 0
    property real whites: 0
    property real blacks: 0
    // Percent: how much the zones and Contrast read a pixel's surroundings rather than the pixel.
    property real local: 0

    readonly property bool zonesInUse: highlights !== 0 || midtones !== 0 || shadows !== 0 || whites !== 0 || blacks !== 0
    readonly property var settings: ({
        exposure: on ? exposure : 0, contrast: on ? contrast / 100 : 0, highlights: on ? highlights : 0,
        midtones: on ? midtones : 0, shadows: on ? shadows : 0, whites: on ? whites : 0,
        blacks: on ? blacks / 100 : 0, local: on ? local / 100 : 0
    })

    function reset() {
        exposure = 0
        contrast = 0
        highlights = 0
        midtones = 0
        shadows = 0
        whites = 0
        blacks = 0
        local = 0
    }

    objectName: prefix + "Tone"
    title: "Exposure and tone"
    inUse: exposure !== 0 || contrast !== 0 || local !== 0 || zonesInUse
    switchable: true
    switchTip: "Off leaves exposure and tone out and keeps their values"
    onSwitched: (on) => section.on = on
    onResetRequested: reset()

    // Exposure and tone as one curve, in stops, over the tones before and after. With the zones
    // where they may be folded, so that opening them moves nothing above their caption.
    component Graph: ToneGraphView {
        Layout.fillWidth: true
        Layout.preferredHeight: 138
        graph: section.view.toneGraph
        labelFont.pointSize: Theme.smallSize
        labelFont.family: Qt.application.font.family
        labelColor: Theme.textMuted
        // Where the slider pointed at acts.
        zone: whitesRow.engaged ? "whites" : highlightsRow.engaged ? "highlights"
            : midtonesRow.engaged ? "midtones" : shadowsRow.engaged ? "shadows"
            : blacksRow.engaged ? "blacks" : ""
    }
    Graph {
        objectName: section.zonesFoldable ? "" : "toneGraph"
        visible: !section.zonesFoldable
    }
    // A gain in linear light, as a camera's: +1 is twice the light, black stays black.
    SliderRow {
        objectName: section.prefix + "Exposure"
        label: "Exposure (EV)"
        value: section.exposure
        from: -3
        to: 3
        stepSize: 0.01
        decimals: 2
        onModified: (value) => section.exposure = value
        onDoneEditing: section.doneEditing()
    }
    SliderRow {
        objectName: section.prefix + "Contrast"
        label: "Contrast"
        value: section.contrast
        from: -100
        to: 100
        onModified: (value) => section.contrast = value
        onDoneEditing: section.doneEditing()
    }
    PaneHeader {
        objectName: section.prefix + "ZonesHeader"
        Layout.fillWidth: true
        visible: section.zonesFoldable
        text: "Zones"
        detail: section.zonesCollapsed && section.zonesInUse ? "In use" : ""
        collapsible: true
        collapsed: section.zonesCollapsed
        onToggled: section.zonesToggled()
    }
    Graph {
        objectName: section.zonesFoldable ? section.prefix + "ToneGraph" : ""
        visible: section.zonesFoldable && !section.zonesCollapsed
    }
    // From the lightest zone down, as white is at the top of the graph.
    SliderRow {
        id: whitesRow
        objectName: section.prefix + "Whites"
        label: "Whites (EV)"
        visible: section.zonesShown
        value: section.whites
        from: -2
        to: 2
        stepSize: 0.01
        decimals: 2
        onModified: (value) => section.whites = value
        onDoneEditing: section.doneEditing()
    }
    SliderRow {
        id: highlightsRow
        objectName: section.prefix + "Highlights"
        label: "Highlights (EV)"
        visible: section.zonesShown
        value: section.highlights
        from: -2
        to: 2
        stepSize: 0.01
        decimals: 2
        onModified: (value) => section.highlights = value
        onDoneEditing: section.doneEditing()
    }
    SliderRow {
        id: midtonesRow
        objectName: section.prefix + "Midtones"
        label: "Midtones (EV)"
        visible: section.zonesShown
        value: section.midtones
        from: -2
        to: 2
        stepSize: 0.01
        decimals: 2
        onModified: (value) => section.midtones = value
        onDoneEditing: section.doneEditing()
    }
    SliderRow {
        id: shadowsRow
        objectName: section.prefix + "Shadows"
        label: "Shadows (EV)"
        visible: section.zonesShown
        value: section.shadows
        from: -2
        to: 2
        stepSize: 0.01
        decimals: 2
        onModified: (value) => section.shadows = value
        onDoneEditing: section.doneEditing()
    }
    SliderRow {
        id: blacksRow
        objectName: section.prefix + "Blacks"
        label: "Blacks"
        visible: section.zonesShown
        value: section.blacks
        from: -100
        to: 100
        onModified: (value) => section.blacks = value
        onDoneEditing: section.doneEditing()
    }
    // The zones read from a pixel's surroundings: a shadow is lifted as a whole and keeps its
    // texture. Blacks still read the pixel. Hidden until it is tried on enough photos, so it
    // stays at 0.
    SliderRow {
        objectName: section.prefix + "Local"
        label: "Local (%)"
        visible: false
        value: section.local
        from: 0
        to: 100
        onModified: (value) => section.local = value
        onDoneEditing: section.doneEditing()
    }
}
