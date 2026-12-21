import QtQuick
import Zirah.Ui

// The Zirah mark as the board draws it: blue steel in the modern themes, a
// flat gunmetal door in the classic ones, ink in Mono; white on a deep card
Item {
    id: m
    property int size: 40
    property bool light: false
    // Blue steel where the picture loads (the SVG image plugin); the flat door otherwise
    readonly property bool metal: !Look.mono && !Look.classic && steel.status === Image.Ready
    width: size; height: size
    Image {
        id: steel
        visible: m.metal
        anchors.fill: parent
        source: Qt.resolvedUrl("zirah-mark-metal.svg")
        sourceSize: Qt.size(m.size * 2, m.size * 2)
        smooth: true
        mipmap: true
    }
    Mark {
        visible: !m.metal
        size: m.size
        finish: "flat"
        ink: m.light ? (Look.mono ? Look.paper : "#FFFFFF") : Look.mono ? Look.ink : Look.dk ? Theme.t.text : Look.classic ? "#2A2D38" : "#0F172A"
        accent: m.light ? (Look.mono ? Look.paper : "#FFFFFF") : Look.mono ? Look.ink : Look.classic ? (Look.dk ? Theme.t.accent : "#5D6F99") : "#2563EB"
    }
}
