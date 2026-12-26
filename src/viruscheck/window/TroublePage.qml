import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Why there's no check right now, and what helps.
PageBody {
    id: page
    readonly property var r: Check.trouble
    Words {
        Layout.fillWidth: true
        Layout.preferredHeight: 210
        move: page.r.move || "sad"
        title: page.r.title || ""
        text: page.r.text || ""
    }
    Item { Layout.fillHeight: true; Layout.fillWidth: true }
    buttons: [
        PushButton {
            id: closeButton
            height: 32; text: qsTr("Close"); onClicked: Check.close()
            HoverHandler { id: closeButtonHover }
            HoverTip { target: closeButton; hovered: closeButtonHover.hovered; text: qsTr("Close") + " (Esc)" }
        },
        PushButton { height: 32; primary: true; text: qsTr("Try again"); property string command: "again"; onClicked: Check.again() }
    ]
}
