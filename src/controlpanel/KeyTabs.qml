import QtQuick
import Zirah.Ui

// Keyboard & Mouse's two views: the keyboard, mouse and shortcuts
// (KeyboardPage) and Typing (KeyTypingPage: clipboard history and emoji)
Segmented {
    property var host
    property string current: "keyboard"
    itemHeight: 28; fontSize: 12.5
    options: [{ value: "keyboard", label: qsTr("Keyboard & Mouse") }, { value: "typing", label: qsTr("Typing: clipboard and emoji") }]
    onPicked: (v) => { if (host && v !== current) host.open(v === "typing" ? "input/typing" : "input") }
}
