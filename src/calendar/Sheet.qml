import QtQuick
import Zirah.Ui
import Zirah.Calendar

// A sheet over the window: the page dims and a card holds the content.
// Escape or a click outside closes it (unless `modal`).
Item {
    id: sheet
    property real cardWidth: 640
    property real cardHeight: content.implicitHeight + 36
    property bool modal: false
    default property alias content: content.data
    property alias card: card
    signal dismissed()
    visible: false
    function open() { visible = true; forceActiveFocus() }
    function close() { visible = false; dismissed() }
    Keys.onEscapePressed: close()
    focus: visible

    Rectangle {
        anchors.fill: parent
        color: Look.dim
        radius: Theme.t.appRadius
        MouseArea { anchors.fill: parent; onClicked: if (!sheet.modal) sheet.close(); onWheel: (w) => w.accepted = true }
    }
    Rectangle {
        id: card
        width: Math.min(sheet.cardWidth, sheet.width - 40)
        height: Math.min(sheet.cardHeight, sheet.height - 70)
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(48, (sheet.height - height) / 2 - 10)
        radius: Look.square ? 0 : 14
        color: Look.sheetBg
        border.width: 1
        border.color: Look.sheetBorder
        MouseArea { anchors.fill: parent }
        // A soft shadow (a hard one in the classic themes and Mono)
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.topMargin: Look.mono || Look.classic ? 5 : 14; anchors.leftMargin: Look.mono || Look.classic ? 5 : -6
            anchors.rightMargin: Look.mono || Look.classic ? -5 : -6; anchors.bottomMargin: Look.mono || Look.classic ? -5 : -22
            radius: parent.radius + 6
            color: Look.mono ? "#000000" : (Look.classic ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(0, 0, 0, Look.dark ? 0.35 : 0.13))
            opacity: Look.mono || Look.classic ? 1 : 0.9
        }
        Item {
            id: content
            x: 22; y: 18
            width: parent.width - 44
            height: parent.height - 36
            implicitHeight: childrenRect.height
        }
    }
}
