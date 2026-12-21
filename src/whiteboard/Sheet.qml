import QtQuick
import Zirah.Ui

// A sheet over the board (New board, Export, pictures): the board dims and a
// card with a title sits on it. Esc or a click on the dimmed board closes it.
Item {
    id: sheet
    property string title: ""
    property string subtitle: ""
    property real cardWidth: 620
    property real cardTop: 22
    property bool showTitle: true
    default property alias content: body.data
    readonly property alias card: card
    signal closed()
    visible: false
    z: 50

    function open() { visible = true; forceActiveFocus() }
    function close() { if (visible) { visible = false; closed() } }
    Keys.onEscapePressed: close()

    Rectangle {
        anchors.fill: parent
        color: Tokens.mono ? "transparent" : (Tokens.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32))
        // The one-bit theme dims with a dither
        Image {
            visible: Tokens.mono
            anchors.fill: parent
            fillMode: Image.Tile
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mNgYGCIYiAWYFcJAB6AALUEJHcJAAAAAElFTkSuQmCC"
        }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close(); onWheel: (w) => w.accepted = true }
    }
    Popover {
        id: card
        width: Math.min(sheet.cardWidth, sheet.width - 32)
        x: Math.round((sheet.width - width) / 2)
        y: sheet.cardTop
        padding: 18
        spacing: 12
        Item {
            visible: sheet.showTitle
            width: parent.width; height: 22
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: sheet.title
                color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Text {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: sheet.subtitle
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Column {
            id: body
            width: parent.width
            spacing: 12
        }
    }
}
