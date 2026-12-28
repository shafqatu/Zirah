import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// While the report is put together; when the crash can't be found any more (or a
// check of this computer can't be read); and when reports are off on this
// computer (no receiver set).
PageBody {
    id: page
    readonly property string kind: Problems.page
    buttons: [ PushButton { visible: page.kind !== "loading"; text: qsTr("Close"); primary: true; onClicked: Problems.close() } ]

    Item { Layout.fillHeight: true }
    Professor {
        Layout.alignment: Qt.AlignHCenter
        width: 150; height: 150
        move: page.kind === "loading" ? "waiting" : page.kind === "gone" ? "surprised" : "calm"
        loop: page.kind === "loading"
        description: page.kind === "loading" ? qsTr("The professor waits, his hourglass in hand.") : ""
    }
    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: page.kind === "loading" ? qsTr("Putting the report together…")
            : page.kind === "gone" && Problems.subject === "log" ? qsTr("This line can’t be found in the log any more.")
            : page.kind === "gone" && Problems.subject === "check" ? qsTr("This check can’t be opened.")
            : page.kind === "gone" ? qsTr("This crash can’t be found any more.")
            : qsTr("Problem reports are off on this computer.")
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
    }
    Text {
        Layout.fillWidth: true
        Layout.maximumWidth: 520
        Layout.alignment: Qt.AlignHCenter
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: page.kind === "loading" ? qsTr("Where it failed, and what it wrote, cleaned of names and addresses.")
            : page.kind === "gone" && Problems.subject === "log" ? qsTr("The log keeps only so much: older lines make way for new ones.")
            : page.kind === "gone" && Problems.subject === "check" ? qsTr("Only a check Zirah Doctor made on this computer can be sent from here. Run the check again in Zirah Doctor.")
            : page.kind === "gone" ? qsTr("Zirah keeps crashes for a few days only, or the space they took was needed. Console still lists what it knows.")
            : qsTr("This Zirah has no report server to send to. Console still keeps what happened, here on this computer.")
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
    }
    Item { Layout.fillHeight: true }
}
