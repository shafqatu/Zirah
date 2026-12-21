import QtQuick
import Zirah.Ui

// A modal card over the window (Finalize, Combine, signatures, password):
// the page dims, the card sits near the top like the design's sheet.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 104
    property string title: ""
    property real cardWidth: 420
    property bool closable: true
    default property alias content: body.data
    signal closed()
    readonly property var t: Theme.t
    readonly property alias card: card

    function open() { visible = true; card.forceActiveFocus() }
    function close() { if (visible) { visible = false; closed() } }

    Rectangle { anchors.fill: parent; color: sheet.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: if (sheet.closable) sheet.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(16, Math.min(60, (parent.height - height) / 2))
        width: Math.min(sheet.cardWidth, sheet.width - 32)
        height: Math.min(body.implicitHeight + 64, sheet.height - 32)
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: sheet.title
        Keys.onEscapePressed: if (sheet.closable) sheet.close()
        MouseArea { anchors.fill: parent }   // clicks inside stay inside

        Text {
            id: heading
            x: 20; y: 18
            width: parent.width - 40
            text: sheet.title
            elide: Text.ElideRight
            color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
        }
        Column {
            id: body
            x: 20
            anchors.top: heading.bottom; anchors.topMargin: 12
            width: parent.width - 40
            spacing: 10
        }
    }
}
