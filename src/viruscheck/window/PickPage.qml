import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Opened by itself: what should be checked? Downloads, a stick that's plugged
// in, a folder or a file.
PageBody {
    id: page
    spacing: 10
    note: qsTr("It only looks when you ask. Nothing runs in the background.")
    Words {
        Layout.fillWidth: true
        Layout.preferredHeight: 158
        move: "hello"
        title: qsTr("What should I check?")
        titleSize: 25
        text: qsTr("I compare files with the list of known viruses, on this computer only.")
    }
    Repeater {
        model: Check.places
        delegate: PlainCard {
            id: row
            required property var modelData
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(60, words.implicitHeight + 22)
            color: mouse.containsMouse ? VirusLook.accentSoft : VirusLook.card
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
            Accessible.description: modelData.text
            Accessible.onPressAction: Check.pick(modelData.key)
            Keys.onReturnPressed: Check.pick(modelData.key)
            Keys.onSpacePressed: Check.pick(modelData.key)
            Rectangle { visible: row.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: VirusLook.accent }
            IconBox { id: pic; x: 18; anchors.verticalCenter: parent.verticalCenter; size: 38; path: VirusLook.icons[row.modelData.icon] || VirusLook.icons.doc; hue: row.modelData.icon === "usb" ? VirusLook.violet : row.modelData.icon === "doc" ? VirusLook.blue : VirusLook.amber }
            TwoLines { id: words; anchors { left: pic.right; leftMargin: 14; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } title: row.modelData.name; text: row.modelData.text; one: true }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Check.pick(row.modelData.key) }
        }
    }
    Item { Layout.fillHeight: true; Layout.fillWidth: true }
    buttons: [
        PushButton { height: 32; text: qsTr("How it works"); property string command: "how"; onClicked: Check.showHow() },
        PushButton {
            id: closeButton
            height: 32; text: qsTr("Close"); onClicked: Check.close()
            HoverHandler { id: closeButtonHover }
            HoverTip { target: closeButton; hovered: closeButtonHover.hovered; text: qsTr("Close") + " (Esc)" }
        }
    ]
}
