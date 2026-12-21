import QtQuick
import Zirah.Ui
import Zirah.Passwords
import "Icons.js" as Icons

// Nothing shows until the login password is typed again, in the keyring's
// own prompt (Passwords never sees it).
Item {
    id: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool missing: Passwords.ready && !Passwords.available
    signal command(string id)          // unlock (Main.qml's run)

    Column {
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        spacing: 12
        // The lock, on a soft halo
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 124; height: 124
            Rectangle {
                anchors.fill: parent
                radius: view.c.square ? 0 : width / 2
                color: view.c.mono ? "transparent" : Qt.rgba(Qt.color(view.c.accent).r, Qt.color(view.c.accent).g, Qt.color(view.c.accent).b, view.t.dark ? 0.16 : 0.10)
                border.width: view.c.mono ? 1 : 0; border.color: view.t.cText
            }
            Rectangle {
                anchors.centerIn: parent
                width: 76; height: 76
                radius: view.c.square ? 0 : width / 2
                color: view.c.mono ? Theme.t.cBg : view.c.accent
                border.width: view.c.mono ? 2 : 0; border.color: Theme.t.cText
                PathIcon {
                    anchors.centerIn: parent
                    size: 36; lineWidth: 1.8
                    path: Icons.lock
                    color: view.c.mono ? Theme.t.cText : "#FFFFFF"
                }
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: view.missing ? qsTr("The keyring isn’t running") : qsTr("Passwords is locked")
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: view.missing
                  ? qsTr("Passwords keeps everything in your login keyring, which didn’t start. Log out and back in; if it keeps happening, the keyring may not be installed.")
                  : Passwords.asking ? qsTr("Type your login password in the box the keyring shows. Passwords never sees it.")
                  : qsTr("Type your login password to see your passwords. After 5 minutes without it, Passwords locks again.")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(13)
            lineHeight: 1.25
        }
        Item { width: 1; height: 6 }
        PushButton {
            visible: !view.missing
            anchors.horizontalCenter: parent.horizontalCenter
            implicitHeight: 34
            padding: 20
            primary: true
            enabled: !Passwords.asking && Passwords.ready
            text: Passwords.asking ? qsTr("Waiting for your password…") : qsTr("Unlock…")
            property string command: "unlock"
            onClicked: view.command(command)
        }
        PushButton {
            visible: view.missing
            anchors.horizontalCenter: parent.horizontalCenter
            implicitHeight: 34
            padding: 20
            text: qsTr("Try again")
            onClicked: Passwords.refresh()
        }
    }
}
