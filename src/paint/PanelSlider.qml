import QtQuick
import Zirah.Ui

// A slider in the right panel: name and value above, a note below. With
// `stops` the track is a gradient (Brightness, Colour…) and shows no fill.
Item {
    id: s
    property string label: ""
    property string valueText: ""
    property string note: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property var stops: []             // colours along a gradient track
    property bool enabled: true
    property color textColor: Tokens.sideText
    property color noteColor: Tokens.sideMuted
    signal moved(real value)
    signal released()
    readonly property real frac: to > from ? Math.max(0, Math.min(1, (value - from) / (to - from))) : 0
    readonly property bool gradientTrack: stops.length > 1
    function stopAt(i) { return gradientTrack ? Math.min(1, i / (stops.length - 1)) : i / 6 }
    function colourAt(i) { return gradientTrack ? stops[Math.min(i, stops.length - 1)] : Tokens.track }
    implicitHeight: col.implicitHeight
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Slider
    Accessible.name: label
    activeFocusOnTab: enabled
    Keys.onLeftPressed: s.moved(Math.max(from, value - stepSize))
    Keys.onRightPressed: s.moved(Math.min(to, value + stepSize))

    Column {
        id: col
        width: parent.width
        spacing: 6
        Item {
            width: parent.width; height: name.implicitHeight
            Text { id: name; text: s.label; color: s.textColor; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { anchors.right: parent.right; text: s.valueText; color: s.textColor; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
        }
        Item {
            id: track
            width: parent.width; height: s.gradientTrack ? 6 : 4     // the knob reaches past it
            Rectangle {
                id: bar
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: s.gradientTrack ? 6 : 4
                radius: Tokens.square ? 0 : height / 2
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
                // A plain track is a gradient of one colour; up to seven colours along it otherwise
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: s.stopAt(0); color: s.colourAt(0) }
                    GradientStop { position: s.stopAt(1); color: s.colourAt(1) }
                    GradientStop { position: s.stopAt(2); color: s.colourAt(2) }
                    GradientStop { position: s.stopAt(3); color: s.colourAt(3) }
                    GradientStop { position: s.stopAt(4); color: s.colourAt(4) }
                    GradientStop { position: s.stopAt(5); color: s.colourAt(5) }
                    GradientStop { position: s.stopAt(6); color: s.colourAt(6) }
                }
                Rectangle { visible: !s.gradientTrack; width: parent.width * s.frac; height: parent.height; radius: parent.radius; color: Tokens.accFill }
            }
            Rectangle {
                x: parent.width * s.frac - 7; anchors.verticalCenter: parent.verticalCenter
                width: 14; height: 14; radius: Tokens.round ? 7 : 0
                color: "#FFFFFF"
                border.width: s.activeFocus ? 3 : 2; border.color: Tokens.mono ? Tokens.ink : (s.gradientTrack ? Tokens.accFill : Tokens.accFill)
            }
            MouseArea {
                anchors.fill: parent; anchors.topMargin: -7; anchors.bottomMargin: -7
                enabled: s.enabled
                function set(mx) {
                    const f = Math.max(0, Math.min(1, mx / track.width))
                    s.moved(Math.round((s.from + f * (s.to - s.from)) / s.stepSize) * s.stepSize)
                }
                onPressed: (e) => { s.forceActiveFocus(); set(e.x) }
                onPositionChanged: (e) => { if (pressed) set(e.x) }
                onReleased: s.released()
                onWheel: (w) => s.moved(Math.max(s.from, Math.min(s.to, s.value + (w.angleDelta.y > 0 ? s.stepSize : -s.stepSize))))
            }
        }
        Text {
            visible: s.note !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: s.note
            color: s.noteColor; font.family: Tokens.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
        }
    }
}
