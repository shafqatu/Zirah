import QtQuick
import Zirah.Ui
import Zirah.Nearby

// A device by its address, for networks where devices can't announce
// themselves (some guest and office Wi-Fi). LocalSend shows its address in
// its settings.
Sheet {
    id: sheet
    title: qsTr("A device by its address")
    sheetWidth: 480
    property string problem: ""
    // The address being tried: the sheet stays until it's found (then closes) or
    // says why not (nothing answering, LocalSend's Encryption off there…)
    property string asked: ""
    readonly property var check: Nearby.status.address || ({})
    readonly property bool trying: asked !== "" && check.host === asked && check.state === "trying"
    onCheckChanged: {
        if (asked === "" || check.host !== asked) return
        if (check.state === "found") { asked = ""; sheet.dismissed() }
        else if (check.state === "failed") { problem = check.why; asked = "" }
    }
    function reset() { field.text = ""; problem = ""; asked = ""; field.input.forceActiveFocus() }
    Text {
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Open LocalSend on the other device: its address is in Settings › Network (such as 192.168.1.20).")
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Field { id: field; width: parent.width; mono: true; placeholder: "192.168.1.20"; warn: sheet.problem !== ""; onAccepted: go.clicked() }
    Text {
        visible: sheet.problem !== "" || sheet.asked !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: sheet.problem !== "" ? sheet.problem : qsTr("Looking for LocalSend at %1…").arg(sheet.asked)
        color: sheet.problem !== "" ? win.tone("bad") : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        FButton {
            id: cancelButton
            text: qsTr("Cancel"); onClicked: sheet.dismissed()
            HoverHandler { id: cancelButtonHover }
            HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
        }
        FButton {
            id: go
            text: qsTr("Add"); primary: true; enabled: field.text.trim() !== "" && sheet.asked === ""
            onClicked: {
                const host = field.text.trim()
                sheet.problem = Nearby.addAddress(host)
                if (sheet.problem === "") sheet.asked = host
            }
        }
    }
}
