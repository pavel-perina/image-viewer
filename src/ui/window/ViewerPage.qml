import QtCore
import QtQuick
import QtQuick.Controls
import ImageViewer

// The large image view. Loads only while active, so it costs nothing while browsing.
Rectangle {
    id: page

    required property BrowseContext context
    required property bool active
    // At full screen the panel follows the mouse at the right edge of the screen. Otherwise
    // it is toggled, and panelPinned holds that choice.
    required property bool fullScreen
    // Runs what would leave an edited image once its changes are saved or given up.
    property var guard: (proceed) => proceed()
    readonly property ImageView view: surface.view
    // The picture shown and the one it is compared with, in the comparison.
    readonly property ImageSurface surface: comparison.main
    readonly property ImageSurface otherSurface: comparison.other
    // A view may override these for an embedded view or a test; defaults follow preferences.
    property bool panelPinned: Preferences.panelPinned
    property bool panelAnimated: Preferences.panelAnimated
    // Always on in the program; off only to compare with bilinear, as the GPU tests do.
    property bool sharpResampling: true
    property bool panelRevealed: false
    readonly property bool panelShown: fullScreen ? panelRevealed : panelPinned
    // The tool at work, one at a time: "crop", "probe", "straighten", "adjust", "blackWhite" or "annotate",
    // or none. Its panel takes the place of the info panel, at full screen too.
    property string tool: ""
    readonly property bool toolActive: tool !== ""
    readonly property bool cropping: tool === "crop"
    readonly property bool probing: tool === "probe"
    readonly property bool straightening: tool === "straighten"
    // The two tools that change the look, shown by the colour preview: they compare, show the
    // histogram and end alike, and differ in their panel.
    readonly property bool adjusting: tool === "adjust" || tool === "blackWhite"
    readonly property var lookPanel: tool === "blackWhite" ? blackWhitePanel : adjustPanel
    readonly property bool annotating: tool === "annotate"
    // The panel at the right edge: the tool's, or the info panel with no tool.
    readonly property Item sidePanel: cropping ? cropPanel : probing ? probePanel : straightening ? straightenPanel
                                    : adjusting ? lookPanel : annotating ? annotatePanel : panel
    readonly property bool toolPanelShown: fullScreen ? panelRevealed : true
    // Whether Enter applies the tool at work. The probe has nothing to apply, and a field or
    // slider of the tool's panel that has the keys takes Enter for its own, then gives them back.
    readonly property bool enterApplies: toolActive && !probing && !sidePanel.editing
    // Comparing two pictures of the same size, one each side of a line: "edit" for before and
    // after editing, "files" for the selected files, a favourite against each of the others in
    // turn. Not a tool, so it goes with Adjust Colours.
    property string comparing: ""
    readonly property alias compareSet: compareSet
    // The two pictures each in half the room rather than over each other; remembered.
    property alias sideBySide: compareSettings.sideBySide
    readonly property bool showingSideBySide: comparison.showingSideBySide

    Settings {
        id: compareSettings
        category: "Compare"
        property bool sideBySide: false
    }
    // What the picture is shown on where its look is judged, in Adjust and while pictures are
    // compared: "room", the whole room on the dark gray, or "black", "gray" or "white" with a
    // margin; a line around the picture of so many pixels, and a shadow. Viewing has it only when
    // asked, for icons and screenshots, and the tools of shape never, as it takes their room.
    property alias surround: stageSettings.surround
    property alias frameWidth: stageSettings.frameWidth
    property alias frameShadow: stageSettings.frameShadow
    property alias surroundWhileViewing: stageSettings.viewing
    readonly property bool staged: surround !== "room"
        && (adjusting || (!toolActive && (comparing !== "" || surroundWhileViewing)))

    Settings {
        id: stageSettings
        category: "Stage"
        property string surround: "room"
        property int frameWidth: 0
        property bool frameShadow: true
        property bool viewing: false
    }
    // Shows the picture before editing alone while it is true, as while holding a key.
    property bool holdingOriginal: false
    property bool comparingForHold: false  // started by holding, so letting go ends it
    // The pictures left out for their size since the notice last went, named in it together.
    property var leftOutForSize: []
    // Before is the picture as it was before the colour preview while adjusting, otherwise the
    // file without edits.
    readonly property bool canCompareEdit: view.status === ImageView.Ready && (view.modified || adjusting)
                                           && !cropping && !straightening && !annotating

    function startBeforeAfter() {
        if (!canCompareEdit)
            return false
        stopProbe()
        otherSurface.view.showPictureOf(view, !adjusting)
        comparison.firstLabel = "Before"
        comparison.secondLabel = "After"
        comparing = "edit"
        return true
    }

    // Comparing files, the candidate alone, to step through them one at a time.
    property bool candidateAlone: false
    // The button over a comparison of files that shows the favourite while held.
    readonly property bool favouriteHeld: floatingModes.originalHeld
    // How pictures are compared: "one", "over" or "side". One for before and after is the end of it.
    readonly property string compareMode: comparing === "" || comparingForHold || candidateAlone ? "one"
                                          : sideBySide ? "side" : "over"
    function showCompareMode(mode) {
        if (comparing === "files") {
            candidateAlone = mode === "one"
            if (mode !== "one")
                sideBySide = mode === "side"
            return
        }
        if (mode === "one") {
            if (comparing === "edit")
                stopCompare()
            return
        }
        sideBySide = mode === "side"
        if (comparing === "")
            startBeforeAfter()
    }

    function toggleBeforeAfter() {
        if (comparing === "edit")
            stopCompare()
        else
            startBeforeAfter()
    }

    // The selected files, which have to be the same size: the image shown is the first
    // candidate, and the favourite another of them.
    function compareSelected(paths) {
        if (view.status !== ImageView.Ready || !compareSet.start(paths, view.source))
            return
        if (!adjusting)
            leaveTool()  // comparing goes with Adjust Colours, and with no other tool
        comparing = "files"
        showCompared()
    }

    function fileName(path) { return path.substring(path.lastIndexOf("/") + 1) }

    // The favourite left of the line, the candidate as the image shown, right of it.
    function showCompared() {
        otherSurface.source = compareSet.favourite
        comparison.firstLabel = "Favourite: " + fileName(compareSet.favourite)
        comparison.secondLabel = fileName(compareSet.candidate)
                + (compareSet.candidateCount > 1 ? "  \u00b7  " + compareSet.candidateNumber + " of " + compareSet.candidateCount : "")
        if (page.context.currentPath !== compareSet.candidate)
            page.context.showKeepingSelection(compareSet.candidate)
    }

    // Each leaves the candidate shown, so edits to it are saved or given up first.
    function stepCandidate(by) {
        if (comparing === "files" && compareSet.candidateCount > 1)
            guard(() => { compareSet.step(by); showCompared() })
    }
    // With one candidate it would only swap the sides.
    function makeFavourite() {
        if (comparing === "files" && compareSet.candidateCount > 1)
            guard(() => { compareSet.makeFavourite(); showCompared() })
    }
    function dropCandidate() {
        if (comparing === "files" && compareSet.candidateCount > 1)
            guard(() => { compareSet.drop(); showCompared() })
    }

    // Ends comparing files with the favourite shown and selected alone, so that what to do with
    // the choice, or with the others, is a command away.
    function finishCompare() {
        if (comparing !== "files") {
            stopCompare()
            return
        }
        const favourite = compareSet.favourite
        guard(() => {
            stopCompare()
            if (page.context.showKeepingSelection(favourite))
                page.context.clickFile(page.context.currentIndex)
        })
    }

    function stopCompare() {
        comparing = ""
        comparingForHold = false
        candidateAlone = false
        otherSurface.source = ""
        compareSet.clear()
    }

    onHoldingOriginalChanged: {
        if (holdingOriginal && comparing === "")
            comparingForHold = startBeforeAfter()
        else if (!holdingOriginal && comparingForHold)
            stopCompare()
    }

    // "a.jpg differs ... it", "a.jpg and b.jpg differ ... they", "a.jpg, b.jpg and c.jpg differ ...".
    function leftOutText(names) {
        const one = names.length === 1
        const listed = one ? names[0] : names.slice(0, -1).join(", ") + " and " + names[names.length - 1]
        return listed + (one ? " differs" : " differ") + " in size from the favourite, so " + (one ? "it is" : "they are") + " left out."
    }

    // Pictures of different sizes cannot be lined up, which shows only once both have loaded.
    function checkCompareSizes() {
        const a = surface.view
        const b = otherSurface.view
        if (comparing === "" || a.status === ImageView.Loading || b.status === ImageView.Loading)
            return
        if (a.status !== ImageView.Ready || b.status !== ImageView.Ready) {
            stopCompare()
        } else if (a.imageWidth !== b.imageWidth || a.imageHeight !== b.imageHeight) {
            if (comparing === "files" && compareSet.candidateCount > 1) {
                // One of several is left out, and the rest go on; it has just opened, unedited.
                leftOutForSize = (compareNotice.visible ? leftOutForSize : []).concat([fileName(compareSet.candidate)])
                compareNotice.show("warning", leftOutText(leftOutForSize))
                compareSet.drop()
                showCompared()
                return
            }
            compareNotice.show("error", comparing === "edit" ? "The edited picture differs in size from the original, so they cannot be compared."
                                                             : "The pictures differ in size, so they cannot be compared.")
            stopCompare()
        }
    }

    // Ends the tool at work, if any, without applying it. Starting a tool leaves the one
    // before it this way, so there is never more than one.
    function leaveTool() {
        cancelAdjust()
        cancelAnnotate()
        tool = ""
    }

    // No tool, if it was this one.
    function drop(name) {
        if (tool === name)
            tool = ""
    }

    function startAdjust() {
        if (!view.editable || view.status !== ImageView.Ready)
            return
        leaveTool()
        tool = "adjust"
        adjustPanel.start()
    }

    function startBlackWhite() {
        if (!view.editable || view.status !== ImageView.Ready)
            return
        leaveTool()
        tool = "blackWhite"
        blackWhitePanel.start()
    }

    function applyAdjust() {
        // Before was the picture before the preview, which applying makes neither the original
        // nor the result; the second view lets go of it, as on Cancel.
        if (comparing === "edit")
            stopCompare()
        const applied = lookPanel
        drop("adjust")
        drop("blackWhite")
        if (applied.changes)
            applied.apply()
        else
            view.endColorPreview()
    }

    function cancelAdjust() {
        if (adjusting && comparing === "edit")
            stopCompare()  // before and after would be the same
        drop("adjust")
        drop("blackWhite")
        view.endColorPreview()
    }

    function startStraighten() {
        if (!view.editable || view.status !== ImageView.Ready)
            return
        stopCompare()
        leaveTool()
        tool = "straighten"
        straightenPanel.start()
        straightenOverlay.forceActiveFocus()
    }

    function applyStraighten() {
        const p = straightenPanel
        drop("straighten")
        if (p.changes)
            view.straighten(p.roll, p.pitch, p.yaw, p.focal, straightenOverlay.keepRatio, straightenOverlay.crop)
    }

    function cancelStraighten() {
        drop("straighten")
    }

    function startProbe() {
        if (view.status !== ImageView.Ready)
            return
        leaveTool()
        tool = "probe"
        probeArea.forceActiveFocus()
    }

    function stopProbe() {
        drop("probe")
    }

    function copyProbedHex() {
        if (probePanel.shown)
            probePanel.copy(probePanel.shown.hex)
    }

    function startCrop() {
        if (!view.editable || view.status !== ImageView.Ready)
            return
        stopCompare()
        leaveTool()
        tool = "crop"
        cropPanel.start()
        cropOverlay.forceActiveFocus()
    }

    function applyCrop() {
        const rect = cropOverlay.cropRect
        drop("crop")
        view.crop(rect)
    }

    function cancelCrop() {
        drop("crop")
    }

    function startAnnotate() {
        if (!view.editable || view.status !== ImageView.Ready)
            return
        stopCompare()
        leaveTool()
        tool = "annotate"
        view.prepareDraw()
        annotateOverlay.forceActiveFocus()
    }

    function applyAnnotate() {
        drop("annotate")
        view.endDraw()
        annotateOverlay.apply()
    }

    // Leaves without drawing anything into the picture.
    function cancelAnnotate() {
        drop("annotate")
        view.endDraw()
        annotateOverlay.clear()
    }

    // Applies the tool at work, as Enter does.
    function applyTool() {
        if (cropping)
            applyCrop()
        else if (straightening)
            applyStraighten()
        else if (adjusting)
            applyAdjust()
        else if (annotating)
            applyAnnotate()
    }

    // What Esc does on this page, one step at a time: a tool that edits is given up, then a
    // comparison ends, then the probe. False when there was nothing to leave.
    function stepBack() {
        if (annotating)
            escapeAnnotate()
        else if (adjusting && lookPanel.picking)
            lookPanel.picking = false  // Esc stops picking first, and leaves only after
        else if (toolActive && !probing)
            leaveTool()
        else if (comparing !== "")
            finishCompare()
        else if (probing)
            stopProbe()
        else
            return false
        return true
    }

    // Esc lets go of the shape selected first, and leaves only with none.
    function escapeAnnotate() {
        if (annotateOverlay.selected >= 0)
            annotateOverlay.deselect()
        else
            cancelAnnotate()
    }

    signal fileMenuRequested()

    color: Theme.imageBackground

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: page.fileMenuRequested()
    }

    ComparisonView {
        id: comparison
        objectName: "comparisonView"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        // The panel takes room from the image, except at full screen where it comes and goes
        // with the mouse, and refitting the image each time would be restless.
        anchors.right: page.fullScreen ? parent.right : page.sidePanel.left
        comparing: page.comparing !== ""
        // The candidate alone is over the favourite, which holding Original shows instead.
        sideBySide: page.sideBySide && !page.candidateAlone
        secondOnly: page.candidateAlone
        showsCamera: page.comparing === "files"
        firstOnly: page.holdingOriginal
        sharp: page.sharpResampling
        source: page.active ? page.context.currentPath : ""
        histogramEnabled: (page.panelShown && !page.toolActive) || page.adjusting
        preparingAdjustments: page.adjusting
        wheelNavigates: (!page.toolActive && page.comparing === "") || page.comparing === "files"
        otherWheelNavigates: page.comparing === "files"
        staged: page.staged
        surroundColor: page.surround === "black" ? Theme.surroundBlack
                       : page.surround === "white" ? Theme.surroundWhite : Theme.surroundGray
        // About a centimetre on the screen, enough of the surround to judge the picture against.
        margin: Math.max(16, Math.round(Screen.pixelDensity * 10))
        frameWidth: page.frameWidth
        frameColor: page.surround === "white" ? Theme.pictureLineOnWhite : Theme.pictureLine
        shadow: page.frameShadow
    }

    // Where the picture shown is, for what lies over it: the tools and the buttons of a comparison.
    Item {
        id: surfaceArea
        x: comparison.x + page.surface.x
        y: comparison.y + page.surface.y
        width: page.surface.width
        height: page.surface.height
    }

    Connections {
        target: surface.view
        function onStatusChanged() { page.checkCompareSizes() }
    }
    Connections {
        target: otherSurface.view
        function onStatusChanged() { page.checkCompareSizes() }
        function onNavigateRequested(steps) { page.stepCandidate(steps) }
    }

    CompareSet { id: compareSet }

    // Over the right picture, under its name: the layout, and when comparing files the way to the
    // other candidates and the choice between the two. Not while only held to see the original.
    Rectangle {
        objectName: "compareButtons"
        anchors.right: surfaceArea.right
        anchors.top: surfaceArea.top
        anchors.rightMargin: 8
        anchors.topMargin: comparison.splitter.labelsBottom + 4
        // Before and after while a tool is open has these in the window's bar.
        visible: page.comparing === "files" || (page.comparing === "edit" && !page.holdingOriginal && !page.toolActive)
        width: compareRow.implicitWidth + 8
        height: compareRow.implicitHeight + 8
        color: Theme.badge
        radius: Theme.controlRadius
        Row {
            id: compareRow
            anchors.centerIn: parent
            spacing: 2
            CompareModeButtons {
                id: floatingModes
                objectName: "floatingCompareModes"
                mode: page.compareMode
                // Files: the favourite while held, with the candidate alone. Before and after
                // without a tool: the window's bar has Original.
                offersOriginal: page.comparing === "files"
                originalText: "Favourite (hold)"
                onChosen: (mode) => page.showCompareMode(mode)
            }
            ToolSeparator {}
            IconButton {
                objectName: "comparePrevious"
                iconName: "image-previous"
                text: "Previous Candidate"
                visible: compareSet.candidateCount > 1
                onClicked: page.stepCandidate(-1)
            }
            IconButton {
                objectName: "compareFavourite"
                iconName: "non-starred"
                text: "Make Favourite (K)"
                visible: compareSet.candidateCount > 1
                onClicked: page.makeFavourite()
            }
            IconButton {
                objectName: "compareDrop"
                iconName: "leave-out"
                text: "Leave Out of Comparison (N)"
                visible: compareSet.candidateCount > 1
                onClicked: page.dropCandidate()
            }
            IconButton {
                objectName: "compareLineUp"
                iconName: "line-up"
                text: "Line Up Again (a drag with Shift moves one picture alone)"
                enabled: surface.view.shifted || otherSurface.view.shifted
                visible: page.comparing === "files" || enabled
                onClicked: surface.view.resetShift()
            }
            IconButton {
                objectName: "compareNext"
                iconName: "image-next"
                text: "Next Candidate"
                visible: compareSet.candidateCount > 1
                onClicked: page.stepCandidate(1)
            }
        }
    }

    // Below the labels and buttons of a comparison, so that it covers none of them.
    Notice {
        id: compareNotice
        objectName: "compareNotice"
        anchors.horizontalCenter: surfaceArea.horizontalCenter
        anchors.top: surfaceArea.top
        anchors.topMargin: comparison.splitter.labelsBottom + 12
        maxTextWidth: Math.min(560, surface.width - 160)
    }

    ProbeOverlay {
        id: probeArea
        objectName: "probeArea"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        visible: page.probing
        enabled: page.probing
        onPixelChanged: probePanel.probed = pixel
        onPicked: (pixel) => probePanel.remember(pixel)
    }

    // Picking something neutral for the white balance of Adjust.
    GrayPickOverlay {
        id: grayPick
        objectName: "grayPick"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        visible: page.tool === "adjust" && adjustPanel.picking
        enabled: visible
        patchSize: adjustPanel.patchSize
        onVisibleChanged: if (!visible) clear()
    }

    // Lightening and darkening a colour of Black and White on the picture.
    GrayMixOverlay {
        id: grayMixOverlay
        objectName: "grayMixOverlay"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        visible: page.tool === "blackWhite" && blackWhitePanel.picking
        enabled: visible
        onPicked: (patch) => blackWhitePanel.dragStarted(patch)
        onMoved: (stops) => blackWhitePanel.dragMoved(stops)
    }

    OverlayStyle {
        id: overlayStyle
        line: Theme.toolLine
        outline: Theme.toolOutline
        dim: Theme.toolDim
        faint: Theme.toolFaint
        surround: Theme.imageBackground
    }

    CropOverlay {
        id: cropOverlay
        objectName: "cropOverlay"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        visible: page.cropping
        enabled: page.cropping
    }

    StraightenOverlay {
        id: straightenOverlay
        objectName: "straightenOverlay"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        verticalColor: Theme.guideVertical
        horizontalColor: Theme.guideHorizontal
        visible: page.straightening
        enabled: page.straightening
    }

    AnnotateOverlay {
        id: annotateOverlay
        objectName: "annotateOverlay"
        anchors.fill: surfaceArea
        view: surface.view
        style: overlayStyle
        visible: page.annotating
        enabled: page.annotating
    }

    // Leaving the image ends any tool. An edit that changes it ends all but the probe, which
    // reads whatever is shown.
    Connections {
        target: surface.view
        function onSourceChanged() {
            // The view has dropped its colour preview with the picture.
            page.cancelAnnotate()
            page.tool = ""
            // Another candidate goes on comparing; any other image ends it.
            if (page.comparing !== "files" || surface.view.source !== compareSet.candidate)
                page.stopCompare()
        }
        function onStatusChanged() {
            if (surface.view.status !== ImageView.Ready) {
                // Adjust that was applied has left already, and its preview stays up until
                // the edited picture takes its place: only one still at work is cancelled.
                if (page.adjusting)
                    page.cancelAdjust()
                page.cancelAnnotate()
                if (!page.probing)
                    page.tool = ""
                probeArea.clear()  // its pixel may be elsewhere in what comes
            }
        }
    }
    onActiveChanged: if (!active) { leaveTool(); stopCompare() }

    Connections {
        target: page.context
        function onFilesEdited(paths) { surface.reloadIfAmong(paths) }
    }

    Connections {
        target: surface.view
        function onNavigateRequested(steps) {
            if (page.comparing === "files") {
                page.stepCandidate(steps)
                return
            }
            const last = page.context.fileCount - 1
            const index = Math.max(0, Math.min(last, page.context.currentIndex + steps))
            if (index !== page.context.currentIndex)
                page.guard(() => page.context.setCurrentIndex(index))
        }
    }

    readonly property int edgeMargin: 12

    // Passive, so it does not take the mouse away from panning and zooming in the view.
    HoverHandler {
        onPointChanged: {
            const x = point.position.x
            if (x >= page.width - page.edgeMargin)
                page.panelRevealed = true
            else if (x < page.width - page.sidePanel.width - page.edgeMargin)
                page.panelRevealed = false
        }
    }

    onFullScreenChanged: panelRevealed = false

    InfoPanel {
        id: panel
        view: surface.view
        // Named by the summary too, which changes with every scan. Not while another picture is shown,
        // as when comparing.
        files: page.context.summary !== "" && surface.view.source === page.context.currentPath
               ? page.context.photoFiles([page.context.currentPath]).map(path => path.substring(path.lastIndexOf("/") + 1)) : []
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        // Slid by how far it is in, not by x, so that it keeps to the edge as the window is
        // resized, as a tool's panel does.
        property real shown: page.panelShown && !page.toolActive ? 1 : 0
        Behavior on shown {
            enabled: page.panelAnimated
            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
        }
        x: page.width - width * shown
        visible: shown > 0
    }

    CropPanel {
        id: cropPanel
        objectName: "cropPanel"
        overlay: cropOverlay
        view: surface.view
        revealed: page.cropping && page.toolPanelShown
        animated: page.panelAnimated
        onApplyRequested: page.applyCrop()
        onCancelRequested: page.cancelCrop()
        onDoneEditing: cropOverlay.forceActiveFocus()
    }

    AnnotatePanel {
        id: annotatePanel
        objectName: "annotatePanel"
        overlay: annotateOverlay
        revealed: page.annotating && page.toolPanelShown
        animated: page.panelAnimated
        onApplyRequested: page.applyAnnotate()
        onCancelRequested: page.cancelAnnotate()
        onDoneEditing: annotateOverlay.forceActiveFocus()
    }

    StraightenPanel {
        id: straightenPanel
        objectName: "straightenPanel"
        overlay: straightenOverlay
        view: surface.view
        revealed: page.straightening && page.toolPanelShown
        animated: page.panelAnimated
        onApplyRequested: page.applyStraighten()
        onCancelRequested: page.cancelStraighten()
        onDoneEditing: straightenOverlay.forceActiveFocus()
    }

    AdjustPanel {
        id: adjustPanel
        objectName: "adjustPanel"
        view: surface.view
        active: page.tool === "adjust"
        revealed: active && page.toolPanelShown
        animated: page.panelAnimated
        onApplyRequested: page.applyAdjust()
        onCancelRequested: page.cancelAdjust()
        onDoneEditing: (grayPick.visible ? grayPick : surface).forceActiveFocus()
    }

    BlackWhitePanel {
        id: blackWhitePanel
        objectName: "blackWhitePanel"
        view: surface.view
        active: page.tool === "blackWhite"
        revealed: active && page.toolPanelShown
        animated: page.panelAnimated
        onApplyRequested: page.applyAdjust()
        onCancelRequested: page.cancelAdjust()
        onDoneEditing: (grayMixOverlay.visible ? grayMixOverlay : surface).forceActiveFocus()
    }

    ProbePanel {
        id: probePanel
        objectName: "probePanel"
        context: page.context
        revealed: page.probing && page.toolPanelShown
        animated: page.panelAnimated
    }

    // The panel can match the image surround. Draw the divider inside its margin
    // so the image keeps its full viewport, including while the panel slides.
    Rectangle {
        x: page.sidePanel.x
        width: 1
        height: page.height
        color: Theme.dark
        visible: page.sidePanel.visible
    }

    // Large images without reduced versions take a moment. Quick switches between ordinary
    // images finish before this delay, so they do not flicker.
    property bool loadingIsSlow: false

    Timer {
        interval: 300
        running: surface.view.status === ImageView.Loading
        onRunningChanged: if (running) page.loadingIsSlow = false
        onTriggered: page.loadingIsSlow = true
    }

    BusyIndicator {
        anchors.centerIn: surfaceArea
        running: page.loadingIsSlow && surface.view.status === ImageView.Loading
    }

    Label {
        anchors.centerIn: surfaceArea
        color: Theme.onImage
        visible: surface.view.status === ImageView.Error
        text: "Cannot open " + page.context.currentName + ": " + surface.view.errorString
    }
}
