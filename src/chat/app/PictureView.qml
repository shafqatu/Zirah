import QtQuick
import Zirah.Ui
import Zirah.Chat

// A picture from a chat, as big as the window lets it be, with saving and
// opening it in Zirah Pictures (a copy in Downloads).
Item {
    id: view
    visible: false
    anchors.fill: parent
    z: 85
    property var msg: null
    signal said(string text)
    function open(m) { msg = m; visible = true; forceActiveFocus() }
    function close() { visible = false; msg = null }
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? "#FFFFFF" : Qt.rgba(0, 0, 0, 0.82); MouseArea { anchors.fill: parent; onClicked: view.close() } }
    Item {
        id: area
        anchors.fill: parent; anchors.margins: 60; anchors.bottomMargin: 80
        // Shown as large as fits, but a small picture no larger than it is
        // (the core gives its size): blown up, it only turns blurry
        Image {
            readonly property int natW: view.msg ? (view.msg.dimensionsWidth || 0) : 0
            readonly property int natH: view.msg ? (view.msg.dimensionsHeight || 0) : 0
            anchors.centerIn: parent
            width: natW > 0 ? Math.min(area.width, natW) : area.width
            height: natH > 0 ? Math.min(area.height, natH) : area.height
            source: view.msg && view.msg.file ? Chat.fileUrl(view.msg.file) : ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: natW > 0 ? Math.min(2400, natW) : 2400
            Accessible.role: Accessible.Graphic
            Accessible.name: view.msg ? (view.msg.text || view.msg.fileName || "") : ""
        }
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 24
        spacing: 8
        IconBtn { icon: "save"; text: qsTr("Save in Downloads"); onClicked: { const p = Chat.saveCopy(view.msg.file, view.msg.fileName); view.said(p === "" ? Chat.lastError() : qsTr("Saved as %1 in Downloads.").arg(p.split("/").pop())) } }
        IconBtn { icon: "open"; text: qsTr("Open in Pictures"); onClicked: { if (Chat.openFile(view.msg.file, view.msg.fileName) === "") view.said(Chat.lastError()); view.close() } }
        IconBtn { icon: "cross"; text: qsTr("Close"); onClicked: view.close() }
    }
}
