import QtQuick
import Zirah.Ui
import "Look.js" as Look

// One of a few choices on an LCD, side by side in outlined boxes; the chosen
// one inverted. Left and Right move the choice.
Row {
    id: ch
    property var options: []            // [{ label, value }]
    property var current
    property string name: ""
    property real size: Theme.fs(13)
    signal picked(var value)
    spacing: -1
    Accessible.role: Accessible.Grouping
    Accessible.name: name
    function index() { for (let i = 0; i < options.length; ++i) if (options[i].value === current) return i; return -1 }
    Repeater {
        model: ch.options
        delegate: LcdButton {
            required property var modelData
            required property int index
            outlined: true
            text: modelData.label
            size: ch.size
            chosen: modelData.value === ch.current
            Accessible.role: Accessible.RadioButton
            Accessible.checkable: true
            Accessible.checked: chosen
            onClicked: ch.picked(modelData.value)
            Keys.onLeftPressed: { const i = ch.index(); if (i > 0) ch.picked(ch.options[i - 1].value) }
            Keys.onRightPressed: { const i = ch.index(); if (i < ch.options.length - 1) ch.picked(ch.options[i + 1].value) }
        }
    }
}
