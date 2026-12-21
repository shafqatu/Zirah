import QtQuick
import Zirah.Ui
import Zirah.Lockers

// What a virtual machine can reach, as on the board: six walls around it
// (what it has, left; what it can't have, right) read from its settings, and
// the three kinds side by side.
Column {
    id: view
    property var v: ({})
    readonly property var hero: Look.heroOf("#0E7490")
    readonly property var deep: Look.deepOf("#0E7490")
    readonly property var shares: v.shares || []
    spacing: 12

    readonly property var leftWalls: [
        { icon: "folder", tone: "ok", title: qsTr("Folders you share"),
          text: shares.length === 0 ? qsTr("None yet. Add them in its window.") : shares.map(s => s.tag + (s.readOnly ? qsTr(" read only") : "")).join("; ") },
        { icon: "window", tone: "ok", title: qsTr("Its own window"), text: qsTr("The keyboard goes in only while it has the focus") },
        { icon: "usb", tone: (v.usb || []).length ? "warn" : "info", title: qsTr("USB devices you give"),
          text: (v.usb || []).length ? qsTr("%n given now; they come back when it stops", "", (v.usb || []).length) : qsTr("Taken from this computer while it has them") }
    ]
    readonly property var rightWalls: [
        { icon: "globe", tone: v.network === "none" ? "ok" : "info", title: qsTr("Going online"),
          text: v.network === "none" ? qsTr("No network at all") : qsTr("App firewall, as “%1”").arg(v.name || "") },
        { icon: "arrowIn", tone: "ok", title: qsTr("Others reaching it"), text: qsTr("Nothing comes in: no ports are open to it") },
        { icon: "lock", tone: "ok", title: qsTr("The rest of your home"), text: qsTr("QEMU gets only its own files") }
    ]

    Rectangle {
        id: pic
        width: parent.width
        height: 270
        radius: Look.heroR
        border.width: 1; border.color: view.hero.border
        gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: view.hero.a } GradientStop { position: 1; color: view.hero.b } }
        readonly property real cw: Math.min(230, (width - 260) / 2)
        readonly property real rowH: (height - 28) / 3
        Canvas {
            id: wallCanvas
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d"); ctx.reset()
                ctx.lineWidth = 2
                const cx = width / 2, l = 14 + pic.cw, r = width - 14 - pic.cw
                for (let i = 0; i < 3; ++i) {
                    const y = 14 + pic.rowH * i + pic.rowH / 2
                    for (const side of [[cx - 62, l, view.leftWalls[i].tone], [cx + 62, r, view.rightWalls[i].tone]]) {
                        ctx.strokeStyle = Look.mono ? Look.ink : (side[2] === "ok" ? Look.tone("ok").fill : side[2] === "warn" ? Look.tone("warn").fill : view.hero.mid)
                        ctx.setLineDash(side[2] === "ok" && side[0] > cx ? [5, 4] : [])
                        ctx.beginPath(); ctx.moveTo(side[0], height / 2); ctx.bezierCurveTo((side[0] + side[1]) / 2, height / 2, (side[0] + side[1]) / 2, y, side[1], y); ctx.stroke()
                    }
                }
            }
            onWidthChanged: requestPaint()
            Connections { target: view; function onVChanged() { wallCanvas.requestPaint() } }
        }
        // The VM, in its walls
        Rectangle {
            x: pic.width / 2 - 62; y: pic.height / 2 - 64
            width: 124; height: 128
            radius: Look.square ? 0 : 18
            color: "transparent"
            border.width: 3; border.color: Look.mono ? Look.ink : view.hero.mid
            Rectangle {
                anchors.centerIn: parent
                width: 104; height: 108
                radius: Look.ir
                border.width: Look.mono || Look.classic ? 1 : 0; border.color: view.deep.border
                gradient: Gradient { GradientStop { position: 0; color: view.deep.a } GradientStop { position: 1; color: view.deep.b } }
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 12
                    spacing: 4
                    FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "containers"; size: 30 }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: view.v.name || ""; color: view.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("%1 · QEMU, as you").arg(view.v.os || ""); color: view.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10) }
                }
            }
        }
        Repeater {
            model: view.leftWalls.concat(view.rightWalls)
            delegate: Rectangle {
                required property var modelData
                required property int index
                readonly property bool isLeft: index < 3
                x: isLeft ? 14 : pic.width - width - 14
                y: 14 + (index % 3) * pic.rowH + (pic.rowH - height) / 2
                width: pic.cw
                height: Math.min(pic.rowH - 6, Math.max(58, sideCol.implicitHeight + 14))
                radius: Look.ir
                color: Look.cardSolid
                border.width: 1; border.color: Look.cardBorder
                Rectangle {
                    id: mark
                    x: 10; y: 10; width: 20; height: 20; radius: Look.square ? 0 : 10
                    color: Look.tone(modelData.tone).soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon {
                        anchors.centerIn: parent
                        path: isLeft ? (modelData.tone === "ok" ? Look.icons.ok : Look.icons.warn) : (modelData.tone === "ok" ? Look.icons.x : Look.icons.warn)
                        size: 11; lineWidth: 2.6; color: Look.tone(modelData.tone).ink
                    }
                }
                Column {
                    id: sideCol
                    x: 38; y: 8; width: parent.width - 48
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }

    // Each kind, side by side
    Rectangle {
        id: table
        width: parent.width
        height: tableCol.implicitHeight
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        clip: true
        readonly property real colW: (width - 28 - 170) / 3
        readonly property var rows: [
            [qsTr("Its own kernel"), qsTr("No, Zirah’s"), qsTr("No, Zirah’s"), qsTr("Yes: any system, Windows too")],
            [qsTr("Your home folder"), qsTr("Folders you share"), qsTr("Its own home + folders you share"), qsTr("Folders you share")],
            [qsTr("Windows and sound"), qsTr("No"), qsTr("Yes, like any app"), qsTr("In its own window")],
            [qsTr("Going online"), qsTr("App firewall, by name"), qsTr("App firewall, by name"), qsTr("App firewall, by name")],
            [qsTr("Speed"), qsTr("Full"), qsTr("Full"), qsTr("Full on the same chip; another chip emulated")]
        ]
        Column {
            id: tableCol
            width: parent.width
            Row {
                x: 14; height: 32
                Text { width: 170; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Each kind, side by side"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Repeater {
                    model: [[qsTr("Containers"), "cube"], [qsTr("Linux boxes"), "box"], [qsTr("Virtual machines"), "vm"]]
                    Row {
                        required property var modelData
                        width: table.colW
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon { path: Look.icons[modelData[1]]; size: 14; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: modelData[0]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                }
            }
            Repeater {
                model: table.rows
                delegate: Item {
                    required property var modelData
                    width: table.width; height: 34
                    Rectangle { width: parent.width; height: 1; color: Look.line }
                    Row {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        Text { width: 170; text: modelData[0]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Repeater {
                            model: modelData.slice(1)
                            Text {
                                required property var modelData
                                required property int index
                                width: table.colW; elide: Text.ElideRight
                                text: modelData
                                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: index === 2 ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }
        }
    }
}
