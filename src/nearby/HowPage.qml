import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// How it works: one transfer step by step (LocalSend's protocol 2.2), and
// what keeps it safe, in plain words.
Item {
    id: page
    readonly property var t: win.t
    readonly property var c: win.c
    readonly property var steps: [
        { y: 70, right: true, t: qsTr("“I’m Sam’s phone”"), s: "UDP multicast 224.0.0.167 : 53317", kind: "accent", dash: true },
        { y: 128, right: false, t: qsTr("“I’m %1”").arg(win.st.name || qsTr("this computer")), s: qsTr("POST /register · both keys shown"), kind: "accent", dash: false },
        { y: 186, right: true, t: qsTr("“May I send 5 items?”"), s: qsTr("POST /prepare-upload (+ the code)"), kind: "accent", dash: false },
        { y: 292, right: false, t: qsTr("“Yes”, one token per file"), s: qsTr("200 OK · 403 if declined"), kind: "ok", dash: false },
        { y: 350, right: true, t: qsTr("The files, each checked"), s: qsTr("POST /upload · SHA-256 must match"), kind: "ok", dash: false },
        { y: 408, right: true, t: qsTr("Stop at any time"), s: "POST /cancel", kind: "bad", dash: true }
    ]

    Item {
        id: header
        width: parent.width; height: 44
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("How it works"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { text: qsTr("LocalSend’s open protocol, inside Zirah’s firewall"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    Rectangle {
        id: diagram
        y: header.height + 12
        width: Math.min(440, parent.width * 0.52); height: parent.height - y
        radius: win.c.square ? 0 : 12
        color: win.mono ? "transparent" : Qt.alpha("#475569", win.dark ? 0.18 : 0.07)
        border.width: 1; border.color: win.mono ? page.c.text : Qt.alpha("#475569", 0.25)
        clip: true
        Text { x: 14; y: 12; text: qsTr("ONE TRANSFER, STEP BY STEP · PROTOCOL 2.2"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
        Item {
            id: seq
            x: 10; y: 34; width: parent.width - 20; height: 450
            readonly property real lx: 66
            readonly property real rx: width - 66
            Canvas {
                anchors.fill: parent
                onWidthChanged: requestPaint()
                onPaint: {
                    const g = getContext("2d"); g.reset()
                    g.strokeStyle = win.mono ? "#000000" : (win.dark ? "rgba(255,255,255,0.3)" : "rgba(15,23,42,0.25)")
                    g.lineWidth = 1.5; g.setLineDash([4, 4])
                    for (const x of [seq.lx, seq.rx]) { g.beginPath(); g.moveTo(x, 40); g.lineTo(x, height); g.stroke() }
                    for (const s of page.steps) {
                        const y = s.y + 25
                        g.strokeStyle = String(win.fill(s.kind)); g.lineWidth = 2; g.setLineDash(s.dash ? [6, 5] : [])
                        g.beginPath(); g.moveTo(seq.lx + 6, y); g.lineTo(seq.rx - 6, y); g.stroke()
                        g.setLineDash([])
                        const tip = s.right ? seq.rx - 6 : seq.lx + 6, back = s.right ? -9 : 9
                        g.beginPath(); g.moveTo(tip + back, y - 5); g.lineTo(tip, y); g.lineTo(tip + back, y + 5); g.stroke()
                    }
                }
            }
            Repeater {
                model: [[seq.lx, qsTr("Sam’s phone"), qsTr("LocalSend app")], [seq.rx, win.st.name || qsTr("This computer"), qsTr("Nearby Share")]]
                delegate: Rectangle {
                    required property var modelData
                    x: modelData[0] - 64; y: 0; width: 128; height: 40
                    radius: win.c.square ? 0 : 8
                    color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                    Column {
                        anchors.centerIn: parent
                        Text { anchors.horizontalCenter: parent.horizontalCenter; width: 118; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                               text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData[2]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
            Repeater {
                model: page.steps
                delegate: Column {
                    required property var modelData
                    x: seq.lx + 10; y: modelData.y - 8; width: seq.rx - seq.lx - 20
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.t; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.s; color: page.c.muted; font.family: page.t.mono || "monospace"; font.pixelSize: Theme.fs(10.5) }
                }
            }
            Rectangle {
                x: seq.rx - 62; y: 230; width: 124; height: 44
                radius: win.c.square ? 0 : 8
                color: win.soft("warn"); border.width: 1; border.color: win.mono ? page.c.text : Qt.alpha(win.fill("warn"), 0.5)
                Column {
                    anchors.centerIn: parent
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("The card asks you"); color: win.tone("warn"); font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Accept / Decline"); color: win.tone("warn"); font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
        }
    }

    Column {
        x: diagram.width + 14; y: diagram.y
        width: parent.width - x
        spacing: 12
        Repeater {
            model: [
                { d: G.door, kind: "ok", title: qsTr("One door in the firewall"), pill: qsTr("Only while on"), rows: [
                    [qsTr("Port 53317"), qsTr("TCP and UDP, on networks you trust, only while someone can send")],
                    [qsTr("Off"), qsTr("Shut everywhere; sending still works")],
                    [qsTr("Untrusted Wi-Fi"), qsTr("Shut, unless you open it for 10 minutes (code always asked)")]] },
                { d: G.shield, kind: "accent", title: qsTr("App firewall and privacy"), pill: qsTr("Built in"), rows: [
                    [qsTr("Going online"), qsTr("As Nearby Share: allowed at Standard, asks once at Strict")],
                    [qsTr("No middleman"), qsTr("Across your network only: no account, no server")],
                    [qsTr("Encryption"), qsTr("HTTPS, and both sides show their key; unencrypted senders are refused")]] },
                { d: G.devices, kind: "ok", title: qsTr("Works with"), pill: qsTr("Free apps"), rows: [
                    [qsTr("LocalSend"), qsTr("For Android, iOS, Windows, macOS and Linux (protocol 2.2)")],
                    [qsTr("Not with"), qsTr("Phones’ built-in sharing, which uses closed protocols")],
                    [qsTr("Your key"), win.st.key || ""]] }
            ]
            delegate: Rectangle {
                required property var modelData
                width: parent.width; height: box.implicitHeight + 22
                radius: win.c.square ? 0 : 10
                color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                Column {
                    id: box
                    x: 14; y: 11; width: parent.width - 28
                    spacing: 6
                    Item {
                        width: parent.width; height: 20
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: modelData.d; color: win.tone(modelData.kind) }
                        Text { x: 24; anchors.verticalCenter: parent.verticalCenter; text: modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                        Rectangle {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            width: pt.implicitWidth + 16; height: 20; radius: win.c.square ? 0 : 10
                            color: win.soft(modelData.kind); border.width: win.mono ? 1 : 0; border.color: page.c.text
                            Text { id: pt; anchors.centerIn: parent; text: modelData.pill; color: win.tone(modelData.kind); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                    Repeater {
                        model: modelData.rows
                        delegate: Row {
                            required property var modelData
                            spacing: 10
                            Text { width: 104; text: modelData[0]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: box.width - 114; wrapMode: Text.Wrap; text: modelData[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
        }
    }
}
