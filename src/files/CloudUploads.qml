import QtQuick
import Ferrix.Ui
import Ferrix.Clouds
import "CloudParts.js" as P

// The uploads card (the board's "Uploading" step): Files' copies of what
// changed here, going up to the drive's service, with Pause. On a metered
// network or while paused it says they wait, and why.
Glass {
    id: card
    required property var host
    property var drive: ({})
    readonly property var t: Theme.t
    readonly property var queue: drive.queue || []
    readonly property bool waiting: Clouds.paused || (Clouds.metered && (Clouds.state.settings || {}).metered !== "normal") || !Clouds.online
    kind: "menu"
    visible: queue.length > 0
    height: col.implicitHeight + 24

    Column {
        id: col
        x: 14; y: 12
        width: parent.width - 28
        spacing: 8
        Item {
            width: parent.width; height: Math.max(head.implicitHeight, pause.height)
            Row {
                id: head
                spacing: 8
                anchors.verticalCenter: parent.verticalCenter
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: card.waiting ? P.icon.pause : P.icon.up; color: card.waiting ? card.t.warnDot : card.t.accent }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        text: card.waiting ? qsTr("Waiting to go up to %1").arg(card.drive.name) : qsTr("Uploading to %1").arg(card.drive.name)
                        color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        text: (card.queue.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(card.queue.length)) + " · " + P.size(card.drive.queuedBytes)
                              + (Clouds.paused ? " · " + qsTr("paused") : !Clouds.online ? " · " + qsTr("no internet") : Clouds.metered && card.waiting ? " · " + qsTr("metered network") : "")
                        color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            PushButton {
                id: pause
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                fontSize: 11.5
                text: Clouds.paused ? qsTr("Resume") : qsTr("Pause")
                onClicked: Clouds.ask("pause", { on: !Clouds.paused }, () => {})
            }
        }
        Repeater {
            model: card.queue.slice(0, 3)
            delegate: Item {
                required property var modelData
                width: col.width; height: 22
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: modelData.uploading ? P.icon.up : P.icon.more; color: modelData.uploading ? card.t.accent : card.t.muted }
                Text {
                    x: 20; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.55 - 20; elide: Text.ElideMiddle
                    text: String(modelData.name).split("/").pop()
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Rectangle {
                    x: parent.width * 0.55; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.25; height: 4; radius: 2
                    color: card.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
                    Rectangle {
                        height: parent.height; radius: 2
                        color: card.t.accent
                        width: modelData.uploading ? parent.width * runner.f : 0
                        SequentialAnimation on opacity { running: modelData.uploading && !Theme.reduceMotion; loops: Animation.Infinite; NumberAnimation { to: 0.45; duration: Theme.durBreath } NumberAnimation { to: 1; duration: Theme.durBreath } }
                    }
                }
                Text {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: modelData.uploading ? P.size(modelData.size) : (modelData.tries > 0 ? qsTr("trying again") : qsTr("next"))
                    color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Text {
            visible: card.queue.length > 3
            text: qsTr("and %1 more").arg(card.queue.length - 3)
            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
        }
    }
    QtObject { id: runner; property real f: 0.6 }
}
