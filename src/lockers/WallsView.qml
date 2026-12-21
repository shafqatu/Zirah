import QtQuick
import Zirah.Ui
import Zirah.Lockers

// What a container (or box) can reach, in plain words: four walls around
// it (your files, Zirah itself, going online, coming in), read from what
// Podman says about it, and the kinds side by side.
Item {
    id: view
    property string name: ""
    property var walls: ({ files: [], ports: [], online: true, privileged: false, box: false })
    readonly property var hero: Look.heroOf("#15803D")
    readonly property var deep: Look.deepOf("#15803D")
    Component.onCompleted: if (name !== "") Lockers.walls(name)
    onNameChanged: if (name !== "") Lockers.walls(name)
    Connections { target: Lockers; function onWallsReady(n, w) { if (n === view.name) view.walls = w } }

    readonly property var sides: {
        const w = view.walls
        const files = (w.files || []).filter(f => f.kind === "bind")
        const data = (w.files || []).filter(f => f.kind === "volume")
        const ports = w.ports || []
        const open = ports.filter(p => !p.local)
        return [
            { title: qsTr("Your files"), icon: "folder", tone: "ok", pill: qsTr("Walled"),
              text: files.length === 0 ? (data.length ? qsTr("None of your folders; it keeps its own saved data.") : qsTr("None of your folders. It sees only what’s inside it."))
                                       : qsTr("Only %1. The rest of your home is out of sight.").arg(files.map(f => f.source + (f.write ? "" : qsTr(" (read only)"))).join(", ")) },
            { title: qsTr("Zirah itself"), icon: "shield", tone: w.privileged ? "bad" : "ok", pill: w.privileged ? qsTr("Privileged") : qsTr("Walled"),
              text: w.privileged ? qsTr("It was made with extra privileges: it can reach devices and more. Make it again without them if you can.")
                                 : qsTr("Root inside is you outside: it can’t change the system, other apps or other containers.") },
            { title: qsTr("Going online"), icon: "globe", tone: w.online ? "info" : "ok", pill: w.online ? qsTr("Asks on Strict") : qsTr("Offline"),
              text: w.online ? qsTr("Through the app firewall: allowed on Standard, asks first on Strict.") : qsTr("It has no network at all.") },
            { title: qsTr("Coming in", "connections"), icon: "arrowIn", tone: open.length ? "warn" : "ok", pill: ports.length === 0 ? qsTr("Closed") : (open.length ? qsTr("Your network") : qsTr("This computer")),
              text: ports.length === 0 ? qsTr("No ports: nothing outside can reach it.")
                    : open.length ? qsTr("Port %1 is open to the network; the firewall still asks before other computers get in.").arg(open.map(p => p.host).join(", "))
                    : qsTr("Port %1 answers this computer only.").arg(ports.map(p => p.host).join(", ")) }
        ]
    }

    Rectangle {
        id: pic
        width: parent.width
        height: 250
        radius: Look.heroR
        border.width: 1; border.color: view.hero.border
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: view.hero.a }
            GradientStop { position: 1; color: view.hero.b }
        }
        readonly property real cw: Math.min(232, (width - 220) / 2)
        Canvas {
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d"); ctx.reset()
                ctx.strokeStyle = Look.mono ? Look.ink : view.hero.mid; ctx.lineWidth = 2
                ctx.setLineDash([5, 4])
                const cx = width / 2, l = 14 + pic.cw, r = width - 14 - pic.cw
                const lines = [[cx - 95, 110, l, 60], [cx - 95, 150, l, 190], [cx + 95, 110, r, 60], [cx + 95, 150, r, 190]]
                for (const s of lines) { ctx.beginPath(); ctx.moveTo(s[0], s[1]); ctx.bezierCurveTo((s[0] + s[2]) / 2, s[1], (s[0] + s[2]) / 2, s[3], s[2], s[3]); ctx.stroke() }
            }
            onWidthChanged: requestPaint()
        }
        Rectangle {
            x: pic.width / 2 - 95; y: 84
            width: 190; height: 92
            radius: Look.square ? 0 : 16
            color: "transparent"
            border.width: 3; border.color: Look.mono ? Look.ink : view.hero.mid
            Rectangle {
                anchors.centerIn: parent
                width: 160; height: 62
                radius: Look.ir
                border.width: Look.mono || Look.classic ? 1 : 0; border.color: view.deep.border
                gradient: Gradient { GradientStop { position: 0; color: view.deep.a } GradientStop { position: 1; color: view.deep.b } }
                Column {
                    anchors.centerIn: parent
                    spacing: 2
                    Text { anchors.horizontalCenter: parent.horizontalCenter; width: 150; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: view.name; color: view.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("runs as you, not as admin"); color: view.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
        Text { x: pic.width / 2 - 95; y: 186; width: 190; horizontalAlignment: Text.AlignHCenter; text: qsTr("THE WALLS AROUND IT"); color: view.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 0.6 }
        Repeater {
            model: view.sides
            delegate: Rectangle {
                required property var modelData
                required property int index
                x: index < 2 ? 14 : pic.width - width - 14
                y: index % 2 === 0 ? 14 : pic.height - height - 14
                width: pic.cw
                height: Math.max(96, sideCol.implicitHeight + 18)
                radius: Look.ir
                color: Look.cardSolid
                border.width: 1; border.color: Look.cardBorder
                Column {
                    id: sideCol
                    x: 11; y: 9; width: parent.width - 22
                    spacing: 4
                    Item {
                        width: parent.width; height: 20
                        Row {
                            spacing: 7
                            anchors.verticalCenter: parent.verticalCenter
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon]; size: 15; lineWidth: 2.2; color: Theme.c.text }
                            Text { width: sideCol.width - 22 - wallPill.width - 8; elide: Text.ElideRight; text: modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        }
                        Pill { id: wallPill; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; tone: modelData.tone; strong: true; fontSize: 10.5; text: modelData.pill }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1 }
                }
            }
        }
    }

    // The kinds side by side
    Rectangle {
        id: table
        anchors.top: pic.bottom; anchors.topMargin: 12
        anchors.bottom: parent.bottom
        width: parent.width
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        clip: true
        readonly property var rows: [
            [qsTr("Your home folder"), [["ok", qsTr("Only folders you share")], ["ok", qsTr("Its own home + folders you tick")]]],
            [qsTr("Windows and sound"), [["none", qsTr("No")], ["info", qsTr("Yes, as you chose")]]],
            [qsTr("Going online"), [["ok", qsTr("Through the app firewall")], ["ok", qsTr("Through the app firewall")]]],
            [qsTr("Others reaching it"), [["ok", qsTr("Ports you add: this computer")], ["ok", qsTr("No")]]],
            [qsTr("Admin rights"), [["ok", qsTr("Root inside it only")], ["ok", qsTr("sudo inside it only")]]]
        ]
        Column {
            anchors.fill: parent
            Row {
                x: 14; height: 32
                spacing: 10
                Text { width: 190; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Each kind, side by side"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Repeater {
                    model: [[qsTr("Containers"), "cube"], [qsTr("Linux boxes"), "box"]]
                    Row {
                        required property var modelData
                        width: (parent.parent.width - 14 - 190 - 40) / 2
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
                    width: parent.width
                    height: Math.max(34, (parent.parent.height - 32) / 5)
                    Rectangle { width: parent.width; height: 1; color: Look.line }
                    Row {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Text { width: 190; text: modelData[0]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Repeater {
                            model: modelData[1]
                            Row {
                                required property var modelData
                                width: (parent.parent.width - 14 - 190 - 40) / 2
                                spacing: 6
                                Rectangle { width: 8; height: 8; radius: Look.square ? 0 : 4; color: Look.tone(modelData[0]).fill; anchors.verticalCenter: parent.verticalCenter; border.width: Look.mono && modelData[0] === "none" ? 1 : 0; border.color: Look.ink }
                                Text { width: parent.width - 14; wrapMode: Text.Wrap; text: modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                    }
                }
            }
        }
    }
}
