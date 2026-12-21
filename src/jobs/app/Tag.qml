import QtQuick
import Zirah.Ui
import Zirah.Jobs

// A small rounded label: a result (ok, bad, warn, info, none), or where a job
// runs (a box's letter badge, or an icon).
Rectangle {
    id: tag
    property string text: ""
    property string kind: "none"     // ok, bad, warn, info, none, plain
    property string icon: ""
    property string letter: ""       // a box's badge: D, F
    property color letterBg: "#BE123C"
    property real fontSize: 11
    readonly property var t: Theme.t
    readonly property var tone: Look.tone(kind === "plain" ? "none" : kind)
    implicitWidth: row.implicitWidth + (letter !== "" ? 10 : 14)
    implicitHeight: 22
    radius: Look.square ? 0 : 11
    color: kind === "plain" ? (Look.mono ? Look.paper : "transparent") : tone.soft
    border.width: Look.mono || kind === "plain" ? 1 : 0
    border.color: Look.mono ? Look.ink : Look.line
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Rectangle {
            visible: tag.letter !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: 15; height: 15
            radius: Look.square || Look.classic ? 0 : 7.5
            color: Look.mono ? Look.ink : tag.letterBg
            Text { anchors.centerIn: parent; text: tag.letter; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: tag.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
        }
        PathIcon {
            visible: tag.icon !== "" && tag.letter === ""
            anchors.verticalCenter: parent.verticalCenter
            path: Look.icons[tag.icon] || ""
            size: 11; lineWidth: 2.4
            color: tag.kind === "plain" ? Theme.c.text : tag.tone.ink
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: tag.text
            color: tag.kind === "plain" ? Theme.c.text : tag.tone.ink
            font.family: tag.t.font; font.pixelSize: Theme.fs(tag.fontSize); font.weight: Font.DemiBold
        }
    }
}
