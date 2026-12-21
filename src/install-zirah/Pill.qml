import QtQuick
import Zirah.Ui

// A small status label: ok, warn, bad, info or none (the board's pills)
Rectangle {
    id: pill
    property string text: ""
    property string kind: "ok"
    readonly property var tone: Look.tone[kind] || Look.tone.none
    implicitWidth: label.implicitWidth + 16
    implicitHeight: 20
    radius: Look.k.pillR
    color: tone.soft
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink
    Text {
        id: label
        anchors.centerIn: parent
        text: pill.text
        color: pill.tone.ink
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }
}
