pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import ImageViewerKit

// A text field that suggests names as it is typed, in a list below it, fzf style and best first
// (FuzzyListModel), while the field holds whatever is typed. Up and Down mark a suggestion, Enter
// or a click copies it into the field, Escape closes the list. For a value that is one of many
// names or else written by hand, such as a time zone or an offset: text that starts with a digit,
// '+' or '-' is taken as written by hand and suggests nothing, so that Enter keeps it.
TextField {
    id: control

    // The names suggested, as shown and matched.
    property var names: []
    // What each name puts in the field, when that is not the name itself: empty, or one for each.
    property var values: []
    // Rows shown at most before the list scrolls.
    property int rowsShown: 8

    // A suggestion was copied into the field. textEdited is not emitted for it.
    signal picked(string value)

    function suggests(text) {
        const trimmed = text.trim()
        return trimmed !== "" && !/^[0-9+-]/.test(trimmed)
    }

    function take(row) {
        const value = matches.valueAt(row)
        if (value === "")
            return
        suggestions.close()
        text = value
        picked(value)
    }

    FuzzyListModel {
        id: matches
        items: control.names
        values: control.values
        onModelReset: list.currentIndex = 0
    }

    onTextEdited: {
        if (suggests(text)) {
            matches.filter = text.trim()
            suggestions.open()
        } else {
            suggestions.close()
        }
    }
    onActiveFocusChanged: if (!activeFocus) suggestions.close()

    // While the list is shown the keys move its mark; otherwise they are the field's, and Enter
    // accepts what is typed.
    Keys.onUpPressed: (event) => {
        if (suggestions.visible) list.decrementCurrentIndex()
        else event.accepted = false
    }
    Keys.onDownPressed: (event) => {
        if (suggestions.visible) list.incrementCurrentIndex()
        else event.accepted = false
    }
    Keys.onPressed: (event) => event.accepted = suggestions.visible && list.pageKey(event.key)
    Keys.onReturnPressed: (event) => {
        if (suggestions.visible && list.count > 0) control.take(list.currentIndex)
        else event.accepted = false
    }
    Keys.onEnterPressed: (event) => {
        if (suggestions.visible && list.count > 0) control.take(list.currentIndex)
        else event.accepted = false
    }
    Keys.onEscapePressed: (event) => {
        if (suggestions.visible) suggestions.close()
        else event.accepted = false
    }

    Popup {
        id: suggestions
        objectName: "suggestFieldPopup"
        y: control.height
        width: control.width
        height: Math.min(list.implicitHeight + topPadding + bottomPadding, 420)
        padding: 4
        margins: 8
        // The field keeps the keys; a press on it leaves the list open.
        focus: false
        closePolicy: Popup.CloseOnPressOutsideParent

        background: Rectangle {
            color: Theme.base
            border.width: 1
            border.color: Theme.frame
        }

        contentItem: MatchList {
            id: list
            objectName: "suggestFieldList"
            model: matches
            rowsShown: control.rowsShown
            font: control.font
            onTaken: (row) => control.take(row)
        }
    }
}
