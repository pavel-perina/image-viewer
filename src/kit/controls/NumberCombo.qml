import QtQuick
import QtQuick.Controls
import ImageViewerKit

// A whole number to type or to pick from a list of usual ones, for ranges too wide for the arrows
// of a SpinBox. Not an editable ComboBox, which completes what is typed from its list: 160 and
// Enter would give 1600.
ComboBox {
    id: box

    property int value: 0
    property int from: 1
    property int to: 100000
    property var choices: []

    // The user set a value, by Enter, by leaving the field or from the list.
    signal modified(int value)

    function set(number) {
        const kept = isNaN(number) ? value : Math.max(from, Math.min(to, number))
        field.text = kept
        if (kept !== value)
            modified(kept)
    }

    implicitWidth: 100
    model: choices
    currentIndex: choices.indexOf(value)
    activeFocusOnTab: false  // the field takes the keys
    onValueChanged: field.text = value
    onActivated: (index) => set(choices[index])

    contentItem: TextField {
        id: field
        objectName: box.objectName + "Field"
        padding: 0
        background: null
        text: box.value
        color: box.enabled ? Theme.text : Theme.textDisabled
        inputMethodHints: Qt.ImhDigitsOnly
        validator: RegularExpressionValidator { regularExpression: /[0-9]{0,6}/ }
        selectByMouse: true
        verticalAlignment: Text.AlignVCenter
        Accessible.name: box.Accessible.name
        onActiveFocusChanged: if (activeFocus) selectAll()
        onEditingFinished: box.set(parseInt(text))
        // The keys stay here while the list is open, as a ComboBox hands its focus to what it holds.
        Keys.onPressed: (event) => {
            event.accepted = true
            if (!box.popup.visible) {
                if (event.key === Qt.Key_Down)
                    box.popup.open()
                else
                    event.accepted = false
            } else if (event.key === Qt.Key_Down) {
                box.incrementCurrentIndex()
            } else if (event.key === Qt.Key_Up) {
                box.decrementCurrentIndex()
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (box.highlightedIndex >= 0)
                    box.set(box.choices[box.highlightedIndex])
                box.popup.close()
            } else if (event.key === Qt.Key_Escape) {
                box.popup.close()
            } else {
                event.accepted = false
            }
        }
    }
}
