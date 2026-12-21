import QtQuick
import Zirah.Ui

// A small slider in the tool bar: a name, the track and the value
Item {
    id: s
    property string label: ""
    property string valueText: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real trackWidth: 44
    property real stepSize: 1
    signal moved(real value)
    signal released()
    readonly property real frac: to > from ? Math.max(0, Math.min(1, (value - from) / (to - from))) : 0
    implicitWidth: row.implicitWidth
    implicitHeight: 30
    Accessible.role: Accessible.Slider
    Accessible.name: label
    activeFocusOnTab: true
    Keys.onLeftPressed: s.moved(Math.max(from, value - stepSize))
    Keys.onRightPressed: s.moved(Math.min(to, value + stepSize))

    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Text {
            visible: text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: s.label
            color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        }
        Item {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: s.trackWidth; height: 14
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 4; radius: Tokens.square ? 0 : 2
                color: Tokens.track
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
                Rectangle { width: parent.width * s.frac; height: parent.height; radius: parent.radius; color: Tokens.accFill }
            }
            Rectangle {
                x: parent.width * s.frac - 7; anchors.verticalCenter: parent.verticalCenter
                width: 14; height: 14; radius: Tokens.round ? 7 : 0
                color: "#FFFFFF"
                border.width: s.activeFocus ? 3 : 2; border.color: Tokens.accFill
            }
            MouseArea {
                anchors.fill: parent; anchors.margins: -6
                function set(mx) {
                    const f = Math.max(0, Math.min(1, (mx - 6) / track.width))
                    s.moved(Math.round((s.from + f * (s.to - s.from)) / s.stepSize) * s.stepSize)
                }
                onPressed: (e) => { s.forceActiveFocus(); set(e.x) }
                onPositionChanged: (e) => { if (pressed) set(e.x) }
                onReleased: s.released()
                onWheel: (w) => s.moved(Math.max(s.from, Math.min(s.to, s.value + (w.angleDelta.y > 0 ? s.stepSize : -s.stepSize))))
            }
        }
        Text {
            visible: text !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(28, implicitWidth)
            leftPadding: text !== "" ? 2 : 0      // clear of the knob, which reaches past the track
            text: s.valueText
            color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
}
