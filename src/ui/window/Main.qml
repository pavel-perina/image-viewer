pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ImageViewer

ApplicationWindow {
    id: window

    required property string initialPath
    property bool viewing: false
    // For what Esc does (Preferences.escapeAction): started on a picture, as from a file manager,
    // and whether the browser has been shown since.
    property bool startedOnFile: false
    property bool browserShown: false
    readonly property ImageView activeView: viewing ? viewerPage.view : browserPage.preview
    // Text fields do not claim keys such as Return and Up, so these shortcuts would take them.
    readonly property bool typing: browserPage.pathBar.editing
    readonly property bool cropping: viewerPage.cropping
    readonly property bool probing: viewerPage.probing
    readonly property bool straightening: viewerPage.straightening
    readonly property bool adjusting: viewerPage.adjusting
    readonly property bool annotating: viewerPage.annotating
    // A tool of the large view has the mouse and keys, so moving to another image waits.
    readonly property bool toolActive: viewerPage.toolActive
    readonly property bool edited: window.viewing && viewerPage.view.modified
    // What was to happen when the unsaved changes were asked about, until they are saved.
    property var pendingLeave: null
    // An edit started in the browser opens the image first and starts once it has loaded.
    property var pendingTool: null
    // Crop, straighten and resize work from the browser on the one image chosen there.
    readonly property bool canEdit: window.viewing ? viewerPage.view.editable && viewerPage.view.status === ImageView.Ready
                                                   : context.currentPath !== "" && context.selectedPaths.length <= 1

    width: 1280
    height: 800
    visible: true

    // Qt's palette roles come from ThemePalette, which sets them for the whole application, so
    // that dialogs in windows of their own have them too.
    color: Theme.window
    title: (window.edited ? "*" : "") + (context.currentName ? context.currentName + " - Image Viewer" : "Image Viewer")

    // needsEdit: the tool edits the image, so it starts only on one that can be edited.
    function startTool(start, needsEdit = true) {
        if (window.viewing) {
            start()
            return
        }
        window.pendingTool = start
        window.pendingToolNeedsEdit = needsEdit
        window.viewing = true
    }
    property bool pendingToolNeedsEdit: true


    Connections {
        target: viewerPage.view
        function onStatusChanged() {
            const view = viewerPage.view
            if (!window.pendingTool || view.status === ImageView.Loading || view.status === ImageView.Null)
                return
            const start = window.pendingTool
            window.pendingTool = null
            if (window.viewing && view.status === ImageView.Ready && (view.editable || !window.pendingToolNeedsEdit))
                start()
        }
    }

    // Leaving an edited image asks first: save, discard or stay. Not if it is being saved.
    function leaveImage(proceed) {
        if (!window.edited) {
            proceed()
            return
        }
        const image = viewerPage.view.editedImage()
        if (context.isSaving(image)) {
            // Nothing to ask: the save running holds every edit, and goes on without the view.
            context.leaveWhileSaving(image)
            viewerPage.view.discardEdits()
            proceed()
            return
        }
        window.pendingLeave = proceed
        unsavedDialog.text = "Save the changes to " + context.currentName + " before leaving it?"
        unsavedDialog.open()
    }

    // The window closes only once no file job is running and nothing is left unsaved. A job
    // still running is waited for, or stopped before its next file, with the window open, so
    // its progress shows and the window never hangs on the job's last file while closing.
    // With Confirm Exit chosen it asks first, unless it has just asked about unsaved edits.
    property bool closingConfirmed: false
    property bool closeWhenIdle: false
    onClosing: (close) => {
        if (context.busy) {
            close.accepted = false
            if (!window.closeWhenIdle)
                runningJobDialog.open()
            return
        }
        if (fileActions.holdsUnsaved) {
            close.accepted = false
            fileActions.askAboutUnsaved()
            return
        }
        if (window.closingConfirmed)
            return
        if (window.edited) {
            close.accepted = false
            window.leaveImage(() => {
                window.closingConfirmed = true
                window.close()
            })
        } else if (Preferences.confirmExit) {
            close.accepted = false
            exitDialog.open()
        }
    }

    // Created here rather than in C++, so a tab can later own one context and its pages.
    BrowseContext {
        id: context
        showHiddenFolders: Preferences.showHiddenFolders
        joinRawAndJpeg: Preferences.joinRawAndJpeg
        keepCurrent: window.edited
        onEmptied: window.viewing = false
    }

    FileActions {
        id: fileActions
        objectName: "fileActions"
        context: context
        viewing: window.viewing
        page: window.activeView.source === context.currentPath ? window.activeView.page : 0
        editView: window.viewing ? viewerPage.view : null
        guard: window.leaveImage
        copyTakenByTool: window.probing
        toolActive: window.toolActive
        fileKeysEnabled: window.viewing || browserPage.filesFocused
        onSaveCancelled: window.pendingLeave = null
        onNoticed: (text) => fileNotice.show("info", text)
    }

    Connections {
        target: context
        function onJobChanged() {
            if (window.closeWhenIdle && !context.busy) {
                window.closeWhenIdle = false
                runningJobDialog.close()
                Qt.callLater(window.close)
            }
        }
        function onEditedImageSaved(edited) {
            viewerPage.view.markSaved(edited)
            if (window.pendingLeave && !viewerPage.view.modified) {
                const proceed = window.pendingLeave
                window.pendingLeave = null
                proceed()
            }
        }
        // Not left later either, by another save, unless one of the picture as it is now is on its way.
        function onEditedImageNotSaved(edited, source, problem, left) {
            if (!context.isSaving(viewerPage.view.editedImage()))
                window.pendingLeave = null
        }
    }

    ResizeDialog {
        id: resizeDialog
        view: viewerPage.view
    }

    SettingsDialog { id: settingsDialog }

    FrameDialog {
        id: frameDialog
        view: viewerPage.view
    }

    MessageBox {
        id: unsavedDialog
        objectName: "unsavedDialog"
        kind: "question"
        title: "Unsaved Changes"
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        focusedButton: Dialog.Save
        onAccepted: fileActions.save()
        onDiscarded: {
            close()
            const proceed = window.pendingLeave
            window.pendingLeave = null
            viewerPage.view.discardEdits()
            if (proceed)
                proceed()
        }
        onRejected: window.pendingLeave = null
    }

    MessageBox {
        id: exitDialog
        objectName: "exitDialog"
        kind: "question"
        title: "Exit"
        text: "Close Image Viewer?"
        standardButtons: Dialog.Yes | Dialog.No
        focusedButton: Dialog.Yes
        onAccepted: {
            window.closingConfirmed = true
            window.close()
        }
    }

    MessageBox {
        id: runningJobDialog
        objectName: "runningJobDialog"
        kind: "question"
        title: "A Job Is Running"
        text: context.jobName + ": " + context.jobDone + " of " + context.jobTotal + " done.\n\n"
              + "Close the window when it is done, or stop it before the next file and close?"
        standardButtons: Dialog.Ok | Dialog.Apply | Dialog.Cancel
        focusedButton: Dialog.Ok
        onAboutToShow: {
            standardButton(Dialog.Ok).text = "Close When Done"
            standardButton(Dialog.Apply).text = "Stop and Close"
        }
        onAccepted: window.closeWhenIdle = true
        onApplied: {
            close()
            window.closeWhenIdle = true
            context.cancelJob()
        }
    }

    CommandPalette {
        id: commandPalette
        objectName: "commandPalette"
        menuBar: window.menuBar
    }

    ActionGroup { id: sortGroup }
    ActionGroup { id: surroundGroup }

    // Opening a file goes straight to the large view; opening a directory shows the browser.
    Component.onCompleted: {
        DisplayOutput.watch(window)  // what the window shows, for the dither and About
        context.sortKey = Preferences.sortKey
        context.sortDescending = Preferences.sortDescending
        context.openPath(initialPath)
        window.viewing = context.currentPath !== ""
        window.startedOnFile = window.viewing
        window.browserShown = !window.viewing
        Qt.callLater(window.focusPage)
        window.awaitingFirstFrame = true
    }

    // Set once the window has drawn what the start gave it, for work that can wait for that (the
    // folder tree's reading). The window first draws while it is being made, before the start
    // above, so only the frame after it counts. This thread prepares a frame before
    // afterAnimating, and what is put off then runs while it is drawn. A window started
    // minimised draws nothing, hence the timer.
    property bool windowDrawn: false
    property bool awaitingFirstFrame: false
    Connections {
        target: window
        enabled: window.awaitingFirstFrame
        function onAfterAnimating() {
            window.awaitingFirstFrame = false
            Qt.callLater(() => window.windowDrawn = true)
        }
    }
    Timer {
        running: window.awaitingFirstFrame
        interval: 1000
        onTriggered: {
            window.awaitingFirstFrame = false
            window.windowDrawn = true
        }
    }

    // The keys go to the page shown: to the thumbnails in the browser, as nothing else would take
    // them, and away from a tool that has ended.
    function focusPage() {
        if (window.viewing)
            viewerPage.forceActiveFocus()
        else
            browserPage.focusFiles()
    }
    onViewingChanged: {
        if (!viewing)
            browserShown = true
        Qt.callLater(window.focusPage)
    }
    onToolActiveChanged: if (!window.toolActive) Qt.callLater(window.focusPage)

    function toggleFullScreen() {
        window.visibility = window.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
    }

    function sortBy(key) {
        Preferences.sortKey = key
        context.sortKey = key
    }

    function leaveCurrentMode() {
        if (viewerPage.stepBack())
            return
        if (window.visibility === Window.FullScreen)
            window.visibility = Window.Windowed
        else if (Preferences.escapeCloses(window.startedOnFile, window.browserShown))
            window.close()  // which asks about unsaved edits
        else
            window.leaveImage(() => window.viewing = false)
    }

    // Moves to another image, which leaves the edited one.
    // While comparing selected files, through the candidates instead.
    function next() {
        if (viewerPage.comparing === "files")
            viewerPage.stepCandidate(1)
        else
            window.leaveImage(() => context.next())
    }
    function previous() {
        if (viewerPage.comparing === "files")
            viewerPage.stepCandidate(-1)
        else
            window.leaveImage(() => context.previous())
    }
    readonly property bool steppingCandidates: viewerPage.comparing === "files" && viewerPage.compareSet.candidateCount > 1

    Action { id: openAction; text: "&Open..."; shortcut: StandardKey.Open; onTriggered: openDialog.start(context.directory, "") }
    // Ctrl+Q written out: StandardKey.Quit has no keys on Windows, which counts on Alt+F4.
    Action { id: quitAction; text: "&Quit"; property string keywords: "exit close"; shortcut: "Ctrl+Q"; onTriggered: window.close() }
    Action { id: settingsAction; objectName: "settingsAction"; text: "&Settings..."; property string keywords: "preferences options configure"; shortcut: StandardKey.Preferences; onTriggered: settingsDialog.start() }
    Action { id: aboutAction; text: "&About"; onTriggered: aboutDialog.open() }
    Action {
        id: modeAction
        text: window.viewing ? "Browser" : "View"
        enabled: (window.viewing || context.currentPath !== "") && !window.toolActive
        onTriggered: window.viewing ? window.leaveImage(() => window.viewing = false) : window.viewing = true
    }
    Action { id: previousAction; text: "Previous"; enabled: (context.hasPrevious || window.steppingCandidates) && !window.toolActive; onTriggered: window.previous() }
    Action { id: nextAction; text: "Next"; enabled: (context.hasNext || window.steppingCandidates) && !window.toolActive; onTriggered: window.next() }
    Action {
        id: previousPageAction
        text: "Prev Page"
        enabled: window.activeView.page > 0 && !window.toolActive
        onTriggered: window.leaveImage(() => window.activeView.page = window.activeView.page - 1)
    }
    Action {
        id: nextPageAction
        text: "Next Page"
        enabled: window.activeView.page + 1 < window.activeView.pageCount && !window.toolActive
        onTriggered: window.leaveImage(() => window.activeView.page = window.activeView.page + 1)
    }
    Action {
        id: cropAction
        text: "&Crop..."
        shortcut: "X"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.startCrop())
    }
    Action {
        id: straightenAction
        objectName: "straightenAction"
        text: "&Straighten..."
        property string keywords: "level horizon tilt deskew"
        shortcut: "S"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.startStraighten())
    }
    Action {
        id: annotateAction
        objectName: "annotateAction"
        text: "A&nnotate..."
        property string keywords: "draw text arrow markup"
        shortcut: "D"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.startAnnotate())
    }
    Action {
        id: adjustAction
        objectName: "adjustAction"
        text: "&Adjust Colours..."
        property string keywords: "brightness contrast exposure saturation white balance hue"
        shortcut: "A"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.startAdjust())
    }
    Action {
        id: blackWhiteAction
        objectName: "blackWhiteAction"
        text: "&Black and White..."
        property string keywords: "monochrome grayscale filter clarity contrast"
        shortcut: "Shift+A"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.startBlackWhite())
    }
    Action {
        id: beforeAfterAction
        text: "&Before and After"
        property string keywords: "original compare"
        shortcut: "B"
        checkable: true
        checked: viewerPage.comparing === "edit"
        enabled: window.viewing && (viewerPage.canCompareEdit || viewerPage.comparing === "edit")
        onTriggered: viewerPage.toggleBeforeAfter()
    }
    Action {
        id: compareAction
        text: "Co&mpare Selected"
        property string keywords: "side by side diff best favourite choose"
        checkable: true
        checked: viewerPage.comparing === "files"
        enabled: viewerPage.comparing === "files" || (context.selectedCount >= 2 && !window.toolActive)
        onTriggered: {
            if (viewerPage.comparing === "files") {
                viewerPage.finishCompare()
                return
            }
            const paths = context.selectedPaths
            window.startTool(() => viewerPage.compareSelected(paths), false)
        }
    }
    Action {
        id: makeFavouriteAction
        text: "Make Favourite"
        property string keywords: "compare better keep best"
        shortcut: "K"
        enabled: viewerPage.comparing === "files" && viewerPage.compareSet.candidateCount > 1
        onTriggered: viewerPage.makeFavourite()
    }
    Action {
        id: leaveOutAction
        text: "Leave Out of Comparison"
        property string keywords: "compare drop reject worse"
        shortcut: "N"
        enabled: viewerPage.comparing === "files" && viewerPage.compareSet.candidateCount > 1
        onTriggered: viewerPage.dropCandidate()
    }
    // Holding O, or the toolbar's Original, shows the picture before editing.
    KeyHold {
        id: originalKey
        window: window
        key: Qt.Key_O
        enabled: window.viewing && !window.typing
    }
    Binding {
        target: viewerPage
        property: "holdingOriginal"
        value: originalKey.held || originalButton.pressed || compareModeButtons.originalHeld || viewerPage.favouriteHeld
    }
    Action {
        id: resizeAction
        text: "&Resize..."
        property string keywords: "scale dimensions resample shrink enlarge"
        shortcut: "Ctrl+R"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => resizeDialog.open())
    }
    Action {
        id: frameAction
        objectName: "frameAction"
        text: "&Frame..."
        property string keywords: "border mat margin"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => frameDialog.open())
    }
    // Quarter turns and mirroring, as edits: they move the pixels exactly.
    Action {
        id: rotateClockwiseAction
        objectName: "rotateClockwiseAction"
        text: "Rotate 90° &Clockwise"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.rotate(1))
    }
    Action {
        id: rotateAnticlockwiseAction
        objectName: "rotateAnticlockwiseAction"
        text: "Rotate 90° &Anticlockwise"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.rotate(-1))
    }
    Action {
        id: rotate180Action
        objectName: "rotate180Action"
        text: "Rotate &180°"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.rotate(2))
    }
    Action {
        id: flipHorizontalAction
        objectName: "flipHorizontalAction"
        text: "Flip &Horizontally"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.flip(true))
    }
    Action {
        id: flipVerticalAction
        objectName: "flipVerticalAction"
        text: "Flip &Vertically"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.flip(false))
    }
    // Gray by the weights JPEG uses for Y, or by the lightness of Oklab with no chroma.
    Action {
        id: grayLumaAction
        text: "&Luma, as in JPEG"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.grayscale(0))
    }
    Action {
        id: grayLightnessAction
        text: "Perceptual &Lightness (Oklab)"
        enabled: window.canEdit && !window.toolActive
        onTriggered: window.startTool(() => viewerPage.view.grayscale(1))
    }
    Action {
        id: probeAction
        objectName: "probeAction"
        text: "&Probe Colours"
        property string keywords: "eyedropper pixel picker value"
        shortcut: "P"
        enabled: window.viewing && (!window.toolActive || window.probing) && viewerPage.view.status === ImageView.Ready
        onTriggered: window.probing ? viewerPage.stopProbe() : viewerPage.startProbe()
    }
    Shortcut { sequences: [StandardKey.Copy]; enabled: window.probing; onActivated: viewerPage.copyProbedHex() }
    Action {
        id: undoAction
        text: "&Undo"
        shortcut: StandardKey.Undo
        enabled: window.viewing && !window.cropping && !window.straightening && !window.adjusting && !window.annotating && viewerPage.view.canUndo
        onTriggered: viewerPage.view.undo()
    }
    Action {
        id: redoAction
        text: "&Redo"
        shortcut: StandardKey.Redo
        enabled: window.viewing && !window.cropping && !window.straightening && !window.adjusting && !window.annotating && viewerPage.view.canRedo
        onTriggered: viewerPage.view.redo()
    }
    Action {
        id: autoContrastAction
        text: "Auto Contrast"
        checkable: true
        enabled: window.activeView.contrastAdjustable
        checked: window.activeView.autoContrast
        // For this image and the next ones, until turned off: kept between sessions.
        onTriggered: {
            window.activeView.autoContrast = checked
            Preferences.keepAutoContrast = checked
        }
    }
    Action {
        id: joinRawAndJpegAction
        text: "Group RA&W and JPEG"
        property string keywords: "pair stack join one photo"
        checkable: true
        checked: Preferences.joinRawAndJpeg
        onTriggered: Preferences.joinRawAndJpeg = checked
    }
    Action {
        id: hiddenFoldersAction
        text: "Show &Hidden Folders"
        property string keywords: "dotfiles"
        shortcut: "Ctrl+H"
        checkable: true
        checked: Preferences.showHiddenFolders
        onTriggered: Preferences.showHiddenFolders = checked
    }
    Action {
        id: infoAction
        text: "Info"
        shortcut: "I"
        checkable: true
        enabled: window.viewing && window.visibility !== Window.FullScreen
        checked: viewerPage.panelPinned
        onTriggered: Preferences.panelPinned = checked
    }
    Action {
        id: animatePanelAction
        text: "Animate Info Panel"
        checkable: true
        checked: viewerPage.panelAnimated
        onTriggered: Preferences.panelAnimated = checked
    }
    Action { id: zoomInAction; text: "Zoom In"; shortcut: "+"; onTriggered: window.activeView.zoomIn() }
    Action { id: zoomOutAction; text: "Zoom Out"; shortcut: "-"; onTriggered: window.activeView.zoomOut() }
    Action { id: fitAction; text: "Fit"; shortcut: "F"; onTriggered: window.activeView.fitToView() }
    // The short side of the picture fits and the long one runs over the edge, to be dragged along.
    Action { id: fillAction; objectName: "fillAction"; text: "Fill Window"; onTriggered: window.activeView.fillView() }
    Action { id: actualSizeAction; text: "1:1"; shortcut: "1"; onTriggered: window.activeView.actualSize() }
    Action { id: fullScreenAction; text: "Full Screen"; shortcut: "F11"; onTriggered: window.toggleFullScreen() }
    // Every command of the menu bar by name. On the window rather than in a menu alone, so that
    // the keys work in full screen, where the menu bar is hidden. F1 as well, as in VS Code.
    Action {
        id: commandPaletteAction
        objectName: "commandPaletteAction"
        text: "&Command Palette..."
        shortcut: "Ctrl+Shift+P"
        onTriggered: commandPalette.open()
    }
    Shortcut { sequence: "F1"; onActivated: commandPaletteAction.trigger() }

    // Moving between images in the large view. In the browser the thumbnails and the folder tree
    // take these keys themselves, each while it has the focus. Space pans while cropping.
    Shortcut { sequences: ["Right", "Space", "PgDown"]; enabled: window.viewing && !window.toolActive; onActivated: window.next() }
    Shortcut { sequences: ["Left", "Backspace", "PgUp"]; enabled: window.viewing && !window.toolActive; onActivated: window.previous() }
    Shortcut { sequences: ["Return", "Enter"]; enabled: viewerPage.enterApplies; onActivated: viewerPage.applyTool() }
    Shortcut { sequence: "Ctrl+PgUp"; onActivated: previousPageAction.trigger() }
    Shortcut { sequence: "Ctrl+PgDown"; onActivated: nextPageAction.trigger() }
    Shortcut { sequence: "Ctrl+A"; enabled: !window.viewing; onActivated: context.selectAll() }
    Action { id: backAction; text: "&Back"; shortcut: "Alt+Left"; enabled: !window.viewing && context.canGoBack; onTriggered: context.goBack() }
    Action { id: forwardAction; text: "&Forward"; shortcut: "Alt+Right"; enabled: !window.viewing && context.canGoForward; onTriggered: context.goForward() }
    Action { id: upAction; text: "&Up"; shortcut: "Alt+Up"; enabled: !window.viewing && context.canGoUp; onTriggered: context.goUp() }
    Action { id: editPathAction; text: "&Edit Location"; shortcut: "Ctrl+L"; enabled: !window.viewing; onTriggered: browserPage.pathBar.edit() }
    // Back to the browser, as Enter there opens the image.
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: window.viewing && !window.toolActive
        onActivated: window.leaveImage(() => window.viewing = false)
    }
    Shortcut { sequence: "="; onActivated: window.activeView.zoomIn() }
    Shortcut {
        sequence: "Esc"
        enabled: window.viewing || window.visibility === Window.FullScreen
        onActivated: window.leaveCurrentMode()
    }

    menuBar: MenuBar {
        visible: window.visibility !== Window.FullScreen

        AppMenu {
            objectName: "mainFileMenu"
            title: "&File"
            AppMenuItem { action: openAction }
            AppMenuItem {
                objectName: "openWithFileItem"
                action: fileActions.openWithAction
                visible: fileActions.openWithAvailable
            }
            AppMenuItem { action: fileActions.saveAction }
            AppMenuItem { action: fileActions.saveAsAction }
            MenuSeparator {}
            AppMenuItem { action: fileActions.renameAction }
            AppMenuItem { action: fileActions.trashAction }
            AppMenuItem { action: fileActions.deleteAction }
            AppMenuItem { action: fileActions.copyToAction }
            AppMenuItem { action: fileActions.moveToAction }
            PhotoPartMenu { actions: fileActions; raw: true }
            PhotoPartMenu { actions: fileActions; raw: false }
            MenuSeparator {}
            AppMenuItem { action: fileActions.newFolderAction }
            AppMenuItem { action: fileActions.openFolderAction }
            MenuSeparator {}
            AppMenuItem { action: quitAction }
        }
        AppMenu {
            title: "&Edit"
            AppMenuItem { action: undoAction }
            AppMenuItem { action: redoAction }
            MenuSeparator {}
            AppMenuItem { action: cropAction }
            AppMenuItem { action: straightenAction }
            AppMenu {
                title: "R&otate and Flip"
                enabled: window.canEdit && !window.toolActive
                AppMenuItem { action: rotateClockwiseAction }
                AppMenuItem { action: rotateAnticlockwiseAction }
                AppMenuItem { action: rotate180Action }
                MenuSeparator {}
                AppMenuItem { action: flipHorizontalAction }
                AppMenuItem { action: flipVerticalAction }
            }
            AppMenuItem { action: annotateAction }
            AppMenuItem { action: resizeAction }
            AppMenuItem { action: frameAction }
            AppMenu {
                title: "&Grayscale"
                enabled: window.canEdit && !window.toolActive
                AppMenuItem { action: grayLumaAction }
                AppMenuItem { action: grayLightnessAction }
            }
            AppMenuItem { action: adjustAction }
            AppMenuItem { action: blackWhiteAction }
            AppMenuItem { action: probeAction }
            MenuSeparator {}
            AppMenuItem { action: fileActions.cutAction }
            AppMenuItem { action: fileActions.copyAction }
            AppMenuItem { action: fileActions.pasteAction }
            AppMenuItem { action: fileActions.copyPathAction }
            MenuSeparator {}
            AppMenu {
                title: "&Metadata"
                enabled: fileActions.idle && fileActions.metadataTargets
                AppMenuItem { action: fileActions.changeTimeZoneAction }
                AppMenuItem { action: fileActions.fixTimeDriftAction }
                AppMenuItem { action: fileActions.setFileTimeAction }
                AppMenuItem { action: fileActions.addLocationAction }
                AppMenuItem { action: fileActions.removeGeolocationAction }
                AppMenuItem { action: fileActions.removeMetadataAction }
            }
            JpegMenu { actions: fileActions; enabled: fileActions.idle && fileActions.jpegTargets }
        }
        AppMenu {
            title: "&View"
            AppMenuItem { action: modeAction }
            AppMenuItem { action: fileActions.refreshAction }
            AppMenu {
                title: "&Sort By"
                Action { text: "&Name"; checkable: true; ActionGroup.group: sortGroup; checked: context.sortKey === BrowseContext.SortByName; onTriggered: window.sortBy(BrowseContext.SortByName) }
                Action { text: "&Date Modified"; checkable: true; ActionGroup.group: sortGroup; checked: context.sortKey === BrowseContext.SortByDate; onTriggered: window.sortBy(BrowseContext.SortByDate) }
                Action { text: "Date Ta&ken"; checkable: true; ActionGroup.group: sortGroup; checked: context.sortKey === BrowseContext.SortByTaken; onTriggered: window.sortBy(BrowseContext.SortByTaken) }
                Action { text: "&Size"; checkable: true; ActionGroup.group: sortGroup; checked: context.sortKey === BrowseContext.SortBySize; onTriggered: window.sortBy(BrowseContext.SortBySize) }
                Action { text: "&Type"; checkable: true; ActionGroup.group: sortGroup; checked: context.sortKey === BrowseContext.SortByType; onTriggered: window.sortBy(BrowseContext.SortByType) }
                MenuSeparator {}
                Action {
                    text: "D&escending"
                    checkable: true
                    checked: context.sortDescending
                    onTriggered: {
                        Preferences.sortDescending = checked
                        context.sortDescending = checked
                    }
                }
            }
            AppMenuItem { action: joinRawAndJpegAction }
            AppMenuItem { action: hiddenFoldersAction }
            MenuSeparator {}
            // Make Favourite and Leave Out are buttons over the candidate, there only while
            // comparing; their keys work without a line here.
            // How to compare is the buttons' over the pictures, and Before and After the tool bar's.
            AppMenuItem { action: compareAction }
            // While a tool is open or pictures are compared; viewing alone keeps the whole room.
            AppMenu {
                title: "Su&rround"
                Action { text: "&Whole Room"; checkable: true; ActionGroup.group: surroundGroup; checked: viewerPage.surround === "room"; onTriggered: viewerPage.surround = "room" }
                Action { text: "&Black"; checkable: true; ActionGroup.group: surroundGroup; checked: viewerPage.surround === "black"; onTriggered: viewerPage.surround = "black" }
                Action { text: "&Middle Gray"; checkable: true; ActionGroup.group: surroundGroup; checked: viewerPage.surround === "gray"; onTriggered: viewerPage.surround = "gray" }
                Action { text: "W&hite"; checkable: true; ActionGroup.group: surroundGroup; checked: viewerPage.surround === "white"; onTriggered: viewerPage.surround = "white" }
                Action { text: "Also While &Viewing"; checkable: true; checked: viewerPage.surroundWhileViewing; onTriggered: viewerPage.surroundWhileViewing = checked }
                MenuSeparator {}
                Action { text: "&Line Around the Picture"; checkable: true; checked: viewerPage.frameWidth > 0; onTriggered: viewerPage.frameWidth = checked ? 1 : 0 }
                Action { text: "&Shadow"; checkable: true; checked: viewerPage.frameShadow; onTriggered: viewerPage.frameShadow = checked }
            }
            MenuSeparator {}
            AppMenuItem { action: previousAction }
            AppMenuItem { action: nextAction }
            MenuSeparator {}
            AppMenuItem { action: previousPageAction }
            AppMenuItem { action: nextPageAction }
            MenuSeparator {}
            AppMenuItem { action: zoomInAction }
            AppMenuItem { action: zoomOutAction }
            AppMenuItem { action: fitAction }
            AppMenuItem { action: fillAction }
            AppMenuItem { action: actualSizeAction }
            AppMenuItem { action: autoContrastAction }
            MenuSeparator {}
            AppMenuItem { action: infoAction }
            AppMenuItem { action: animatePanelAction }
            MenuSeparator {}
            AppMenuItem { action: fullScreenAction }
            AppMenuItem { action: commandPaletteAction }
        }
        AppMenu {
            title: "&Go"
            AppMenuItem { action: backAction }
            AppMenuItem { action: forwardAction }
            AppMenuItem { action: upAction }
            MenuSeparator {}
            AppMenuItem { action: editPathAction }
        }
        AppMenu {
            title: "&Tools"
            AppMenuItem { action: fileActions.batchConvertAction }
            AppMenuItem { action: fileActions.stripAction }
            MenuSeparator {}
            AppMenuItem { action: settingsAction }
        }
        AppMenu {
            title: "&Help"
            AppMenuItem { action: aboutAction }
        }
    }

    header: ToolBar {
        id: headerBar
        visible: window.visibility !== Window.FullScreen
        // While a tool is open the bar holds what helps to judge the result: the other tools cannot
        // be started then anyway.
        readonly property bool editing: window.viewing && window.toolActive
        // Only Adjust judges the look; the tools of shape keep the zoom alone.
        readonly property bool judging: editing && viewerPage.adjusting

        RowLayout {
            anchors.fill: parent
            // Shows where it goes: the picture from the browser, the thumbnails from the viewer.
            IconButton { objectName: "modeButton"; action: modeAction; iconName: window.viewing ? "view-browser" : "view-image"; visible: !headerBar.editing }
            ToolSeparator { visible: !headerBar.editing }
            IconButton { objectName: "previousButton"; action: previousAction; iconName: "image-previous"; visible: !headerBar.editing }
            IconButton { objectName: "nextButton"; action: nextAction; iconName: "image-next"; visible: !headerBar.editing }
            ToolSeparator { visible: !headerBar.editing }
            CompareModeButtons {
                id: compareModeButtons
                objectName: "compareModeButtons"
                visible: headerBar.judging
                mode: viewerPage.compareMode
                canCompare: viewerPage.canCompareEdit || viewerPage.comparing === "edit"
                onChosen: (mode) => viewerPage.showCompareMode(mode)
            }
            ToolSeparator { visible: headerBar.judging }
            SurroundButtons {
                objectName: "surroundButtons"
                visible: headerBar.judging
                target: viewerPage
            }
            ToolSeparator { visible: headerBar.judging }
            IconButton {
                objectName: "previousPageButton"
                action: previousPageAction
                iconName: "page-previous"
                visible: window.activeView.pageCount > 1 && !headerBar.editing
            }
            IconButton {
                objectName: "nextPageButton"
                action: nextPageAction
                iconName: "page-next"
                visible: window.activeView.pageCount > 1 && !headerBar.editing
            }
            ToolSeparator { visible: window.activeView.pageCount > 1 && !headerBar.editing }
            IconButton { objectName: "zoomInButton"; action: zoomInAction; iconName: "zoom-in" }
            IconButton { objectName: "zoomOutButton"; action: zoomOutAction; iconName: "zoom-out" }
            IconButton { objectName: "fitButton"; action: fitAction; iconName: "zoom-fit-best" }
            IconButton { objectName: "actualSizeButton"; action: actualSizeAction; iconName: "zoom-original" }
            IconButton {
                objectName: "autoContrastButton"
                action: autoContrastAction
                iconName: "auto-contrast"
                visible: window.activeView.contrastAdjustable
            }
            IconButton { objectName: "infoButton"; action: infoAction; iconName: "dialog-information"; visible: window.viewing && !headerBar.editing }
            ToolSeparator { visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "cropButton"; action: cropAction; iconName: "transform-crop"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "straightenButton"; action: straightenAction; iconName: "straighten"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "rotateAnticlockwiseButton"; action: rotateAnticlockwiseAction; iconName: "object-rotate-left"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "rotateClockwiseButton"; action: rotateClockwiseAction; iconName: "object-rotate-right"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "annotateButton"; action: annotateAction; iconName: "annotate"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "resizeButton"; action: resizeAction; iconName: "image-resize"; visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "adjustButton"; action: adjustAction; iconName: "adjust-colours"; visible: window.viewing && !headerBar.editing }
            // Down while probing, as the probe is a tool at work; a tool is no option to tick,
            // so the action is not checkable and the menu shows no box for it.
            IconButton {
                objectName: "probeButton"
                action: probeAction
                iconName: "color-picker"
                visible: window.viewing && !headerBar.editing
                checked: window.probing
            }
            ToolSeparator { visible: window.viewing && !headerBar.editing }
            IconButton { objectName: "beforeAfterButton"; action: beforeAfterAction; iconName: "before-after"; visible: window.viewing && !headerBar.editing }
            // Shows the original while held down.
            IconButton {
                id: originalButton
                objectName: "originalButton"
                text: "Original (hold)"
                iconName: "show-original"
                visible: window.viewing && !headerBar.editing
                enabled: viewerPage.canCompareEdit || viewerPage.comparing === "edit"
                focusPolicy: Qt.NoFocus
            }
            Item { Layout.fillWidth: true }
            // The bar is hidden at full screen, so this only enters it; Esc or F11 leaves.
            IconButton { objectName: "fullScreenButton"; action: fullScreenAction; iconName: "view-fullscreen" }
        }
    }

    footer: ToolBar {
        visible: window.visibility !== Window.FullScreen

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            // Only for jobs long enough to notice, so a quick delete does not flicker.
            Timer {
                id: jobDelay
                interval: 300
                running: context.busy
                onRunningChanged: if (running) fileActions.showProgress = false
                onTriggered: fileActions.showProgress = true
            }
            Label {
                visible: context.busy && fileActions.showProgress
                text: context.jobName + " " + context.jobDone + " / " + context.jobTotal
            }
            ProgressBar {
                visible: context.busy && fileActions.showProgress
                from: 0
                to: Math.max(1, context.jobTotal)
                value: context.jobDone
            }
            ToolButton {
                visible: context.busy && fileActions.showProgress
                text: "Cancel"
                onClicked: context.cancelJob()
            }
            Label {
                text: context.currentName
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            // "5776 x 4336  ·  18%  ·  page 1 / 2  ·  3 / 9", of what is known.
            Label {
                objectName: "statusDetails"
                visible: window.viewing && text !== ""
                text: {
                    const view = window.activeView
                    const parts = []
                    if (view.imageWidth > 0)
                        parts.push(view.imageWidth + " x " + view.imageHeight, Math.round(view.zoom * 100) + "%")
                    if (view.pageCount > 1)
                        parts.push("page " + (view.page + 1) + " / " + view.pageCount)
                    if (context.fileCount > 0)
                        parts.push((context.currentIndex + 1) + " / " + context.fileCount)
                    return parts.join("  \u00b7  ")
                }
            }
        }
    }

    // Files dropped from another application go into the folder shown, copied or with Shift
    // moved, as on a folder of the tree. A folder dropped opens, as folders cannot be copied yet,
    // and so does a file dropped on the large view. Under the pages, so that a folder of the tree
    // takes what is dropped on it; and not over the tree, as when it refuses the folder the
    // files are in.
    DropArea {
        objectName: "windowDropArea"
        anchors.fill: parent
        keys: ["text/uri-list"]

        function pathsOf(urls) {
            return urls.map(url => context.pathFromUrl(url)).filter(path => path !== "")
        }

        // Into the folder shown, rather than opening.
        function filing(paths) {
            return !window.viewing && context.directory !== "" && !paths.every(path => context.isFolder(path))
        }

        function accepts(drag) {
            const paths = pathsOf(drag.urls)
            // Not while files are being copied, as the drop would then be taken and lost.
            if (browserPage.draggingFiles || !fileActions.idle || paths.length === 0)
                return false
            if (window.viewing)
                return true
            const tree = browserPage.folderTree
            if (tree.contains(mapToItem(tree, drag.x, drag.y)))
                return false
            const parentOf = (path) => path.substring(0, path.lastIndexOf("/")) || "/"
            return !filing(paths) || !paths.every(path => parentOf(path) === context.directory)
        }

        onEntered: (drag) => drag.accepted = accepts(drag)
        onPositionChanged: (drag) => drag.accepted = accepts(drag)
        onDropped: (drop) => {
            if (!accepts(drop))
                return
            const paths = pathsOf(drop.urls)
            // Told it was a copy, so that the other side never deletes a file skipped here.
            drop.accept(Qt.CopyAction)
            if (filing(paths)) {
                fileActions.drop(paths.filter(path => !context.isFolder(path)), context.directory,
                                 drop.proposedAction === Qt.MoveAction)
                return
            }
            const path = paths.find(path => context.isFolder(path)) ?? paths[0]
            window.leaveImage(() => {
                context.openPath(path)
                window.viewing = context.currentPath !== ""
            })
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: window.viewing ? 1 : 0

        BrowserPage {
            id: browserPage
            context: context
            active: !window.viewing
            windowDrawn: window.windowDrawn
            onViewRequested: window.viewing = true
            onFileMenuRequested: fileActions.fileMenu.popup()
            onFolderMenuRequested: (path) => fileActions.showFolderMenu(path)
            onFolderRenameRequested: (path) => fileActions.renameFolder(path)
            onFolderTrashRequested: (path) => fileActions.trashFolder(path)
            onFilesDropped: (paths, folder, moving) => fileActions.drop(paths, folder, moving)
        }

        ViewerPage {
            id: viewerPage
            objectName: "viewerPage"
            context: context
            active: window.viewing
            fullScreen: window.visibility === Window.FullScreen
            guard: window.leaveImage
            onFileMenuRequested: fileActions.fileMenu.popup()
        }
    }

    Notice {
        id: fileNotice
        objectName: "fileNotice"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        maxTextWidth: Math.min(560, parent.width - 80)
    }

    AppFileChooser {
        id: openDialog
        objectName: "openDialog"
        title: "Open Image"
        types: [{ label: "Images", extensions: context.imageExtensions },
                { label: "All files", extensions: [] }]
        onChosen: (path) => window.leaveImage(() => context.openPath(path))
    }

    AboutDialog {
        id: aboutDialog
        objectName: "aboutDialog"
    }
}
