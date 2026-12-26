import QtQuick
import Zirah.Ui

// An archive's password, for this check only: it goes to the walled checker
// and nowhere else.
FocusScope {
    id: sheet
    property string path: ""
    property string name: ""
    property string problem: ""
    visible: false
    z: 50
    function ask(p, n) { path = p; name = n; problem = ""; field.text = ""; visible = true; field.input.forceActiveFocus() }
    function go() { if (field.text !== "" && !Check.busy) { problem = ""; Check.unlock(path, field.text) } }
    function close() { visible = false; field.text = "" }
    Connections {
        target: Check
        function onUnlocked(path, word) {
            if (path !== sheet.path || !sheet.visible) return
            if (word === "password") { sheet.problem = qsTr("That isn’t its password."); field.input.selectAll(); field.input.forceActiveFocus() }
            else sheet.close()
        }
    }
    Keys.onEscapePressed: sheet.close()
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: 420
        height: col.implicitHeight + 40
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Unlock %1").arg(sheet.name)
        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40
            spacing: 10
            Text { width: parent.width; text: qsTr("Unlock %1").arg(sheet.name); textFormat: Text.PlainText; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 2; elide: Text.ElideRight; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Text { width: parent.width; text: qsTr("Its password is used for this check only, and isn’t kept."); wrapMode: Text.Wrap; color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
            Field { id: field; width: parent.width; height: 34; name: qsTr("Password"); placeholder: qsTr("Password"); input.echoMode: TextInput.Password; input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText; onAccepted: sheet.go() }
            Text { visible: text !== ""; width: parent.width; text: sheet.problem; wrapMode: Text.Wrap; color: VirusLook.badInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Item { width: 1; height: 2 }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton {
                    id: cancelButton
                    height: 32; text: qsTr("Cancel"); onClicked: sheet.close()
                    HoverHandler { id: cancelButtonHover }
                    HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
                }
                PushButton { height: 32; primary: true; enabled: field.text !== "" && !Check.busy; text: Check.busy ? qsTr("Checking…") : qsTr("Unlock and check"); onClicked: sheet.go() }
            }
        }
    }
}
