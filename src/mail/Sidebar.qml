import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// The mailboxes, on their floating panel (the Panel paints it): Mail's name
// and New message, then all inboxes, local drafts, then each account's folders
// under its heading. A heading opens the account's settings; a problem shows there.
Item {
    id: side
    required property var host
    readonly property var t: Theme.t

    // Who this is, as USB Maker's sidebar names itself, and New message
    Column {
        id: identity
        x: 14; y: 14
        width: parent.width - 28
        spacing: 14
        Row {
            width: parent.width
            spacing: 10
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36
                FxIcon { id: mark; anchors.fill: parent; size: 36; iconId: "mail" }
                IconTile { visible: !mark.available; anchors.fill: parent; size: 36; path: Icons.unread; fg: "#2563EB"; bg: "#DBEAFE" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 46
                spacing: 1
                Text {
                    text: qsTr("Mail")
                    color: side.t.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: Mail.accounts.length === 1 ? Mail.accounts[0].email
                          : Mail.accounts.length > 1 ? qsTr("%1 accounts").arg(Mail.accounts.length)
                          : qsTr("No accounts yet")
                    color: side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        PushButton {
            id: newButton
            width: parent.width
            implicitHeight: 32
            primary: true
            text: qsTr("New message")
            enabled: Mail.accounts.length > 0
            readonly property string command: "newMessage"
            onClicked: side.host.run(command)
            HoverHandler { id: newHover }
            HoverTip { target: newButton; hovered: newHover.hovered; commands: side.host.commandList; command: newButton.command; text: newButton.text }
        }
    }

    Flickable {
        id: flick
        x: 8; y: identity.y + identity.height + 8
        width: parent.width - 16
        height: footer.y - y - 6
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            spacing: 1
            Repeater {
                model: Mail.boxes
                delegate: Item {
                    id: item
                    required property var modelData
                    required property int index
                    readonly property bool head: modelData.kind === "head"
                    readonly property bool on: !head && modelData.key === Mail.box
                    width: col.width
                    height: head ? headCol.implicitHeight + 16 : 30

                    // An account's heading
                    Column {
                        id: headCol
                        visible: item.head
                        x: 8; y: 12
                        width: parent.width - 16
                        spacing: 2
                        Text {
                            width: parent.width
                            text: item.modelData.label || ""
                            elide: Text.ElideRight
                            color: side.t.sideMuted
                            font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        }
                        Text {
                            visible: !!item.modelData.problem
                            width: parent.width
                            text: item.modelData.signIn ? qsTr("Needs signing in again") : qsTr("Can't reach the server")
                            color: side.t.danger
                            font.family: side.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    MouseArea {
                        id: headMouse
                        visible: item.head
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Settings for %1").arg(item.modelData.label || "")
                        onClicked: side.host.run("settings:" + Mail.accounts.findIndex(a => a.id === item.modelData.account))
                    }
                    HoverTip { target: headMouse; hovered: headMouse.visible && headMouse.containsMouse; text: headMouse.Accessible.name }

                    // A mailbox
                    Rectangle {
                        id: face
                        visible: !item.head
                        anchors.fill: parent
                        radius: side.t.appRadius > 0 ? 7 : 0
                        readonly property color flat: item.on ? side.t.selBg : (mouse.containsMouse ? side.t.sideHover : "transparent")
                        gradient: Gradient {
                            GradientStop { position: 0; color: item.on && side.t.selGrad.length === 2 ? side.t.selGrad[0] : face.flat }
                            GradientStop { position: 1; color: item.on && side.t.selGrad.length === 2 ? side.t.selGrad[1] : face.flat }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: (item.modelData.label || "") + (item.modelData.count ? ", " + item.modelData.count : "")
                        PathIcon {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            size: 15
                            path: Icons.forUse(item.modelData.use || "")
                            color: item.on ? side.t.selIcon : side.t.sideText
                        }
                        Text {
                            x: 32; width: parent.width - x - countText.width - 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: item.modelData.label || ""
                            elide: Text.ElideRight
                            color: item.on ? side.t.selText : side.t.sideText
                            font.family: side.t.font; font.pixelSize: Theme.fs(13)
                        }
                        Text {
                            id: countText
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            text: (item.modelData.count || 0) > 0 ? String(item.modelData.count > 999 ? "999+" : item.modelData.count) : ""
                            color: item.on ? side.t.selText : side.t.sideText
                            font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: mouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: side.host.run("box:" + item.index)
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom }

    Column {
        id: footer
        x: 8
        width: parent.width - 16
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        spacing: 2
        Rectangle {
            width: parent.width; height: 30
            radius: side.t.appRadius > 0 ? 7 : 0
            color: addMouse.containsMouse ? side.t.sideHover : "transparent"
            Text {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                text: "+ " + qsTr("Add account")
                color: side.t.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(12)
            }
            readonly property string command: "addAccount"
            MouseArea { id: addMouse; anchors.fill: parent; hoverEnabled: true; onClicked: side.host.run(parent.command) }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Add account")
        }
        Text {
            x: 8; width: parent.width - 16
            visible: text !== ""
            text: Mail.demo ? qsTr("Demo: messages come from files, nothing is sent.") : Mail.status
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: side.t.sideMuted
            font.family: side.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
