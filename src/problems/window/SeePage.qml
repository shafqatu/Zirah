import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// A report kept on this computer (Control Panel › Privacy › See it): what
// went, word for word, and what became of it.
PageBody {
    id: page
    readonly property var r: Problems.seen
    readonly property bool sent: r.state === "sent"
    readonly property bool waiting: r.state === "waiting"
    // A check sent for the public list: its key here removes its row there too
    readonly property bool listed: r.kind === "check" && r.listed === true
    note: Problems.result.error || (page.listed && page.sent
        ? qsTr("If it went on the public list at zirah.org, it stays there until you remove it here, even after the report itself is deleted.") : "")
    buttons: [
        PushButton {
            visible: page.sent || page.waiting
            text: page.sent ? (page.listed ? qsTr("Remove from the list") : qsTr("Ask to delete")) : qsTr("Don’t send")
            enabled: !Problems.busy
            onClicked: Problems.askDelete(page.r.id)
        },
        PushButton { text: qsTr("Done"); primary: true; onClicked: Problems.close() }
    ]

    Hero {
        Layout.fillWidth: true
        appId: page.r.appId || ""
        title: page.r.title || ""
        sub: page.r.state === "deleted" ? (page.listed ? qsTr("Deleted, and off the public list. It’s gone from Zirah’s report server and from this computer.")
                                                       : qsTr("Deleted. It’s gone from Zirah’s report server and from this computer."))
           : page.waiting ? qsTr("Not sent yet · %1").arg(page.r.made)
           : page.r.state === "refused" ? qsTr("Zirah’s report server didn’t take it.")
           : (page.r.sentBy === "itself" ? qsTr("%1 · %2 · sent by itself") : qsTr("%1 · %2 · you sent it")).arg(page.r.number).arg(page.r.made)
        more: !page.sent ? ""
            : page.r.status === "fixed" ? (page.r.fixedIn ? qsTr("Fixed in %1.").arg(page.r.fixedIn) : qsTr("Fixed."))
            : page.r.status === "read" ? qsTr("Read by Zirah’s makers.")
            : page.r.status === "gone" && page.listed ? qsTr("The report was deleted on the server after 90 days; a row on the public list stays until you remove it.")
            : page.r.status === "gone" ? qsTr("Deleted on the server after 90 days.")
            : qsTr("Not read yet.")
        move: "reads"
        moveText: qsTr("The professor reads the report.")
    }

    PlainCard {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 300
        Text { x: 14; y: 12; text: qsTr("Exactly what was sent"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Paper { x: 14; y: 42; width: parent.width - 28; height: parent.height - y - 14; text: page.r.text || "" }
    }
}
