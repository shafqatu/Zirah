import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A page on the window's panel: its parts in a column, the note and the
// buttons at the foot. What can grow takes the room there is (the pictures);
// on a small screen, or with larger text, the page scrolls instead.
FocusScope {
    id: page
    default property alias content: column.data
    property alias spacing: column.spacing
    property string note: ""
    property string link: ""            // a quiet link after the note
    property alias extra: extras.data   // … or something else there
    property alias buttons: buttonRow.data
    property bool footless: false
    signal linkClicked()
    signal enterPressed()               // Enter, with no button of its own in hand
    readonly property real room: flick.height - 18      // what the column has before it scrolls
    Keys.onReturnPressed: page.enterPressed()
    Keys.onEnterPressed: page.enterPressed()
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
        height: page.footless ? 18 : Math.max(buttonRow.height, words.implicitHeight) + 33
        visible: !page.footless
        Flow {
            id: words
            anchors { left: parent.left; right: buttonRow.left; rightMargin: 16; verticalCenter: buttonRow.verticalCenter }
            spacing: 14
            Text {
                visible: text !== ""
                width: Math.min(implicitWidth, words.width)
                text: page.note; textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            LinkText { visible: page.link !== ""; text: page.link; font.pixelSize: Theme.fs(12); width: Math.min(implicitWidth, words.width); elide: Text.ElideRight; onClicked: page.linkClicked() }
            Row { id: extras; visible: children.length > 0; spacing: 6 }
        }
        Row { id: buttonRow; anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 18 } spacing: 8 }
    }
}
