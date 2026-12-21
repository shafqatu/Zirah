import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A page on the window's panel: its parts in a column that takes the room
// there is (and scrolls on a small screen), then what's said at the foot and
// the buttons.
FocusScope {
    id: page
    default property alias content: column.data
    property alias spacing: column.spacing
    property string note: ""
    property bool noteBad: false
    property alias noteItems: beside.data
    property alias buttons: buttonRow.data
    property int leastHeight: 0
    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top }
        contentWidth: width
        contentHeight: column.height + 18
        interactive: contentHeight > height + 1
        boundsBehavior: Flickable.StopAtBounds
        clip: interactive
        ColumnLayout {
            id: column
            x: 22; y: 18
            width: flick.width - 44
            height: Math.max(page.leastHeight, implicitHeight, flick.height - 18)
            spacing: 14
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            enabled: flick.interactive
            onWheel: (e) => flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
        }
    }
    ScrollBar { flickable: flick; visible: flick.interactive; anchors { right: parent.right; rightMargin: 3; top: flick.top; topMargin: 6; bottom: flick.bottom } }
    Item {
        id: foot
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 22; rightMargin: 22 }
        height: Math.max(buttonRow.height, words.implicitHeight, beside.height) + 30
        Row { id: beside; anchors { left: parent.left; verticalCenter: buttonRow.verticalCenter } spacing: 5 }
        Line {
            id: words
            visible: text !== ""
            anchors { left: beside.right; leftMargin: beside.width > 0 ? 12 : 0; right: buttonRow.left; rightMargin: 16; verticalCenter: buttonRow.verticalCenter }
            text: page.note; size: 12; soft: !page.noteBad
            color: page.noteBad ? VirusLook.badInk : Theme.c.muted
        }
        Row { id: buttonRow; anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 16 } spacing: 8 }
    }
}
