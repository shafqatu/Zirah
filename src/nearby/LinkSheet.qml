import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Share by link: for a phone without LocalSend. A code its camera opens; the
// files are locked here and opened on the phone with the key inside the code.
Sheet {
    id: sheet
    title: qsTr("Share by link")
    sheetWidth: 720
    property string problem: ""
    readonly property var link: Nearby.link
    readonly property bool open: !!link.open
    function start() {
        problem = ""
        if (Nearby.pending.length === 0) { problem = qsTr("Pick files first (Add files…), then share them by link."); return }
        problem = Nearby.shareLink()
    }

    Row {
        width: parent.width
        spacing: 20
        // The code
        Column {
            width: 228
            spacing: 10
            Rectangle {
                width: 228; height: 228
                radius: Theme.c.square ? 0 : 10
                color: "#FFFFFF"
                border.width: 1; border.color: Theme.c.cardBorder
                Canvas {
                    id: qr
                    anchors.fill: parent; anchors.margins: 14
                    property var rows: sheet.link.qr || []
                    onRowsChanged: requestPaint()
                    onPaint: {
                        const g = getContext("2d"); g.reset()
                        if (rows.length === 0) return
                        const n = rows.length, cell = Math.floor(width / n), off = Math.floor((width - cell * n) / 2)
                        g.fillStyle = "#000000"
                        for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (rows[y][x] === "1") g.fillRect(off + x * cell, off + y * cell, cell, cell)
                    }
                }
                Text {
                    visible: !sheet.open
                    anchors.centerIn: parent; width: 180; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("The code shows here"); color: "#64748B"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: sheet.open ? qsTr("Open for %1 more").arg(Qt.formatTime(new Date(Math.max(0, sheet.link.until - win.now) * 1000), "m:ss"))
                                 : qsTr("Not shared yet")
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                FButton { visible: !sheet.open; text: qsTr("Share these"); primary: true; onClicked: sheet.start() }
                FButton { visible: sheet.open; text: qsTr("New code"); onClicked: sheet.start() }
                FButton { property string command: "stopLink"; visible: sheet.open; text: qsTr("Stop"); danger: true; onClicked: win.run(command) }
            }
        }
        Column {
            width: parent.width - 248
            spacing: 12
            Text { text: qsTr("FOR A PHONE WITHOUT LOCALSEND"); color: win.tone("ok"); font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Point the phone’s camera at the code. Its browser opens the files.")
                   color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Repeater {
                model: [
                    { d: G.lock, k: "ok", t: qsTr("Encrypted here, opened on the phone"), s: qsTr("The key is inside the code the camera reads. It never goes over the network.") },
                    { d: G.wifi, k: "ok", t: qsTr("Only on a network you trust"), s: qsTr("Like Zirah Scan’s phone scanning: never on public Wi-Fi.") },
                    { d: G.clock, k: "accent", t: qsTr("Gone after 10 minutes"), s: qsTr("Or when you press Stop. New code makes the old one useless.") }
                ]
                delegate: Row {
                    required property var modelData
                    spacing: 10
                    Rectangle {
                        width: 26; height: 26; radius: Theme.c.square ? 0 : 13
                        color: win.soft(modelData.k); border.width: win.mono ? 1 : 0; border.color: Theme.c.text
                        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.3; path: modelData.d; color: win.tone(modelData.k) }
                    }
                    Column {
                        width: sheet.width > 0 ? Math.min(400, sheet.sheetWidth - 248 - 80) : 360
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.t; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.open ? win.plural((sheet.link.files || []).length, qsTr("Sharing %1 file"), qsTr("Sharing %1 files")) + (sheet.link.fetched > 0 ? " · " + win.plural(sheet.link.fetched, qsTr("%1 download started"), qsTr("%1 downloads started")) : "")
                                 : win.plural(Nearby.pending.length, qsTr("%1 file picked"), qsTr("%1 files picked"))
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Text { visible: sheet.problem !== ""; width: parent.width; wrapMode: Text.Wrap; text: sheet.problem; color: win.tone("bad"); font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
    }
    Row {
        anchors.right: parent.right
        FButton {
            id: closeButton
            text: qsTr("Close"); onClicked: sheet.dismissed()
            HoverHandler { id: closeButtonHover }
            HoverTip { target: closeButton; hovered: closeButtonHover.hovered; text: qsTr("Close") + " (Esc)" }
        }
    }
}
