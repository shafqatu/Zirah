import QtQuick
import Ferrix.Ui

// One of the Edit panel's sliders: its name and value above a track. Centred
// ones (exposure, contrast …) fill from the middle; double-click resets.
Item {
    id: s
    property string label: ""
    property real value: 0
    property real from: -100
    property real to: 100
    property real step: 1
    property bool centred: from < 0
    property int decimals: 0
    property string suffix: ""
    property real defaultValue: centred ? 0 : from
    signal moved(real value)
    signal released()
    signal resetRequested()
    implicitHeight: 34
    implicitWidth: 240
    readonly property real frac: (value - from) / Math.max(1e-6, to - from)
    readonly property string shown: (value > 0 && centred ? "+" : "") + value.toFixed(decimals).replace("-", "−") + suffix
    Accessible.role: Accessible.Slider
    Accessible.name: label
    activeFocusOnTab: true
    Keys.onLeftPressed: { s.moved(Math.max(from, value - step)); s.released() }
    Keys.onRightPressed: { s.moved(Math.min(to, value + step)); s.released() }

    Text {
        x: 0; y: 0
        text: s.label
        font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        color: Tokens.sideText
    }
    Text {
        anchors.right: parent.right; y: 0
        text: s.shown
        font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
        color: s.value !== s.defaultValue ? Tokens.sideText : Tokens.sideMuted
    }
    Item {
        id: track
        x: 7; width: parent.width - 14
        y: 22; height: 4
        Rectangle { anchors.fill: parent; radius: 2; color: Tokens.track; border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink }
        Rectangle {
            visible: s.centred
            x: track.width / 2; y: -3; width: 1; height: 10; color: Tokens.sideMuted
        }
        Rectangle {
            readonly property real a: s.centred ? Math.min(0.5, s.frac) : 0
            readonly property real b: s.centred ? Math.max(0.5, s.frac) : s.frac
            x: a * track.width; width: (b - a) * track.width; height: parent.height
            radius: 2; color: Tokens.accFill
        }
        Rectangle {
            x: s.frac * track.width - 7; y: -5; width: 14; height: 14
            radius: Tokens.round ? 7 : 2
            color: Tokens.mono ? Tokens.paper : "#FFFFFF"
            border.width: Tokens.mono ? 1.5 : Tokens.classic ? 1 : (Tokens.glass || Tokens.dark ? 0 : 1)
            border.color: Tokens.mono ? Tokens.ink : Tokens.classic ? "#2A2D38" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18)
        }
    }
    MouseArea {
        anchors.fill: parent; anchors.topMargin: 14
        preventStealing: true
        function at(mx) {
            const f = Math.max(0, Math.min(1, (mx - track.x) / track.width))
            let v = s.from + f * (s.to - s.from)
            v = Math.round(v / s.step) * s.step
            // A small pull towards zero, so the middle is easy to find again
            if (s.centred && Math.abs(v) < (s.to - s.from) * 0.015) v = 0
            return v
        }
        onPressed: (m) => s.moved(at(m.x))
        onPositionChanged: (m) => { if (pressed) s.moved(at(m.x)) }
        onReleased: s.released()
        onDoubleClicked: { s.resetRequested(); s.released() }
    }
}
