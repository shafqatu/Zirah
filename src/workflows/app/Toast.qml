import QtQuick
import Zirah.Ui

// A line that comes and goes at the bottom of the window
Rectangle {
    id: toast
    function show(text) { label.text = text; opacity = 1; hide.restart() }
    width: Math.min(560, label.implicitWidth + 32); height: 36
    radius: Tokens.square ? 0 : 18
    color: Tokens.mono ? Tokens.ink : Tokens.classic ? Theme.t.popSolid : Qt.rgba(0.08, 0.08, 0.1, 0.88)
    border.width: Tokens.classic ? 1 : 0; border.color: Theme.t.popBorder
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.dur } }
    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, 528); elide: Text.ElideRight
        color: Tokens.mono ? Tokens.paper : Tokens.classic ? Theme.t.text : "#FFFFFF"
        font.pixelSize: Theme.fs(12.5); font.family: Theme.t.font
    }
    Timer { id: hide; interval: 4500; onTriggered: toast.opacity = 0 }
}
