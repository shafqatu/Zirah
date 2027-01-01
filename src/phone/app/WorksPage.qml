import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// What works with each phone (canvas board PhoneAnswer, step "What works"):
// one row per thing, Android's column and the iPhone's, and why.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    // [glyph, what, android [kind, words], iphone [kind, words], why]
    readonly property var rows: [
        [G.message, qsTr("Texts (SMS)"), ["yes", qsTr("Read and reply")], ["part", qsTr("New ones only")], qsTr("iPhone hands over only what arrives while linked")],
        [G.message, qsTr("iMessages"), ["no", qsTr("Not on Android")], ["part", qsTr("New ones, one person")], qsTr("Through the iPhone’s message access (MAP)")],
        [G.message, qsTr("RCS chats"), ["part", qsTr("As notifications")], ["no", "—"], qsTr("Android lets no other app read RCS chats")],
        [G.refresh, qsTr("Older messages"), ["yes", qsTr("All on the phone")], ["no", qsTr("Stay on the iPhone")], qsTr("Zirah keeps what came for 30 days")],
        [G.people, qsTr("Group conversations"), ["yes", qsTr("Read and reply")], ["no", qsTr("Not readable")], qsTr("The same limit as Phone Link on Windows")],
        [G.picture, qsTr("Pictures in messages"), ["yes", qsTr("Open on click")], ["no", qsTr("“Photo”, open on phone")], ""],
        [G.bell, qsTr("Other apps’ notifications"), ["yes", qsTr("Reply where allowed")], ["part", qsTr("See and clear")], qsTr("iPhone’s notification service has no reply")],
        [G.call, qsTr("Calls"), ["part", qsTr("Ringing shown")], ["part", qsTr("Ringing shown")], qsTr("Talking through the computer: later (Bluetooth)")],
        [G.battery, qsTr("Battery"), ["yes", qsTr("With charging")], ["yes", qsTr("Level")], ""],
        [G.ring, qsTr("Ring a lost phone"), ["yes", qsTr("Even on silent")], ["no", qsTr("Use Find My")], ""],
        [G.clipboard, qsTr("Shared clipboard"), ["yes", qsTr("Both ways, never passwords")], ["no", "—"], qsTr("Android lets only the app in front read it")],
        [G.music, qsTr("Music on the phone"), ["yes", qsTr("Play, pause, skip")], ["no", qsTr("Later")], qsTr("iPhone: Apple’s media service, after a test")],
        [G.file, qsTr("Files"), ["yes", qsTr("Nearby Share")], ["yes", qsTr("Nearby Share")], qsTr("LocalSend app, as today")]
    ]
    component Mark: Rectangle {
        property var cell: ["yes", ""]
        // (no wider than its column: longer words are cut short, in full in the tip)
        property real room: 1e6
        width: Math.min(mt.implicitWidth + 30, room); height: 22; radius: page.c.square ? 0 : 11
        color: page.win.soft(cell[0] === "yes" ? "ok" : cell[0] === "no" ? "bad" : "warn", 0.15)
        border.width: page.win.mono ? 1 : 0; border.color: page.c.text
        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6
                   path: cell[0] === "yes" ? G.check : cell[0] === "no" ? G.x : "M6 12h12"
                   color: page.win.tone(cell[0] === "yes" ? "ok" : cell[0] === "no" ? "bad" : "warn") }
        Text { id: mt; x: 22; width: parent.width - 30; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: cell[1]
               color: page.win.tone(cell[0] === "yes" ? "ok" : cell[0] === "no" ? "bad" : "warn"); font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }

    Column {
        id: col
        x: 26; y: 22; width: page.width - 52
        spacing: 14
        Column {
            width: parent.width; spacing: 4
            Text { text: qsTr("What works with each phone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                   text: qsTr("The same app for both; what it can show depends on what each phone lets a computer see.") }
        }
        Rectangle {
            width: parent.width; height: table.implicitHeight + 16
            radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
            Column {
                id: table
                x: 14; y: 8; width: parent.width - 28
                readonly property real w1: width * 0.27
                readonly property real w2: width * 0.24
                readonly property real w3: width * 0.24
                Row {
                    height: 40
                    Text { width: table.w1 - 6; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: qsTr("On the computer"); color: page.c.muted
                           font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
                    Row { width: table.w2; spacing: 6; anchors.verticalCenter: parent.verticalCenter
                          PathIcon { size: 16; lineWidth: 2; path: G.robot; color: page.win.tone("ok") }
                          Column { width: table.w2 - 22 - 6
                                   Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Android"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                   Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Wi-Fi · KDE Connect app"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) } } }
                    Row { width: table.w3; spacing: 6; anchors.verticalCenter: parent.verticalCenter
                          PathIcon { size: 16; lineWidth: 2; path: G.apple; color: page.win.tone("warn") }
                          Column { width: table.w3 - 22 - 6
                                   Text { width: parent.width; elide: Text.ElideRight; text: qsTr("iPhone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                   Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Bluetooth · no app"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) } } }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Why"); color: page.c.muted
                           font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
                }
                Repeater {
                    model: page.rows
                    Item {
                        required property var modelData
                        width: table.width; height: Math.max(34, why.implicitHeight + 12)
                        Rectangle { width: parent.width; height: 1; color: page.c.divider }
                        Row {
                            width: table.w1; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                            PathIcon { size: 14; lineWidth: 2; path: modelData[0]; color: page.c.muted; anchors.verticalCenter: parent.verticalCenter }
                            Text { width: table.w1 - 14 - 8 - 6; elide: Text.ElideRight
                                   text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Mark { x: table.w1; anchors.verticalCenter: parent.verticalCenter; cell: modelData[2]; room: table.w2 - 6 }
                        Mark { x: table.w1 + table.w2; anchors.verticalCenter: parent.verticalCenter; cell: modelData[3]; room: table.w3 - 6 }
                        Text { id: why; x: table.w1 + table.w2 + table.w3; width: parent.width - x; anchors.verticalCenter: parent.verticalCenter
                               wrapMode: Text.Wrap; text: modelData[4]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
        Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
               text: qsTr("Checked against Microsoft’s Phone Link notes for iPhone and the KDE Connect protocol. What a real phone does can differ by model and system version.") }
    }
}
