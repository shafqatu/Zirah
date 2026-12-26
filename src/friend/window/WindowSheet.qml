import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Which window the friend sees: the open ones, with a small picture of each.
// Only that window is sent then, wherever it is on the screen.
FocusScope {
    id: sheet
    property int at: -1                 // where the keyboard is
    signal picked(int number, string title)
    visible: false
    z: 50
    function open() { Asked.lookForWindows(); at = Asked.windows.length ? 0 : -1; visible = true; grid.forceActiveFocus() }
    function close() { visible = false; sheet.parent.forceActiveFocus() }
    function take(i) { const w = Asked.windows[i]; if (w) { sheet.picked(w.id, w.title); close() } }
    Keys.onEscapePressed: sheet.close()
    Keys.onReturnPressed: take(at)
    Keys.onEnterPressed: take(at)
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.3); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: (e) => e.accepted = true }
    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(720, parent.width - 40)
        height: Math.min(parent.height - 40, head.implicitHeight + foot.height + 60 + (Asked.windows.length ? Math.min(3, Math.ceil(Asked.windows.length / grid.columns)) * grid.cellHeight : 90))
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Which window?")
        TwoLines {
            id: head
            x: 20; y: 18; width: parent.width - 40
            heading: true; spacing: 3
            title: qsTr("Which window?"); titleSize: 16; titleWeight: Font.Bold
            text: qsTr("%1 sees only this one. Everything else stays with you.").arg(Asked.friendName); textSize: 13
        }
        Text {
            visible: Asked.windows.length === 0
            anchors.centerIn: parent
            width: parent.width - 80
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: qsTr("No window is open. Open the one you need help with, then look again.")
            color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
        }
        GridView {
            id: grid
            anchors { left: parent.left; leftMargin: 14; right: parent.right; rightMargin: 14; top: head.bottom; topMargin: 12; bottom: foot.top; bottomMargin: 10 }
            readonly property int columns: Math.max(1, Math.floor(width / 215))
            cellWidth: Math.floor(width / columns); cellHeight: 172 + Math.round((Theme.textScale - 1) * 40)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height + 1
            focus: true
            activeFocusOnTab: true
            keyNavigationEnabled: false
            model: Asked.windows.length
            currentIndex: sheet.at
            Keys.onLeftPressed: if (sheet.at > 0) sheet.at--
            Keys.onRightPressed: if (sheet.at < count - 1) sheet.at++
            Keys.onUpPressed: if (sheet.at >= columns) sheet.at -= columns
            Keys.onDownPressed: if (sheet.at + columns < count) sheet.at += columns
            Keys.onSpacePressed: sheet.take(sheet.at)
            delegate: Item {
                id: cell
                required property int index
                readonly property var w: Asked.windows[index] ?? ({ id: -1, title: "", app: "", icon: "", thumb: "" })
                width: grid.cellWidth; height: grid.cellHeight
                Accessible.role: Accessible.ListItem
                Accessible.name: w.title + ", " + w.app
                Accessible.selected: index === sheet.at
                Rectangle {
                    anchors.fill: parent; anchors.margins: 6
                    radius: FriendLook.cardR
                    color: FriendLook.card
                    readonly property bool here: cell.index === sheet.at && grid.activeFocus
                    border.width: here ? 2 : 1
                    border.color: here ? FriendLook.accent : over.containsMouse ? FriendLook.samFill : FriendLook.ringOff
                    Rectangle {
                        id: shot
                        x: 8; y: 8; width: parent.width - 16; height: parent.height - 62 - Math.round((Theme.textScale - 1) * 40)
                        radius: Math.max(0, FriendLook.cardR - 4)
                        color: FriendLook.hue(FriendLook.teal).soft
                        clip: true
                        Image { id: thumb; anchors.fill: parent; anchors.margins: 2; visible: status === Image.Ready; source: cell.w.thumb || ""; asynchronous: true; cache: false; fillMode: Image.PreserveAspectFit; sourceSize: Qt.size(400, 260); property bool upright: true }
                        Image { visible: !thumb.visible; anchors.centerIn: parent; width: 48; height: 48; source: cell.w.icon ? "image://themeicon/" + cell.w.icon : ""; sourceSize: Qt.size(96, 96) }
                    }
                    Image { id: small; x: 10; anchors.verticalCenter: names.verticalCenter; width: 24; height: 24; source: cell.w.icon ? "image://themeicon/" + cell.w.icon : ""; sourceSize: Qt.size(48, 48) }
                    TwoLines { id: names; x: 43; width: parent.width - x - 10; y: shot.y + shot.height + (parent.height - shot.y - shot.height - height) / 2; one: true; title: cell.w.title || cell.w.app; titleSize: 13; text: cell.w.app; textSize: 12 }
                }
                MouseArea { id: over; anchors.fill: parent; anchors.margins: 6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.take(cell.index) }
            }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => grid.contentY = Math.max(0, Math.min(Math.max(0, grid.contentHeight - grid.height), grid.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
        }
        ScrollBar { flickable: grid; visible: grid.interactive; anchors { right: parent.right; rightMargin: 4; top: grid.top; bottom: grid.bottom } }
        Item {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 20; rightMargin: 20; bottomMargin: 16 }
            height: 32
            PushButton { height: 32; text: qsTr("Look again"); onClicked: Asked.lookForWindows() }
            PushButton {
                id: cancelButton
                height: 32; anchors.right: parent.right; text: qsTr("Cancel"); onClicked: sheet.close()
                HoverHandler { id: cancelHover }
                HoverTip { target: cancelButton; hovered: cancelHover.hovered; text: cancelButton.text + " (Esc)" }
            }
        }
    }
    Connections {
        target: Asked
        function onChanged() { if (sheet.visible && (sheet.at < 0 || sheet.at >= Asked.windows.length)) sheet.at = Asked.windows.length ? 0 : -1 }
    }
}
