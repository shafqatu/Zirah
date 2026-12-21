import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// What a phone shares, each part a switch (canvas board PhoneAnswer, step
// "Android: allow"; Control Panel › Phones › What it shares draws the same)
Grid {
    id: grid
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ph: Phone.phone
    readonly property bool iphone: ph.kind === "iphone"
    readonly property var shares: ph.shares || ({})
    columns: width > 560 ? 2 : 1
    columnSpacing: 10; rowSpacing: 10
    // [key, glyph, title, what, hue]
    readonly property var parts: iphone ? [
        ["texts", G.message, qsTr("Texts and iMessages"), qsTr("New ones arrive here, and you can reply (switch “Show Notifications” on the iPhone)"), "#16A34A"],
        ["notifications", G.bell, qsTr("Other apps’ notifications"), qsTr("See and clear them here (switch “Share System Notifications”)"), "#E11D48"],
        ["names", G.person, qsTr("Names of who wrote"), qsTr("Names for numbers, kept with the messages (switch “Sync Contacts”)"), "#EA580C"],
        ["calls", G.call, qsTr("Calls"), qsTr("Who’s calling; answer or decline on the iPhone"), "#DB2777"]
    ] : [
        ["notifications", G.bell, qsTr("Notifications"), qsTr("Every app’s, with reply for chat apps"), "#E11D48"],
        ["texts", G.message, qsTr("Texts"), qsTr("Read and send SMS and MMS"), "#16A34A"],
        ["names", G.person, qsTr("Names"), qsTr("The phone’s contacts, for who wrote"), "#EA580C"],
        ["battery", G.battery, qsTr("Battery and signal"), qsTr("In the top bar while linked"), "#0D9488"],
        ["ring", G.ring, qsTr("Ring my phone"), qsTr("Loud, even when it’s on silent"), "#DC2626"],
        ["music", G.music, qsTr("Music on the phone"), qsTr("Play, pause and skip from here"), "#7C3AED"],
        ["clipboard", G.clipboard, qsTr("Shared clipboard"), qsTr("Never passwords; phone → here after a tap there"), "#475569"],
        ["calls", G.call, qsTr("Calls"), qsTr("Who’s calling; mute the ringer"), "#DB2777"]
    ]
    Repeater {
        model: grid.parts
        Rectangle {
            required property var modelData
            readonly property bool on: grid.shares[modelData[0]] !== false
            width: (grid.width - (grid.columns - 1) * grid.columnSpacing) / grid.columns
            height: Math.max(66, sc.implicitHeight + 22)
            radius: grid.c.radius
            color: on && modelData[0] === "texts" && !grid.iphone && !grid.ph.here ? grid.win.soft("warn", 0.1) : grid.c.card
            border.width: 1; border.color: grid.c.cardBorder
            IconTile { id: tile; x: 12; y: 12; size: 30; path: modelData[1]; fg: modelData[4]; bg: Qt.lighter(modelData[4], 1.9) }
            Column {
                id: sc
                x: 52; y: 11; width: parent.width - x - sw.width - 20; spacing: 2
                Text { width: parent.width; elide: Text.ElideRight; text: modelData[2]; color: grid.c.text; font.family: grid.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[3]; color: grid.c.muted; font.family: grid.t.font; font.pixelSize: Theme.fs(10.5) }
                Row {
                    spacing: 4
                    PathIcon { size: 10; lineWidth: 2.6; path: parent.parent.parent.on ? G.check : G.x; color: grid.win.tone(parent.parent.parent.on ? "ok" : "bad"); anchors.verticalCenter: parent.verticalCenter }
                    Text { text: parent.parent.parent.on ? qsTr("On") : qsTr("Off until you turn it on"); color: grid.win.tone(parent.parent.parent.on ? "ok" : "bad")
                           font.family: grid.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                }
            }
            Toggle {
                id: sw
                anchors.right: parent.right; anchors.rightMargin: 12; y: 14
                checked: parent.on
                name: modelData[2]
                onToggled: (v) => Phone.setShare(modelData[0], v)
            }
        }
    }
}
