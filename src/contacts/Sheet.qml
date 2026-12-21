import QtQuick
import Zirah.Ui
import Zirah.Contacts

// A sheet over the window (Import, Export, Duplicates): the window dims and a
// card floats in the middle, as on the boards.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 70
    property real cardWidth: 720
    property real cardHeight: 520
    default property alias content: inner.data
    signal closed()
    function show() { visible = true; card.forceActiveFocus() }
    function close() { if (visible) { visible = false; closed() } }

    Rectangle { anchors.fill: parent; color: Look.dim; radius: Theme.t.appRadius }
    // Mono: no dimming, a pattern of dots instead would be noise; a plain wash keeps the card readable
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: sheet.close() }
    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(sheet.cardWidth, sheet.width - 40)
        height: Math.min(sheet.cardHeight, sheet.height - 40)
        focus: true
        Keys.onEscapePressed: sheet.close()
        Accessible.role: Accessible.Dialog
        MouseArea { anchors.fill: parent }   // clicks inside stay inside
        Item { id: inner; anchors.fill: parent; anchors.margins: 18 }
    }
}
