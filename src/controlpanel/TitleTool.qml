import QtQuick
import Zirah.Ui

// A flat icon button on the Control Panel's title bar (back, grid, list),
// drawn like Files' toolbar buttons but in the title bar's own ink, so it
// reads on the clear glass bars and on the classic themes' coloured ones.
Item {
    id: tb
    property string icon: ""
    property string label: ""
    property bool checked: false
    property bool checkable: false
    property int iconSize: 16
    property real lineWidth: 2
    property color ink: Theme.t.winText
    // The command it runs in the window's list (CommandList.qml): its words and keys are the tip
    property string command: ""
    property var commands: null
    signal clicked()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool onDark: ink.hslLightness > 0.5
    readonly property color accent: t.accent
    width: 28; height: 18   // (in the slim title row: TitlePill.qml)
    activeFocusOnTab: true
    Accessible.role: checkable ? Accessible.RadioButton : Accessible.Button
    Accessible.name: label
    Accessible.checkable: checkable
    Accessible.checked: checked
    Accessible.onPressAction: tb.clicked()
    Keys.onSpacePressed: tb.clicked()
    Keys.onReturnPressed: tb.clicked()

    Rectangle {
        anchors.fill: parent
        radius: tb.t.appRadius === 0 ? 0 : 6
        // Picked: the accent on a light bar; on a dark or coloured one
        // (Glass, Gel, Unix Classic) a light fill, which an accent can't beat
        color: tb.checked ? (tb.mono ? tb.ink : tb.onDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(tb.accent.r, tb.accent.g, tb.accent.b, 0.16))
             : mouse.pressed ? (tb.onDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.12))
             : mouse.containsMouse ? (tb.onDark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07))
             : "transparent"
        border.width: tb.activeFocus ? 2 : 0
        border.color: tb.mono || tb.onDark ? tb.ink : tb.accent
    }
    PathIcon {
        anchors.centerIn: parent
        size: tb.iconSize
        lineWidth: tb.lineWidth
        path: tb.icon
        color: !tb.checked ? tb.ink
             : tb.mono ? (tb.onDark ? "#000000" : "#FFFFFF")
             : tb.onDark ? tb.ink : tb.accent
        opacity: tb.checked || mouse.containsMouse ? 1 : 0.85
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: tb.clicked()
    }
    HoverTip { target: tb; hovered: mouse.containsMouse; commands: tb.commands; command: tb.command; text: tb.label }
}
