import QtQuick
import Zirah.Ui
import Zirah.Nearby

// The other device asks for its code (LocalSend's PIN): the person reads it
// on that device and types it here.
Sheet {
    id: sheet
    property var job: null
    title: job ? qsTr("%1 asks for its code").arg(job.alias) : ""
    sheetWidth: 480
    function reset() { field.text = ""; field.input.forceActiveFocus() }
    Text {
        width: parent.width; wrapMode: Text.Wrap
        text: sheet.job && sheet.job.error ? sheet.job.error : qsTr("It shows the code in its LocalSend settings (Receive › PIN). Type it to send.")
        color: sheet.job && sheet.job.error ? win.tone("bad") : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Field { id: field; width: parent.width; mono: true; placeholder: qsTr("The code"); onAccepted: go.clicked() }
    Row {
        anchors.right: parent.right
        spacing: 8
        FButton { text: qsTr("Don’t send"); onClicked: { if (sheet.job) Nearby.cancel(sheet.job.id); sheet.dismissed() } }
        FButton { id: go; text: qsTr("Send"); primary: true; enabled: field.text.trim() !== ""
                  onClicked: { if (sheet.job) Nearby.giveCode(sheet.job.id, field.text.trim()); sheet.dismissed() } }
    }
}
