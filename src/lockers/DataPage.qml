import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Saved data: Podman's volumes, where containers keep what must outlive them
// (a database's files). Kept when a container or project is removed.
Item {
    id: page
    Column {
        id: top
        x: 18; y: 14
        width: parent.width - 36
        spacing: 12
        PageHeader {
            width: parent.width
            title: qsTr("Saved data")
            sub: qsTr("What containers keep between starts. It stays when a container or project is removed.")
        }
    }
    Rectangle {
        anchors.top: top.bottom; anchors.topMargin: 12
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
            model: Lockers.volumes
            clip: true
            delegate: Item {
                id: v
                required property string key
                required property string name
                required property string sizeText
                required property int usedBy
                required property string project
                required property string createdText
                width: list.width; height: 52
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: Look.square ? 0 : 8
                    color: Look.heroOf("#F59E0B").soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: Look.icons.can; size: 17; color: Look.heroOf("#F59E0B").ink; lineWidth: 2 }
                }
                Column {
                    x: 54; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 54 - 260
                    Text { width: parent.width; elide: Text.ElideRight; text: v.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: (v.project !== "" ? qsTr("Project %1 · ").arg(v.project) : "") + qsTr("made %1").arg(v.createdText); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Pill { anchors.right: sz.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; tone: v.usedBy > 0 ? "ok" : "none"; text: v.usedBy > 0 ? qsTr("In use") : qsTr("Not in use") }
                Text { id: sz; anchors.right: bin.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; width: 64; horizontalAlignment: Text.AlignRight; text: v.sizeText; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                IconButton {
                    id: bin
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    icon: "trash"; label: qsTr("Remove %1").arg(v.name)
                    enabled: v.usedBy === 0
                    onClicked: win.ask(qsTr("Remove the saved data %1?").arg(v.name), qsTr("What a container kept here is deleted for good (%1). This can’t be undone.").arg(v.sizeText),
                                       qsTr("Remove for good"), () => Lockers.removeVolume(v.key))
                }
            }
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 60; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            visible: Lockers.volumes.count === 0
            text: qsTr("No saved data. Containers that keep data, such as databases, make it here.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
}
