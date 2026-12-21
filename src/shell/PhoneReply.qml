import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The reply box for a phone's card (PhoneCard.qml's Reply…): a surface of its
// own that takes the keyboard only while it's open, which is only after a
// click on Reply. Enter sends, Esc closes. Over the cards, top right.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 440
    height: 168
    readonly property var t: Theme.t
    readonly property bool open: PhoneLink.replying !== ""
    readonly property var item: PhoneLink.replyCard

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-phone-reply", Shell.barHeight + 8, 8, 0, 0)
        update()
        presence.ready = true
    }
    // Made when Reply is first clicked (MainParts.qml), on the screen while open
    Presence { id: presence; window: win; shown: win.open }
    function update() {
        if (open) Layer.setInputRect(win, 0, 0, width, height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        Layer.setKeyboard(win, open ? Layer.KeyboardExclusive : Layer.KeyboardNone)
        if (open) { field.text = ""; Qt.callLater(() => field.input.forceActiveFocus()) }
        repaint.kick()
    }
    onOpenChanged: update()
    Repainter { id: repaint }

    Rectangle {
        visible: win.open
        anchors.fill: parent; anchors.margins: 4
        radius: win.t.popRadius
        color: win.t.popSolid
        border.width: 1; border.color: win.t.popBorder
        Column {
            x: 14; y: 12; width: parent.width - 28; spacing: 8
            Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText
                   text: qsTr("Reply to %1").arg(win.item.fromName || win.item.from || win.item.title || win.item.app || "")
                   color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: win.item.text || ""
                   color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5) }
            Field {
                id: field
                width: parent.width
                placeholder: qsTr("Your reply")
                onAccepted: PhoneLink.sendReply(text)
                Keys.onEscapePressed: PhoneLink.cancelReply()
            }
            Row {
                anchors.right: parent.right; spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: PhoneLink.cancelReply() }
                PushButton { primary: true; text: qsTr("Send"); enabled: field.text.trim() !== ""; onClicked: PhoneLink.sendReply(field.text) }
            }
        }
    }
}
