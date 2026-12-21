import QtQuick
import Zirah.Ui
import Zirah.Shell

// The way to type in use, in the top bar (canvas board TypingCJK): "EN",
// "拼", "あ", "한" in a small box; a click opens the typing menu
// (TypingMenu.qml). Shown while the typing service runs.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property string label: Typing.ready ? Typing.currentShort : ""
    readonly property bool lit: mouse.containsMouse || Shell.openPanel === "typing"
    visible: label !== ""
    width: visible ? Math.max(sz.cap, glyph.implicitWidth + 12) : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Typing: %1. Ctrl+Space switches").arg(currentName())
    function currentName() {
        for (const m of Typing.methods) if (m.id === Typing.current) return m.name + " · " + m.sub
        return label
    }

    Rectangle {
        anchors.centerIn: parent
        width: parent.width; height: Math.round(parent.height * 0.78)
        radius: light.square ? 0 : 5
        color: light.lit ? light.t.hover : "transparent"
        border.width: 1
        border.color: light.mono ? light.t.text : Qt.alpha(light.t.barText || light.t.text, 0.45)
    }
    Text {
        id: glyph
        anchors.centerIn: parent
        text: light.label
        color: light.t.barText || light.t.text
        font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1.5); font.weight: Font.Bold
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: Shell.togglePanel("typing")
    }
}
