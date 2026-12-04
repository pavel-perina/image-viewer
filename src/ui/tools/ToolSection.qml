import QtQuick
import QtQuick.Layouts
import ImageViewer

// A section of a tool's panel: a PaneHeader on a band that collapses it, then its controls in a
// column. Where the tool runs stages in order, sections are stacked in that order. The header
// has Reset for the section alone, enabled while it is in use, and when switchable a box that
// shows its state: ticked while it changes the picture; empty and greyed at its defaults, where
// it changes nothing; empty but enabled when unticked, which leaves it out while keeping its
// values, its controls then disabled, still showing them. Back at its defaults, a section is on
// again, so that the next change shows. A section that does not apply to what is open
// (unavailable) keeps a caption that folds, says why, and has its box and controls disabled. The
// panel keeps the values and whether it is collapsed.
ColumnLayout {
    id: section

    property alias title: header.text
    property alias collapsed: header.collapsed
    property alias inUse: header.inUse
    property alias switchable: header.switchable
    property bool on: true
    property string switchTip
    property alias resettable: header.resettable
    property bool available: true
    property string unavailableText
    signal collapseToggled()
    signal switched(bool on)
    signal resetRequested()

    default property alias content: body.data

    Layout.fillWidth: true
    // A little room above, so that a section's last control does not run into the next caption.
    Layout.topMargin: 4
    spacing: Theme.panelSpacing

    // Nothing to leave out at the defaults, and the next change should show.
    onInUseChanged: if (!inUse && !on) switched(true)

    PaneHeader {
        id: header
        objectName: section.objectName + "Header"
        Layout.fillWidth: true
        collapsible: true
        resettable: true
        banded: true
        on: section.on && section.inUse
        switchEnabled: section.available && section.inUse
        switchTip: section.inUse ? section.switchTip : "At its defaults: changes nothing"
        detail: section.available ? "" : section.unavailableText
        focused: true
        onToggled: section.collapseToggled()
        onSwitched: (on) => section.switched(on)
        onResetRequested: section.resetRequested()
    }
    ColumnLayout {
        id: body
        visible: !header.collapsed
        enabled: section.on && section.available
        Layout.fillWidth: true
        Layout.leftMargin: 4
        spacing: Theme.panelSpacing
    }
}
