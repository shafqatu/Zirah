import QtQuick
import Zirah.Ui

// How long the code still lives: a ring that empties, and the minutes in it.
Item {
    id: ring
    property int stays: 0
    property int total: 600
    readonly property bool soon: stays <= 60
    width: 92; height: 92
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("This code works for %1 more").arg(stays >= 60 ? (Math.ceil(stays / 60) === 1 ? qsTr("1 minute") : qsTr("%n minutes", "", Math.ceil(stays / 60))) : (stays === 1 ? qsTr("1 second") : qsTr("%n seconds", "", stays)))
    readonly property string arc: {
        const f = Math.max(0, Math.min(0.9999, ring.stays / Math.max(1, ring.total)))
        if (f <= 0) return ""
        // It empties as a clock's hand goes: what's left ends at the top
        const a = 2 * Math.PI * f
        return "M60 8A52 52 0 " + (f > 0.5 ? 1 : 0) + " 1 " + (60 + 52 * Math.sin(a)).toFixed(2) + " " + (60 - 52 * Math.cos(a)).toFixed(2)
    }
    ArtBox {
        anchors.fill: parent
        vw: 120; vh: 120
        ArtPath { d: "M8 60a52 52 0 1 0 104 0a52 52 0 1 0 -104 0z"; stroke: FriendLook.mono ? FriendLook.ink : FriendLook.track; line: 1.5 }
        ArtPath { visible: ring.arc !== ""; d: ring.arc || "M60 8"; stroke: ring.soon ? FriendLook.full(FriendLook.red) : FriendLook.samFill; line: 8 }
    }
    Column {
        anchors.centerIn: parent
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: FriendLook.clock(ring.stays); color: ring.soon ? FriendLook.badInk : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Math.min(24, Theme.fs(20)); font.weight: Font.Bold; Accessible.ignored: true }
        Text { anchors.horizontalCenter: parent.horizontalCenter; width: Math.min(implicitWidth, 70); elide: Text.ElideRight; text: qsTr("left", "time that is left"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); Accessible.ignored: true }
    }
}
