import QtQuick
import Zirah.Ui
import Zirah.Video

// A word and its row of choices (Turn: 0° · 90° …): side by side while both
// fit, the word above its choices when they don't (long words in Finnish,
// Hungarian, Lithuanian…). A panel with several lines gives them all the same
// labelWidth and stacks them all or none, so they stay in line.
Item {
    id: line
    property string label
    property alias options: choices.options
    property alias current: choices.current
    property alias multi: choices.multi
    readonly property real labelNeed: words.implicitWidth + 12
    readonly property real choicesNeed: choices.allNeed + 5 * Math.max(0, choices.options.length - 1)
    property real labelWidth: Math.max(64, labelNeed)
    property bool stacked: choicesNeed > width - labelWidth
    signal picked(var value)
    width: parent ? parent.width : 200
    // (as tall as the word's line too: Urdu's Nastaliq is taller than the choices)
    height: stacked ? words.implicitHeight + 4 + choices.itemHeight : Math.max(choices.itemHeight, words.implicitHeight)

    Text {
        id: words
        y: line.stacked ? 0 : (line.height - height) / 2
        width: line.stacked ? line.width : line.labelWidth - 6
        elide: Text.ElideRight
        text: line.label
        color: Tokens.sideText
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
    ChoiceRow {
        id: choices
        x: line.stacked ? 0 : line.labelWidth
        y: line.stacked ? words.implicitHeight + 4 : (line.height - choices.itemHeight) / 2
        width: line.width - x
        onPicked: (v) => line.picked(v)
    }
}
