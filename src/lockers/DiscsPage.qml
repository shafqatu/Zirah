import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Disc images: the .iso files (and Zirah images) found in Downloads,
// Documents, the home folder and ~/Virtual machines/Disc images, as Lockers
// reads them (which system, which chip), and which VMs use them.
Item {
    id: page
    Component.onCompleted: Machines.refreshDiscs()

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: qsTr("Disc images")
        sub: qsTr("Systems to install, found in Downloads, Documents and your home folder.")
        PushButton { text: qsTr("Look again"); onClicked: Machines.refreshDiscs() }
        PushButton { text: qsTr("New virtual machine"); primary: true; onClicked: win.go("newVm") }
    }

    Rectangle {
        id: listCard
        anchors.top: head.bottom; anchors.topMargin: 14
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        clip: true

        ListView {
            id: list
            anchors.fill: parent
            model: Machines.discs
            boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: list.width; height: 58
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: Look.line }
                Rectangle {
                    id: icon
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 34; height: 34; radius: Look.square ? 0 : 17
                    color: Look.mono ? Look.paper : Look.heroOf(row.modelData.kind === "windows" ? "#2563EB" : row.modelData.kind === "zirah" ? "#1D4ED8" : "#0E7490").soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"; size: 18; lineWidth: 1.8; color: Look.ink }
                }
                Column {
                    anchors.left: icon.right; anchors.leftMargin: 12
                    anchors.right: chip.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    Text { width: parent.width; elide: Text.ElideMiddle; text: row.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: [row.modelData.os, Machines.niceSize(row.modelData.size), qsTr("in %1").arg(row.modelData.folder),
                               (row.modelData.usedBy || []).length ? qsTr("used by %1").arg(row.modelData.usedBy.join(", ")) : ""].filter(x => !!x).join(" · ")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Pill {
                    id: chip
                    anchors.right: make.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    text: !row.modelData.arch ? qsTr("Chip unknown") : row.modelData.fits ? qsTr("%1 · this computer’s chip").arg(row.modelData.archWords) : qsTr("%1 · another chip").arg(row.modelData.archWords)
                    tone: !row.modelData.arch ? "none" : row.modelData.fits ? "ok" : "warn"
                }
                PushButton {
                    id: make
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12
                    text: qsTr("Make a VM")
                    enabled: row.modelData.fits !== false
                    onClicked: win.newVmFrom(row.modelData.kind === "windows" ? "windows" : row.modelData.kind === "zirah" ? "zirah" : "disc", row.modelData.path)
                }
            }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 10 }
        Column {
            anchors.centerIn: parent
            width: Math.min(440, parent.width - 40)
            spacing: 10
            visible: Machines.discs.length === 0
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"; size: 40; color: Theme.c.muted; lineWidth: 1.6 }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("No disc images yet. Download one from a system’s own site (an .iso file) into Downloads, then make a virtual machine from it.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.2
            }
        }
    }
}
