import QtQuick
import Zirah.Ui
import "Look.js" as Look

// A button on an LCD, in its ink: a [bracketed] word, or an outlined box;
// chosen ones (a tab, an option) are inverted. Reachable with Tab, pressed
// with Space or Enter. `tip`: shown after the pointer rests on it (a symbol's
// meaning, or the words and keys of its `command` in the window's list).
Item {
    id: b
    property string text: ""
    property string name: text
    property string tip: ""                // "" for none
    property string command: ""            // the command it runs (Main.qml's list): the tip's words and keys
    property bool chosen: false
    property bool outlined: false
    property real size: Theme.fs(14)
    property bool bold: false
    signal clicked()
    readonly property color ink: Look.ink(Theme.t)
    readonly property color glass: Look.glass(Theme.t)
    readonly property bool inverted: chosen || mouse.pressed
    implicitWidth: label.implicitWidth + (outlined ? 14 : 6)
    implicitHeight: label.implicitHeight + (outlined ? 6 : 2)
    activeFocusOnTab: true
    opacity: enabled ? 1 : 0.4

    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.onPressAction: if (b.enabled) b.clicked()
    Keys.onSpacePressed: b.clicked()
    Keys.onReturnPressed: b.clicked()
    Keys.onEnterPressed: b.clicked()

    Rectangle {
        anchors.fill: parent
        color: b.inverted ? b.ink : (mouse.containsMouse ? Qt.rgba(b.ink.r, b.ink.g, b.ink.b, 0.12) : "transparent")
        border.width: b.outlined ? 1 : 0
        border.color: b.ink
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: b.outlined ? b.text : "[" + b.text + "]"
        color: b.inverted ? b.glass : b.ink
        font.family: Look.lcdFont
        font.pixelSize: b.size
        font.bold: b.bold
    }
    // the keyboard is here
    Rectangle {
        visible: b.activeFocus
        anchors.bottom: parent.bottom; anchors.bottomMargin: -3
        width: parent.width; height: 2
        color: b.ink
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: b.clicked()
    }
    HoverTip { target: b; hovered: mouse.containsMouse && b.tip !== ""; command: b.command; text: b.tip }
}
