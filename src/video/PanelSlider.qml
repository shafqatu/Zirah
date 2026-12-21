import QtQuick
import Zirah.Ui
import Zirah.Video

// A labelled slider in a side panel: the name on the left, the value on the right.
Column {
    id: ps
    property string label: ""
    property string valueText: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real step: 1
    property bool centered: false
    signal moved(real value)
    width: parent ? parent.width : 200
    spacing: 2
    Item {
        width: parent.width; height: 18
        Text { text: ps.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        Text { anchors.right: parent.right; text: ps.valueText; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    }
    ValueSlider {
        width: parent.width
        value: ps.value; from: ps.from; to: ps.to; step: ps.step; centered: ps.centered
        name: ps.label
        onMoved: (v) => ps.moved(Math.round(v / ps.step) * ps.step)
    }
}
