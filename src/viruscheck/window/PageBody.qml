import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A page on the window's panel: its parts in a column, the note and the
// buttons at the foot. What can grow takes the room there is (pictures,
// lists); on a small screen, or with larger text, the page scrolls instead.
FocusScope {
    id: page
    default property alias content: column.data
    property alias spacing: column.spacing
    property string note: ""
    property bool noteBad: false
    property alias buttons: buttonRow.data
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
            x: 24; y: 18
            width: flick.width - 48
            height: Math.max(implicitHeight, flick.height - 18)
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
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 24; rightMargin: 24 }
        height: Math.max(buttonRow.height, words.implicitHeight) + 33
        Text {
            id: words
            anchors { left: parent.left; right: buttonRow.left; rightMargin: 16; verticalCenter: buttonRow.verticalCenter }
            text: page.note; textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: page.noteBad ? VirusLook.badInk : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Row { id: buttonRow; anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 18 } spacing: 8 }
    }
}
