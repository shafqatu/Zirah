import QtQuick
import Zirah.Ui

// A sheet over Control Panel's window for Network's VPN pages (Add a VPN,
// Scan a QR code), like Backup's and Security's dialogs: the frame's layer
// under the menus and confirmations, the page dimmed behind it. Tall
// content scrolls inside the card.
Item {
    id: sheet
    property var host
    property bool open: false
    property real cardWidth: 660
    default property alias content: col.data
    property bool acceptsFiles: false
    signal closing()
    signal filesDropped(var urls)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    function close() { closing(); open = false }

    parent: host && host.picker ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    onOpenChanged: if (open) Qt.callLater(() => card.forceActiveFocus())

    Rectangle { anchors.fill: parent; color: sheet.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(sheet.cardWidth, sheet.width - 40)
        height: Math.min(col.implicitHeight + 44, sheet.height - 40)
        focus: true
        Keys.onEscapePressed: sheet.close()
        Accessible.role: Accessible.Dialog
        Flickable {
            id: flick
            anchors.fill: parent
            clip: true
            contentWidth: width
            contentHeight: col.implicitHeight + 44
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            Column {
                id: col
                x: 24; y: 22
                width: card.width - 48
                spacing: 14
            }
        }
        DropArea {
            anchors.fill: parent
            enabled: sheet.acceptsFiles
            onDropped: (drop) => { if (drop.hasUrls && drop.urls.length) sheet.filesDropped(drop.urls) }
        }
        ScrollBar {
            visible: flick.interactive
            flickable: flick
            anchors.right: parent.right; anchors.rightMargin: 2
            y: 4; height: parent.height - 8
        }
    }
}
