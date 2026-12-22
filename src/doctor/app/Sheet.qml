import QtQuick
import Zirah.Ui

// A sheet over the page that waits for an answer (the review sheet: nothing
// goes until you've seen it). Its own words and parts go inside; Escape and
// the buttons close it.
//   Sheet { id: s; title: …; width: 640; Column { … } buttons: [PushButton {…}] }  s.open()
FocusScope {
    id: sheet
    property string title: ""
    property string text: ""
    property real sheetWidth: 640
    property real most: parent ? parent.height - 60 : 600   // the tallest it gets; its middle scrolls
    default property alias content: body.data
    property alias buttons: buttonRow.data
    property alias footer: footLeft.data
    signal closed()
    anchors.fill: parent
    visible: false
    z: 50
    function open() { visible = true; forceActiveFocus(); bodyFlick.contentY = 0 }
    function close() { if (!visible) return; visible = false; closed() }
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: DoctorLook.mono ? DoctorLook.alpha(DoctorLook.paper, 0.6) : Qt.rgba(0, 0, 0, 0.28); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (e) => e.accepted = true }
    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(sheet.sheetWidth, sheet.width - 40)
        height: Math.min(sheet.most, top.height + body.height + bottom.height + 56)
        Accessible.role: Accessible.Dialog
        Accessible.name: sheet.title
        Column {
            id: top
            x: 22; y: 20; width: parent.width - 44
            spacing: 4
            Text {
                width: parent.width
                text: sheet.title
                wrapMode: Text.Wrap
                color: Theme.t.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text {
                visible: text !== ""
                width: parent.width
                text: sheet.text
                wrapMode: Text.Wrap
                color: Theme.t.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
        }
        Flickable {
            id: bodyFlick
            x: 22; y: top.y + top.height + 14
            width: parent.width - 44
            height: parent.height - y - bottom.height - 22
            clip: true
            contentHeight: body.height
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            Column { id: body; width: bodyFlick.width; spacing: 10 }
        }
        ScrollBar { flickable: bodyFlick; anchors.right: bodyFlick.right; anchors.top: bodyFlick.top; anchors.bottom: bodyFlick.bottom }
        Item {
            id: bottom
            x: 22; width: parent.width - 44
            y: parent.height - height - 18
            height: Math.max(buttonRow.height, footLeft.height)
            Row { id: footLeft; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; spacing: 8 }
            Row { id: buttonRow; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8 }
        }
    }
}
