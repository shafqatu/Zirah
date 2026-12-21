import QtQuick
import Zirah.Ui

// On the way (looking), and at the door: they choose how much may be seen.
WaitBody {
    id: page
    readonly property bool there: Give.page === "door"
    move: there ? "waiting" : "thinking"
    people: true
    sign: there ? FriendLook.icons.lock : ""
    title: there ? (Give.name ? qsTr("%1 decides").arg(Give.name) : qsTr("Your friend decides")) : qsTr("On the way to your friend…")
    text: there ? (Give.name ? qsTr("You’re at the door. %1 is choosing how much you may see.").arg(Give.name) : qsTr("You’re at the door. They’re choosing how much you may see."))
                : qsTr("First on this network, then at the meeting point. It takes a few seconds.")
    note: there ? qsTr("Stay on the phone, so they know it’s you.") : qsTr("Your friend decides what you may see.")
    buttons: PushButton { text: qsTr("Cancel"); onClicked: Give.close() }
}
