import QtQuick
import Zirah.Ui
import Zirah.Video

// A small heading inside a side panel, with an optional hint on the right.
Item {
    property string text: ""
    property string hint: ""
    width: parent ? parent.width : 200
    height: 22
    Text {
        anchors.bottom: parent.bottom
        text: parent.text
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
    }
    Text {
        anchors.bottom: parent.bottom; anchors.right: parent.right
        text: parent.hint
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
    }
}
