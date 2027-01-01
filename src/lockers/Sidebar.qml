import QtQuick
import Zirah.Ui
import Zirah.Lockers

// The sidebar: the app, a search, what is here (everything, containers,
// boxes, virtual machines, projects), what is stored (images, disc images,
// saved data), and the engines' card (Podman, QEMU) with the space used.
Item {
    id: side
    property string current: "all"
    signal picked(string page)
    signal searched(string text)
    function focusSearch() { search.input.forceActiveFocus() }
    readonly property var t: Theme.t
    readonly property var totals: Lockers.totals
    readonly property var items: [
        { head: qsTr("Here") },
        { page: "all", label: qsTr("All"), icon: "grid", count: totals.all ?? "" },
        { page: "containers", label: qsTr("Containers"), icon: "cube", count: totals.containers ?? "" },
        { page: "boxes", label: qsTr("Linux boxes"), icon: "box", count: totals.boxes ?? "" },
        { page: "vms", label: qsTr("Virtual machines"), icon: "vm", count: Machines.names.length },
        { page: "projects", label: qsTr("Projects"), icon: "project", count: totals.projectCount ?? "" },
        { page: "commands", label: qsTr("Terminal commands"), icon: "term", count: "", isNew: BoxCommands.chosen === 0 && BoxCommands.folders.length === 0 },
        { head: qsTr("Stored") },
        { page: "images", label: qsTr("Images"), icon: "layers", count: Lockers.images.count },
        { page: "discs", label: qsTr("Disc images"), icon: "disc", count: Machines.discs.length || "" },
        { page: "data", label: qsTr("Saved data"), icon: "can", count: Lockers.volumes.count },
        { page: "copies", label: qsTr("Copies", "Lockers: the saved copies (backups) of a locker"), icon: "copies", count: "", isNew: !Copies.lockers.some(l => l.count > 0) }
    ]
    Component.onCompleted: Machines.refreshDiscs()
    // The space each kind uses: Podman's parts, then the virtual machines
    readonly property var diskParts: (Lockers.disk.parts || []).concat(Machines.totals.diskUsed > 0 ? [{ key: "vms", label: qsTr("Virtual machines"), bytes: Machines.totals.diskUsed }] : [])
    readonly property real diskTotal: (Lockers.disk.total || 0) + (Machines.totals.diskUsed || 0)

    Column {
        id: topCol
        anchors.fill: parent
        anchors.margins: 10
        spacing: 2

        Row {
            id: heading
            width: parent.width
            spacing: 10
            leftPadding: 6; topPadding: 4; bottomPadding: 10
            FxIcon { iconId: "containers"; size: 34; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: heading.width - 50
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Lockers"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Containers, boxes, machines"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
        Field {
            id: search
            width: parent.width - 4
            x: 2
            placeholder: qsTr("Search everything")
            onEdited: side.searched(text)
        }
        Item { width: 1; height: 6 }

        Repeater {
            model: side.items
            delegate: Item {
                id: entry
                required property var modelData
                readonly property bool on: !!modelData.page && modelData.page === side.current
                width: parent.width
                height: modelData.head ? 26 : 30
                Text {
                    visible: !!entry.modelData.head
                    x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    text: entry.modelData.head || ""
                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Rectangle {
                    visible: !entry.modelData.head
                    anchors.fill: parent
                    radius: Look.rowR
                    color: entry.on ? (Look.glass ? Qt.rgba(1, 1, 1, 0.16) : side.t.selBg) : (hover.containsMouse && !entry.modelData.later ? side.t.sideHover : "transparent")
                    border.width: entry.modelData.later ? 1 : 0
                    border.color: Look.mono ? side.t.sideText : Qt.rgba(Qt.color(side.t.sideText).r, Qt.color(side.t.sideText).g, Qt.color(side.t.sideText).b, 0.25)
                    opacity: entry.modelData.later ? 0.62 : 1
                    Rectangle {   // dashed look for the slot kept for later
                        visible: !!entry.modelData.later
                        anchors.fill: parent; anchors.margins: 1
                        radius: parent.radius
                        color: "transparent"
                    }
                    Rectangle {
                        id: iconBox
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        width: 22; height: 22
                        radius: Look.square ? 0 : 5
                        color: entry.on ? (Look.mono ? side.t.selText : Look.accentFill) : (Look.dark ? Qt.rgba(1, 1, 1, 0.08) : (Look.mono ? "transparent" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)))
                        PathIcon {
                            anchors.centerIn: parent
                            path: entry.modelData.icon === "disc" ? "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"
                                : entry.modelData.icon === "copies" ? "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4.5h4.5 M12 8v4l3 2" : Look.icons[entry.modelData.icon || "grid"]
                            size: 14; lineWidth: 2.2
                            color: entry.on ? (Look.mono ? side.t.selBg : "#FFFFFF") : side.t.sideText
                        }
                    }
                    Text {
                        anchors.left: iconBox.right; anchors.leftMargin: 9
                        anchors.right: newBadge.visible ? newBadge.left : countText.left; anchors.rightMargin: countText.text === "" && !newBadge.visible ? 0 : 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.label || ""
                        elide: Text.ElideRight
                        color: entry.on ? side.t.selText : side.t.sideText
                        font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: entry.on ? Font.DemiBold : Font.Normal
                    }
                    // A new page: a small "New" until it's used (a copy kept, a box chosen)
                    Rectangle {
                        id: newBadge
                        visible: !!entry.modelData.isNew
                        anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: newText.implicitWidth + 10; height: 16; radius: Look.square ? 0 : 8
                        color: entry.on ? Qt.rgba(1, 1, 1, 0.22) : (Look.mono ? side.t.sideText : Look.heroOf("#0F766E").soft)
                        Text { id: newText; anchors.centerIn: parent; text: qsTr("New"); color: entry.on ? side.t.selText : (Look.mono ? side.t.sideBg || "#FFFFFF" : Look.heroOf("#0F766E").ink); font.family: side.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                    }
                    Text {
                        id: countText
                        anchors.right: parent.right; anchors.rightMargin: text === "" ? 3 : 9
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.count !== undefined ? String(entry.modelData.count) : ""
                        color: entry.on ? side.t.selText : side.t.sideMuted
                        font.family: side.t.font; font.pixelSize: Theme.fs(11); font.italic: !!entry.modelData.later
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !entry.modelData.later
                        cursorShape: Qt.PointingHandCursor
                        onClicked: side.picked(entry.modelData.page)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: entry.modelData.later ? qsTr("Virtual machines: coming later") : (entry.modelData.label || "")
                }
            }
        }
    }

    // Podman's card: running as you, and the space used (in a window too short for it
    // under the list, a small screen at 150 %, it waits for more room)
    Rectangle {
        visible: y >= topCol.y + topCol.implicitHeight + 8
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 12
        height: cardCol.implicitHeight + 20
        radius: Look.ir
        color: Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.mono || Look.gray ? "#FFFFFF" : (Look.unix ? "#C3C7D2" : Qt.rgba(1, 1, 1, 0.7)))
        border.width: 1
        border.color: Look.cardBorder
        Column {
            id: cardCol
            x: 11; y: 10
            width: parent.width - 22
            spacing: 7
            Row {
                spacing: 7
                Rectangle { width: 8; height: 8; radius: Look.square ? 0 : 4; color: Lockers.status === "ok" ? Look.tone("ok").fill : Look.tone("warn").fill; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    width: cardCol.width - 15; elide: Text.ElideRight
                    text: (Lockers.version !== "" ? qsTr("Podman %1").arg(Lockers.version.split(".").slice(0, 2).join(".")) : qsTr("Podman"))
                          + (Machines.qemu && Machines.qemuVersion !== "" ? qsTr(" · QEMU %1").arg(Machines.qemuVersion.split(".").slice(0, 2).join(".")) : "")
                    color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(Machines.qemu ? 11 : 11.5); font.weight: Font.DemiBold
                }
            }
            Row {
                width: parent.width
                height: 6
                Repeater {
                    model: side.diskParts
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: (side.diskTotal > 0 ? modelData.bytes / side.diskTotal : 0) * parent.width
                        height: 6
                        color: Look.mono ? (index % 2 === 0 ? Look.ink : Look.paper) : (modelData.key === "vms" ? "#0E7490" : ["#2563EB", "#93C5FD", "#E95420", "#F59E0B"][index % 4])
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: (Lockers.diskEncrypted ? qsTr("runs as you · %1 used · %2 free on your encrypted disk") : qsTr("runs as you · %1 used · %2 free on your disk"))
                      .arg(Lockers.niceSize(side.diskTotal)).arg(Lockers.niceSize(Lockers.disk.free || Machines.freeDisk))
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
