import QtQuick
import Zirah.Ui
import Zirah.Camera

// The green note at the bottom of the side panel: what Zirah Camera can reach
Rectangle {
    id: note
    property string text: ""
    property string icon: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
    height: noteText.implicitHeight + 18
    radius: Tokens.r
    color: Tokens.wallBg
    border.width: 1; border.color: Tokens.wallBorder
    PathIcon { x: 10; y: 10; size: 14; lineWidth: 2.2; path: note.icon; color: Tokens.wallInk }
    Text {
        id: noteText
        x: 30; y: 9
        width: parent.width - 40
        text: note.text
        wrapMode: Text.WordWrap
        color: Tokens.sideInk
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.2
    }
}
