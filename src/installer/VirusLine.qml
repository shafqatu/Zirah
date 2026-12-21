import QtQuick
import Zirah.Ui
import Zirah.Installer

// The virus check of a program from the internet, in one line of its window
// (the board VirusAround, "Just this once"): checking, no known virus (never
// "safe"), or why it wasn't checked.
Rectangle {
    id: line
    readonly property var v: Installer.virus || ({})
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Look.hue(line.v.state === "not" ? "#64748B" : "#4F46E5")
    visible: ["checking", "none", "not"].indexOf(v.state || "") >= 0
    width: parent ? parent.width : 300
    implicitHeight: visible ? Math.max(54, words.implicitHeight + 20) : 0
    height: implicitHeight
    radius: c.square ? 0 : 8
    color: hue.bg
    border.width: 1; border.color: hue.border
    Accessible.role: Accessible.StaticText
    Accessible.name: (v.title || "") + ". " + (v.text || "")
    Rectangle {
        id: box
        x: 12; anchors.verticalCenter: parent.verticalCenter
        width: 32; height: 32; radius: line.c.square ? 0 : 8
        color: Look.mono ? Look.paper : Look.alpha(line.hue.solid, Look.dark ? 0.28 : 0.13)
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.2; path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M16 16l4.5 4.5"; color: line.hue.ink }
    }
    Column {
        id: words
        anchors { left: box.right; leftMargin: 12; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 1
        Text { width: parent.width; wrapMode: Text.Wrap; text: line.v.title || ""; color: line.c.text; font.family: line.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; text: line.v.waiting ? qsTr("It goes on by itself when that’s done.") : line.v.text || ""; color: line.c.muted; font.family: line.t.font; font.pixelSize: Theme.fs(12) }
    }
}
