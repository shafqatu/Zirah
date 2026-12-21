import QtQuick
import Zirah.Ui

// Written down? Nobody can find this password out again, so it's typed once
// from the paper before anything is sealed with it.
FocusScope {
    id: sheet
    property var plan: null
    signal ready()
    visible: false
    z: 60
    readonly property bool same: typed.text.trim().toLowerCase().replace(/\s+/g, "-") === (plan ? plan.password.trim().toLowerCase().replace(/\s+/g, "-") : "")
    function open() { typed.text = ""; visible = true; typed.input.forceActiveFocus() }
    function go() { if (!same) return; visible = false; sheet.ready() }
    Keys.onEscapePressed: visible = false
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.32); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: 440; height: col.implicitHeight + 40
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Is it on paper?")
        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40
            spacing: 12
            Line { width: parent.width; text: qsTr("Is it on paper?"); size: 16; strong: true; color: Theme.t.text }
            Line { width: parent.width; text: qsTr("Type the trip password once from what you wrote down. Without it, nobody can open what’s at home: not you, and not Zirah."); color: Theme.t.muted }
            Field { id: typed; width: parent.width; height: 36; mono: true; warn: text !== "" && !sheet.same && text.length >= (sheet.plan ? sheet.plan.password.length : 0); name: qsTr("Trip password"); placeholder: qsTr("From the paper"); input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase; onAccepted: sheet.go() }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { height: 32; text: qsTr("Back"); onClicked: sheet.visible = false }
                PushButton { height: 32; primary: true; icon: VirusLook.icons.lock; enabled: sheet.same; text: qsTr("Seal and take it off"); onClicked: sheet.go() }
            }
        }
    }
}
