import QtQuick
import Zirah.Ui
import Zirah.Recorder

// A switch in a side panel, with a line saying what it does.
Item {
    id: row
    property string label: ""
    property string detail: ""
    property bool plain: false          // the label in the regular weight
    property bool checked: false
    signal toggled(bool on)
    width: parent ? parent.width : 200
    height: Math.max(24, texts.implicitHeight)
    Column {
        id: texts
        width: parent.width - toggle.width - 10
        spacing: 1
        Text { width: parent.width; wrapMode: Text.WordWrap; text: row.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.plain ? Font.Normal : Font.DemiBold }
        Text { width: parent.width; visible: text !== ""; wrapMode: Text.WordWrap; text: row.detail; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
    }
    Toggle {
        id: toggle
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        checked: row.checked
        name: row.label
        onToggled: (on) => row.toggled(on)
    }
}
