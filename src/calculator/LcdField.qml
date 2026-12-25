import QtQuick
import Zirah.Ui
import "Look.js" as Look

// Typing on an LCD: the words in its ink over an underline (thicker while
// typing), with a block cursor; a faint word says what goes in.
Item {
    id: f
    property alias text: input.text
    property alias input: input
    property string placeholder: ""
    property string name: placeholder
    property real size: Theme.fs(15)
    property string prompt: ""             // "> " before the words
    signal accepted()
    signal edited()
    readonly property color ink: Look.ink(Theme.t)
    readonly property color glass: Look.glass(Theme.t)
    implicitHeight: Math.ceil(input.contentHeight) + 10
    function focusField() { input.forceActiveFocus(); input.cursorPosition = input.length }

    Text {
        id: promptText
        visible: f.prompt !== ""
        anchors.verticalCenter: input.verticalCenter
        text: f.prompt
        color: f.ink
        font: input.font
    }
    TextInput {
        id: input
        anchors.left: promptText.visible ? promptText.right : parent.left
        anchors.right: parent.right
        y: 3
        clip: true
        color: f.ink
        selectionColor: f.ink
        selectedTextColor: f.glass
        selectByMouse: true
        font.family: Look.lcdFont
        font.pixelSize: f.size
        Accessible.name: f.name
        onAccepted: f.accepted()
        onTextEdited: f.edited()
        cursorDelegate: Rectangle {
            id: caret
            width: Math.max(3, Math.round(input.font.pixelSize * 0.45))
            color: Qt.rgba(f.ink.r, f.ink.g, f.ink.b, 0.72)
            visible: input.activeFocus
            SequentialAnimation on opacity {
                running: input.activeFocus && !Theme.reduceMotion && Qt.styleHints.cursorFlashTime > 0
                loops: Animation.Infinite
                // The caret rests lit 10 s after the last key (src/common/caretrest.h)
                onRunningChanged: if (!running) caret.opacity = 1
                NumberAnimation { to: 1; duration: 0 }
                PauseAnimation { duration: 530 }
                NumberAnimation { to: 0; duration: 0 }
                PauseAnimation { duration: 530 }
            }
        }
    }
    Text {
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        visible: input.text === "" && !input.preeditText
        text: f.placeholder
        elide: Text.ElideRight
        color: Qt.rgba(f.ink.r, f.ink.g, f.ink.b, 0.45)
        font: input.font
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: input.activeFocus ? 2 : 1
        color: input.activeFocus ? f.ink : Qt.rgba(f.ink.r, f.ink.g, f.ink.b, 0.5)
    }
}
