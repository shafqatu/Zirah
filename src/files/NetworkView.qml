import QtQuick
import Zirah.Ui
import Zirah.Files

// Files > Network: the shared folders you're connected to, the computers on
// this network that share, and the addresses used before; Connect to
// Server for the rest.
Item {
    id: view
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    Component.onCompleted: NetPlaces.browse()

    component SectionTitle: Text {
        color: view.c.muted
        font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.letterSpacing: 0.4
    }
    // A computer or a share, as a card
    component PlaceCard: Rectangle {
        id: card
        property string title: ""
        property string detail: ""
        property string kind: "smb"
        property string action: ""
        property bool danger: false
        signal clicked()
        signal acted()
        width: 260; height: 64
        radius: view.square ? 0 : 12
        color: view.mono ? view.t.cBg : (mouse.containsMouse ? (view.t.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(1, 1, 1, 0.95)) : (view.t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.7)))
        border.width: 1
        border.color: view.mono ? view.t.cText : view.c.cardBorder || view.c.divider
        Rectangle {
            id: badge
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 38; height: 38; radius: view.square ? 0 : 10
            readonly property color hue: card.kind === "smb" ? "#2563EB" : "#0D9488"
            color: view.mono ? "transparent" : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, view.t.dark ? 0.24 : 0.13)
            border.width: view.mono ? 1 : 0; border.color: view.t.cText
            PathIcon {
                anchors.centerIn: parent
                size: 20; lineWidth: 1.8
                path: "M4 5h16v10H4z M8 19h8 M12 15v4"
                color: view.mono ? view.t.cText : badge.hue
            }
        }
        Column {
            anchors.left: badge.right; anchors.leftMargin: 10
            anchors.right: act.visible ? act.left : parent.right; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: card.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideMiddle; text: card.detail; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: card.clicked() }
        Text {
            id: act
            visible: card.action !== ""
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            text: card.action
            color: card.danger && !view.mono ? view.t.danger : (view.mono ? view.t.cText : view.t.accent)
            font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: card.acted() }
        }
        Accessible.role: Accessible.Button
        Accessible.name: title
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            x: 24; y: 22
            width: flick.width - 48
            spacing: 14

            Row {
                width: parent.width
                spacing: 14
                Column {
                    width: parent.width - connectButton.width - 14
                    spacing: 3
                    Text { text: qsTr("Network"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Shared folders on other computers: Windows and Samba (SMB), and SSH (SFTP). Passwords aren’t kept.")
                        color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                FButton { id: connectButton; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Connect to Server…"); primary: true; onClicked: view.host.connectToServer("") }
            }

            SectionTitle { visible: NetPlaces.connected.length > 0; text: qsTr("CONNECTED") }
            Flow {
                visible: NetPlaces.connected.length > 0
                width: parent.width
                spacing: 10
                Repeater {
                    model: NetPlaces.connected
                    delegate: PlaceCard {
                        required property var modelData
                        title: modelData.name
                        detail: modelData.address
                        kind: modelData.kind
                        action: qsTr("Disconnect")
                        danger: true
                        onClicked: view.host.openPath(modelData.path)
                        onActed: { const why = NetPlaces.disconnect(modelData.path); if (why) view.host.toast(why) }
                    }
                }
            }

            SectionTitle { text: qsTr("ON THIS NETWORK") }
            Flow {
                width: parent.width
                spacing: 10
                Repeater {
                    model: NetPlaces.found
                    delegate: PlaceCard {
                        required property var modelData
                        title: modelData.name
                        detail: (modelData.kind === "smb" ? qsTr("Windows / Samba") : qsTr("SSH")) + " · " + modelData.host
                        kind: modelData.kind
                        onClicked: view.host.connectToServer(modelData.kind === "smb" ? "smb://" + modelData.host + "/" : "sftp://" + modelData.host + "/")
                    }
                }
            }
            Text {
                visible: NetPlaces.found.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("No computers sharing folders were found here. You can still connect to one by its address.")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
            }

            SectionTitle { visible: NetPlaces.recent.length > 0; text: qsTr("USED BEFORE") }
            Flow {
                visible: NetPlaces.recent.length > 0
                width: parent.width
                spacing: 10
                Repeater {
                    model: NetPlaces.recent
                    delegate: PlaceCard {
                        required property string modelData
                        title: NetPlaces.parse(modelData).host || modelData
                        detail: modelData
                        kind: NetPlaces.parse(modelData).kind || "smb"
                        action: qsTr("Forget")
                        onClicked: view.host.connectToServer(modelData)
                        onActed: NetPlaces.forget(modelData)
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 1; y: 2; height: parent.height - 4 }
}
