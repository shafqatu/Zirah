import QtQuick
import Zirah.Ui

// A flat icon button for Files' toolbar: lit on hover, tinted when on
// (checked), greyed when it can't be used. Its name (and keys) after a short
// hover: the window's command's (`command`, an id of its CommandList, through
// the window's tipOf), else `label`.
Item {
    id: tb
    property string icon: ""
    property string label: ""
    property string command: ""
    property bool enabled: true
    property bool checked: false
    property bool checkable: false
    property int iconSize: 17
    property real lineWidth: 1.8
    property real radius: Theme.t.appRadius === 0 ? 0 : 7
    // On the window's title bar (Files' toolbar folded into it): its colour
    property bool onBar: false
    property color ink: c.text
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    implicitWidth: 30; implicitHeight: 30
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.checkable: checkable
    Accessible.checked: checked
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: tb.radius
        color: tb.checked ? (tb.mono ? tb.t.cText : Qt.rgba(Qt.color(tb.t.accent).r, Qt.color(tb.t.accent).g, Qt.color(tb.t.accent).b, tb.t.dark ? 0.24 : 0.14))
             : mouse.pressed && tb.enabled ? (tb.mono ? tb.t.cHover : tb.onBar ? Qt.alpha(tb.ink, 0.16) : (tb.t.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.1)))
             : mouse.containsMouse && tb.enabled ? (tb.mono ? tb.t.cHover : tb.onBar ? Qt.alpha(tb.ink, 0.09) : (tb.t.dark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)))
             : "transparent"
        border.width: tb.activeFocus ? 2 : 0
        border.color: tb.mono ? tb.t.cText : tb.t.accent
    }
    PathIcon {
        anchors.centerIn: parent
        size: tb.iconSize
        lineWidth: tb.lineWidth
        path: tb.icon
        color: tb.checked ? (tb.mono ? tb.t.cBg : (tb.t.dark ? Qt.lighter(tb.t.accent, 1.25) : tb.t.accent))
                          : tb.ink
        opacity: tb.enabled ? (tb.checked ? 1 : 0.82) : 0.3
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: tb.enabled
        onClicked: tb.clicked()
    }
    HoverTip { target: tb; hovered: mouse.containsMouse; command: tb.command; text: tb.label }
}
