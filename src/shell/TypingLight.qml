import QtQuick
import Zirah.Ui
import Zirah.Shell

// The way to type in use, on the top bar: its country's flag (the canvas
// board "KeyboardFlag", 21 Dec 2026), with a small tag when two ways share
// one (Urdu UR, Pashto PS); or letters in a small box ("EN", "拼", "あ") when
// it has no flag or the person chose letters (Control Panel › Appearance ›
// Top bar, Language & Region › Typing). A click opens the typing menu
// (TypingMenu.qml). Shown while the typing service runs.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal open(Item from)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property string label: Typing.ready ? Typing.currentShort : ""
    readonly property var way: {
        for (const m of Typing.methods) if (m.id === Typing.current) return m
        return null
    }
    readonly property bool flagged: Shell.topBar.keyboard !== "letters" && way !== null && (way.flag || "") !== "" && flag.ready
    readonly property string tag: flagged ? (way.tag || "") : ""
    readonly property bool lit: mouse.containsMouse || Shell.openPanel === "typing"
    readonly property bool shown: label !== ""
    visible: shown
    width: !shown ? 0 : flagged ? flag.width + (tag !== "" ? tagText.implicitWidth + 4 : 0) + 12 : Math.max(sz.cap, glyph.implicitWidth + 12)
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Typing: %1. Ctrl+Space switches").arg(currentName())
    function currentName() { return way ? way.name + " · " + way.sub : label }

    Rectangle {
        anchors.centerIn: parent
        width: parent.width; height: Math.round(parent.height * 0.78)
        radius: light.square ? 0 : 5
        color: light.lit ? light.t.hover : "transparent"
        // (letters keep the box they always had; a flag is its own picture)
        border.width: light.flagged ? 0 : 1
        border.color: light.mono ? light.t.text : Qt.alpha(light.t.barText || light.t.text, 0.45)
    }
    Text {
        id: glyph
        visible: !light.flagged
        anchors.centerIn: parent
        text: light.label
        color: light.t.barText || light.t.text
        font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1.5); font.weight: Font.Bold
    }
    Row {
        visible: light.flagged
        anchors.centerIn: parent
        spacing: 4
        FlagPicture {
            id: flag
            anchors.verticalCenter: parent.verticalCenter
            code: light.way ? (light.way.flag || "") : ""
            mono: light.mono
            height: Math.round(light.sz.cap * 0.58)
            width: Math.round(height * aspect)
        }
        Text {
            id: tagText
            visible: light.tag !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: light.tag
            color: light.t.barText || light.t.text
            font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 3); font.weight: Font.Bold
        }
    }
    // Its name and the key that switches, after a short hover, as a bar button's tip (BarButton.qml)
    Rectangle {
        visible: mouse.containsMouse && tipTimer.done && Shell.openPanel !== "typing"
        anchors.top: parent.bottom; anchors.topMargin: 6
        anchors.horizontalCenter: parent.horizontalCenter
        width: tipText.implicitWidth + 16; height: 22
        radius: light.t.popRadius > 0 ? 5 : 0
        color: light.t.popSolid; border.width: 1; border.color: light.t.popBorder
        Text { id: tipText; anchors.centerIn: parent; text: qsTr("%1 · Ctrl+Space switches").arg(light.way ? light.way.name : light.label); color: light.t.text; font.family: light.t.font; font.pixelSize: Theme.fs(11) }
    }
    Timer { id: tipTimer; property bool done: false; interval: 700; running: mouse.containsMouse; onTriggered: done = true; onRunningChanged: if (!running) done = false }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: light.open(light)
    }
}
