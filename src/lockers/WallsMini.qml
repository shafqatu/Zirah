import QtQuick
import Zirah.Ui
import Zirah.Lockers

// A box's walls in short: the folders it was given, and what it can use.
Rectangle {
    id: mini
    property string name: ""
    readonly property var row: Lockers.totals.all >= 0 ? Lockers.item(name) : ({})
    property var walls: ({ files: [], online: true, devices: 0 })
    Component.onCompleted: if (name !== "") Lockers.walls(name)
    onNameChanged: if (name !== "") Lockers.walls(name)
    Connections { target: Lockers; function onWallsReady(n, w) { if (n === mini.name) mini.walls = w } }
    readonly property var shared: (walls.files || []).filter(f => f.kind === "bind" && !f.source.startsWith("Linux files/"))
    height: col.implicitHeight + 18
    radius: Look.ir
    color: Look.cardSolid
    border.width: 1; border.color: Look.cardBorder
    Column {
        id: col
        x: 11; y: 9; width: parent.width - 22
        spacing: 6
        Row {
            spacing: 7
            PathIcon { path: Look.icons.shield; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
            Text { text: qsTr("What it can reach"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: mini.shared.length === 0 ? (mini.row.kind === "box" && !mini.row.appsBox ? qsTr("Only its own home. A folder of yours opens while a command you typed there runs.") : qsTr("None of your folders: only its own home."))
                                           : qsTr("Your folders: %1.").arg(mini.shared.map(f => f.source + (f.write ? "" : qsTr(" (read only)"))).join(", "))
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Flow {
            width: parent.width
            spacing: 5
            Pill { icon: "globe"; tone: mini.walls.online ? "info" : "none"; text: mini.walls.online ? qsTr("Online, through the firewall") : qsTr("Offline") }
            Pill { icon: "chip"; tone: (mini.walls.devices || 0) > 0 ? "info" : "none"; text: (mini.walls.devices || 0) > 0 ? qsTr("Graphics and devices") : qsTr("No devices") }
            Pill {
                readonly property bool on: (Boxes.hardware.switches || []).indexOf(mini.name) >= 0 && Boxes.hardware.computer === true
                icon: "usb"; tone: on ? "info" : "none"
                text: on ? qsTr("Probes and serial ports") : qsTr("No probes or serial ports")
            }
            Pill { icon: "lock"; tone: "ok"; text: qsTr("Not your passwords") }
            Pill { icon: "shield"; tone: "ok"; text: qsTr("No admin rights on Zirah") }
        }
    }
}
