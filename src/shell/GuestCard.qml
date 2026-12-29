import QtQuick
import Zirah.Ui

// Trying Zirah from the install stick (the guest, DesktopIcons.qml): a card
// on the desktop saying so. No account and no password; nothing on this
// computer changes, and what's made here is gone when the computer turns
// off. Hide puts it away; Check this computer… opens Zirah Doctor's "Will
// Zirah work on this computer?"; Install Zirah… opens the installer (it
// brings the language, keyboard, time zone and Wi-Fi along).
Rectangle {
    id: card
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    property string medium: ""   // "disc": started from a DVD (DesktopModel.medium)
    signal hide()
    signal install()
    signal check()

    width: 470
    height: body.implicitHeight + 36
    radius: t.popRadius
    color: t.popSolid
    border.width: t.bevel || mono ? 2 : 1
    border.color: t.popBorder
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text
    // Mono: a hard black shadow, as Mono's pop-ups have
    Rectangle {
        visible: card.mono
        z: -1
        x: 5; y: 5
        width: parent.width; height: parent.height
        radius: parent.radius
        color: "#000000"
    }

    Column {
        id: body
        x: 20; y: 18
        width: parent.width - 40
        spacing: 12
        Row {
            spacing: 12
            Mark {
                anchors.verticalCenter: parent.verticalCenter
                size: 40
                metal: !card.mono
                ink: card.t.text
                accent: card.t.text
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    id: title
                    text: card.medium === "disc" ? qsTr("You’re trying Zirah from the DVD") : qsTr("You’re trying Zirah from the USB stick")
                    color: card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    text: qsTr("As a guest: no account, no password.")
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            lineHeight: 1.25
            text: qsTr("Nothing on this computer changes. What you make here lives in memory and is gone when you turn off, so save anything you want onto a stick or a cloud drive.")
            color: card.t.muted
            font.family: card.t.font; font.pixelSize: Theme.fs(13.5)
        }
        Row {
            anchors.right: parent.right
            spacing: 10
            FButton { text: qsTr("Hide"); onClicked: card.hide() }
            // Zirah Doctor's "Will Zirah work on this computer?" (board PcCheck, door B)
            FButton { text: qsTr("Check this computer…"); onClicked: card.check() }
            FButton { text: qsTr("Install Zirah…"); primary: true; onClicked: card.install() }
        }
    }
}
