import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "Who's responsible", over the page: what Zirah can't do, who decides, and no
// warranty. The same words open from every page that has the link, and from the
// menu. (Words drawn for a lawyer to check: friend-safety board, step 8.)
FocusScope {
    id: sheet
    visible: false
    z: 55
    function open() { visible = true; body.forceActiveFocus() }
    function close() { visible = false; if (sheet.parent) sheet.parent.forceActiveFocus() }
    signal closed()
    onVisibleChanged: if (!visible) closed()
    Keys.onEscapePressed: sheet.close()
    Keys.onReturnPressed: sheet.close()
    Keys.onEnterPressed: sheet.close()
    readonly property var paras: [
        { d: FriendLook.icons.eye, text: qsTr("Zirah can’t see or check who is on the other side. A name, a voice or a message can be faked.") },
        { d: FriendLook.icons.scale, text: qsTr("You decide whom you let in, what they may see and do, and for how long. You are responsible for that choice. The person who helps is responsible for what they do on your computer.") },
        { d: FriendLook.icons.doc, text: qsTr("Zirah is free software and comes with no warranty, as the GNU General Public License says (version 3, sections 15 and 16). As far as the law allows, the people who make Zirah aren’t liable for loss or harm caused by someone you let in, including money lost to a scam.") },
        { d: FriendLook.icons.shield, text: qsTr("Nothing here takes away rights that the law where you live gives you and that can’t be signed away.") },
        { d: FriendLook.icons.bank, text: qsTr("If you’ve been tricked: ring your bank at once, on the number on your card, and report it to the police.") }
    ]
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.3); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: (e) => e.accepted = true; onClicked: sheet.close() }
    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(760, parent.width - 40)
        height: Math.min(parent.height - 40, head.height + flick.contentHeight + foot.height + 70)
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Who’s responsible")
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // (a click on it doesn't close it)
        RowLayout {
            id: head
            x: 22; y: 20; width: parent.width - 44
            spacing: 14
            IconBox { Layout.preferredWidth: 44; Layout.preferredHeight: 44; size: 44; path: FriendLook.icons.scale; hue: FriendLook.slate }
            TwoLines {
                Layout.fillWidth: true
                heading: true; spacing: 3
                title: qsTr("Who’s responsible"); titleSize: 20; titleWeight: Font.Bold
                text: qsTr("When a friend sees or uses this computer"); textSize: 13
            }
        }
        Flickable {
            id: flick
            anchors { left: parent.left; leftMargin: 22; right: parent.right; rightMargin: 22; top: head.bottom; topMargin: 18; bottom: foot.top; bottomMargin: 14 }
            contentWidth: width; contentHeight: body.implicitHeight
            clip: interactive
            interactive: contentHeight > height + 1
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: body
                width: flick.width
                spacing: 16
                focus: true
                activeFocusOnTab: true
                Accessible.role: Accessible.Paragraph
                Accessible.name: sheet.paras.map((p) => p.text).join(" ")
                Keys.onUpPressed: flick.contentY = Math.max(0, flick.contentY - 40)
                Keys.onDownPressed: flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + 40))
                Repeater {
                    model: sheet.paras
                    // (no anchors in a Row: a one-line text centred by the icon, a longer one from its top)
                    delegate: Item {
                        id: para
                        required property var modelData
                        width: body.width
                        height: Math.max(34, words.implicitHeight)
                        IconBox { size: 34; path: para.modelData.d; hue: FriendLook.slate }
                        Text {
                            id: words
                            x: 48; width: para.width - 48
                            y: implicitHeight < 34 ? Math.round((34 - implicitHeight) / 2) : 0
                            text: para.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap
                            lineHeight: 1.15
                            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5)
                            Accessible.ignored: true
                        }
                    }
                }
            }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                enabled: flick.interactive
                onWheel: (e) => flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
        }
        ScrollBar { flickable: flick; visible: flick.interactive; anchors { right: parent.right; rightMargin: 4; top: flick.top; bottom: flick.bottom } }
        Item {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 22; rightMargin: 22; bottomMargin: 16 }
            height: 32
            PushButton {
                id: closeButton
                height: 32; anchors.right: parent.right
                primary: true; text: qsTr("Close"); onClicked: sheet.close()
            }
        }
    }
}
