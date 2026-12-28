import QtQuick
import Zirah.Ui

// Time to read, before anything works: a ring that fills, and the seconds left.
Item {
    id: ring
    property int secondsLeft: 30
    property int total: 30
    width: 88; height: 88
    Accessible.role: Accessible.StaticText
    Accessible.name: secondsLeft > 0 ? qsTr("%n seconds to read", "", secondsLeft) : qsTr("Read")
    readonly property string arc: {
        const f = Math.max(0, Math.min(0.9999, 1 - ring.secondsLeft / Math.max(1, ring.total)))
        if (f <= 0) return ""
        const a = 2 * Math.PI * f
        return "M60 8A52 52 0 " + (f > 0.5 ? 1 : 0) + " 1 " + (60 + 52 * Math.sin(a)).toFixed(2) + " " + (60 - 52 * Math.cos(a)).toFixed(2)
    }
    ArtBox {
        anchors.fill: parent
        vw: 120; vh: 120
        ArtPath { d: "M8 60a52 52 0 1 0 104 0a52 52 0 1 0 -104 0z"; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.track; line: ring.secondsLeft > 0 ? 9 : 0 }
        ArtPath { visible: ring.arc !== "" && ring.secondsLeft > 0; d: ring.arc || "M60 8"; stroke: FriendLook.full(FriendLook.amber); line: 9 }
        ArtPath { visible: ring.secondsLeft <= 0; d: "M8 60a52 52 0 1 0 104 0a52 52 0 1 0 -104 0z"; stroke: FriendLook.okInk; line: 9 }
    }
    Column {
        anchors.centerIn: parent
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: ring.secondsLeft > 0 ? FriendLook.clock(ring.secondsLeft) : ""; visible: text !== ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Math.min(22, Theme.fs(19)); font.weight: Font.Bold; Accessible.ignored: true }
        PathIcon { visible: ring.secondsLeft <= 0; anchors.horizontalCenter: parent.horizontalCenter; size: 30; lineWidth: 3; path: FriendLook.icons.check; color: FriendLook.okInk }
        Text { anchors.horizontalCenter: parent.horizontalCenter; visible: ring.secondsLeft > 0; width: Math.min(implicitWidth, 64); elide: Text.ElideRight; text: qsTr("to read", "time left to read the page"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); Accessible.ignored: true }
    }
}
