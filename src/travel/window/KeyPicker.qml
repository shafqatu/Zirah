import QtQuick
import Zirah.Ui

// Every password that stays home, to bring one more.
FocusScope {
    id: sheet
    property var plan: null
    signal picked(string id)
    visible: false
    z: 50
    function open() { search.text = ""; visible = true; search.input.forceActiveFocus() }
    readonly property var list: {
        if (!visible) return []
        const w = search.text.trim().toLowerCase()
        return Travel.passwords.filter((p) => !plan.come[p.id] && (!w || ((p.title || "") + " " + (p.site || "") + " " + (p.username || "")).toLowerCase().indexOf(w) >= 0))
    }
    Keys.onEscapePressed: visible = false
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; onClicked: sheet.visible = false }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: 460; height: Math.min(sheet.height - 60, 520)
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Bring another password")
        MouseArea { anchors.fill: parent }
        Line { id: title; x: 20; y: 18; text: qsTr("Bring another password"); size: 15; strong: true; color: Theme.t.text }
        Field { id: search; x: 20; width: parent.width - 40; height: 34; anchors.top: title.bottom; anchors.topMargin: 12; name: qsTr("Search"); placeholder: qsTr("Search your passwords") }
        ListView {
            id: view
            anchors { left: parent.left; right: parent.right; top: search.bottom; bottom: done.top; leftMargin: 20; rightMargin: 20; topMargin: 12; bottomMargin: 12 }
            model: sheet.list; spacing: 6; clip: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: KeyCard { required property var modelData; width: view.width; height: 52; what: modelData; here: false; onSent: sheet.picked(modelData.id) }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => view.contentY = Math.max(0, Math.min(Math.max(0, view.contentHeight - view.height), view.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
            ScrollBar { flickable: view; anchors.right: parent.right; height: view.height }
        }
        Line { visible: sheet.list.length === 0; anchors.centerIn: view; text: qsTr("Nothing by that name."); soft: true }
        PushButton { id: done; anchors { right: parent.right; bottom: parent.bottom; margins: 18 } height: 32; primary: true; text: qsTr("Done"); onClicked: sheet.visible = false }
    }
}
