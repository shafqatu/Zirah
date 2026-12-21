import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A page on the window's panel: its parts in a column, the note and the buttons
// at the foot (when it has any). What can grow takes the room there is; on a
// small screen, or with larger text, the page scrolls instead.
FocusScope {
    id: page
    default property alias content: column.data
    property alias spacing: column.spacing
    property real edge: 18
    property string note: ""
    property alias link: noteLink.text
    signal linkClicked()
    property alias link2: moreLink.text
    signal link2Clicked()
    property alias buttons: buttonRow.data
    readonly property bool footed: note !== "" || link !== "" || buttonRow.visibleChildren.length > 0
    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top }
        contentWidth: width
        contentHeight: column.height + 2 * column.y
        interactive: contentHeight > height + 1
        boundsBehavior: Flickable.StopAtBounds
        clip: interactive
        ColumnLayout {
            id: column
            x: page.edge; y: 14
            width: flick.width - 2 * page.edge
            height: Math.max(implicitHeight, flick.height - 2 * y)
            spacing: 10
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
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: page.edge; rightMargin: page.edge }
        height: page.footed ? Math.max(buttonRow.height, words.implicitHeight) + 16 : 0
        Text {
            id: words
            anchors { left: noteLink.text !== "" ? noteLink.right : parent.left; leftMargin: noteLink.text !== "" ? 16 : 0; right: buttonRow.left; rightMargin: 16; verticalCenter: buttonRow.verticalCenter }
            text: page.note; textFormat: Text.PlainText; wrapMode: Text.Wrap
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        LinkText { id: moreLink; visible: text !== ""; anchors { left: noteLink.right; leftMargin: 18; verticalCenter: buttonRow.verticalCenter } onClicked: page.link2Clicked() }
        LinkText { id: noteLink; anchors { left: parent.left; verticalCenter: buttonRow.verticalCenter } onClicked: page.linkClicked() }
        Row { id: buttonRow; anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 14 } spacing: 8 }
    }
}
