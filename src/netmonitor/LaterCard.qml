import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// Decide later: what Quiet mode blocked without asking, each with Block and
// Allow. Answers you already gave still apply while Quiet mode is on.
Rectangle {
    id: card
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real rowHeight: 42
    readonly property real wanted: 10 + head.height + 6 + Math.max(1, Network.later.count) * rowHeight + 8
    radius: Look.ir
    color: c.card
    border.width: 1
    border.color: c.cardBorder

    Row {
        id: head
        x: 14; y: 10
        spacing: 8
        Text {
            id: title
            text: qsTr("Decide later")
            color: card.c.text
            font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            anchors.baseline: title.baseline
            text: Network.quiet ? qsTr("Blocked without asking while Quiet mode is on")
                                : qsTr("Blocked without asking while Quiet mode was on")
            color: card.c.muted
            font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    Text {
        visible: Network.later.count === 0
        x: 14; y: head.y + head.height + 12
        width: card.width - 28
        wrapMode: Text.Wrap
        text: qsTr("Nothing is waiting. While Quiet mode is on, apps that try something new wait here instead of asking.")
        color: card.c.muted
        font.family: card.t.font; font.pixelSize: Theme.fs(12)
    }

    ListView {
        id: rows
        x: 14
        anchors.top: head.bottom; anchors.topMargin: 6
        anchors.bottom: parent.bottom; anchors.bottomMargin: 6
        width: card.width - 28
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Network.later
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Decide later")
        delegate: Item {
            id: item
            required property var model
            width: rows.width
            height: card.rowHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: model.name + " → " + model.label + ", " + model.sub
            Rectangle { width: parent.width; height: 1; color: Look.line }
            AppTile {
                anchors.verticalCenter: parent.verticalCenter
                size: 26
                letter: item.model.letter; icon: item.model.icon; hasIcon: item.model.hasIcon
                appId: /^(container|project|containers):/.test(item.model.appKey || item.model.key || "") ? "org.zirah.Lockers" : (item.model.key || "").replace(/^app:/, "")
                light: item.model.light; dark: item.model.dark
            }
            Column {
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                width: buttons.x - x - 10
                spacing: 1
                Row {
                    width: parent.width
                    spacing: 0
                    Text {
                        id: appName
                        text: item.model.name
                        color: card.c.text
                        font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: Math.max(0, parent.width - appName.width)
                        elide: Text.ElideRight
                        text: " → " + item.model.label
                        color: card.c.text
                        font.family: card.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: item.model.sub
                    color: card.c.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.rightMargin: 1
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PushButton {
                    text: qsTr("Block")
                    width: Math.ceil(implicitWidth); height: 26; fontSize: 12; padding: 12
                    Accessible.name: qsTr("Block %1 from going to %2").arg(item.model.name).arg(item.model.label)
                    onClicked: Network.decideLater(item.model.id, "deny")
                }
                PushButton {
                    text: qsTr("Allow")
                    primary: true
                    width: Math.ceil(implicitWidth); height: 26; fontSize: 12; padding: 12
                    Accessible.name: qsTr("Allow %1 to go to %2").arg(item.model.name).arg(item.model.label)
                    onClicked: Network.decideLater(item.model.id, "allow")
                }
            }
        }
    }
    ScrollBar { flickable: rows; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: rows.top; anchors.bottom: rows.bottom }
}
