pragma Singleton

import QtCore
import QtQuick

// The frame as last set in the Frame dialog, which Batch Convert puts around its copies too.
QtObject {
    id: frame

    property alias outerWidth: kept.outerWidth
    property alias outerColour: kept.outerColour
    property alias middleWidth: kept.middleWidth
    property alias middleColour: kept.middleColour
    property alias innerWidth: kept.innerWidth
    property alias innerColour: kept.innerColour
    property alias shadow: kept.shadow
    property alias transparent: kept.transparent

    // As ImageView.frameImage and BrowseContext.convert take it.
    readonly property var look: ({
        frames: [{ width: outerWidth, colour: outerColour },
                 { width: middleWidth, colour: middleColour },
                 { width: innerWidth, colour: innerColour }],
        shadow: shadow,
        transparent: transparent
    })
    // "1 + 12 + 1 pixels, shadow 20", or empty if there is nothing to draw.
    readonly property string summary: {
        const widths = [outerWidth, middleWidth, innerWidth].filter(width => width > 0)
        const parts = widths.length > 0 ? [widths.join(" + ") + (widths.length === 1 && widths[0] === 1 ? " pixel" : " pixels")] : []
        return parts.concat(shadow > 0 ? ["shadow " + shadow] : []).join(", ")
    }

    readonly property Settings settings: Settings {
        id: kept
        category: "Frame"
        property int outerWidth: 1
        property color outerColour: "#404040"
        property int middleWidth: 12
        property color middleColour: "#ffffff"
        property int innerWidth: 1
        property color innerColour: "#a0a0a0"
        property int shadow: 0
        property bool transparent: false
    }
}
