import QtQuick
import Zirah.Ui

// A button of the document toolbar: an icon over a short label (the
// design's toolbar), or an icon alone (the tool rail, small actions). One
// that runs a command of the window's list (`command`) names it and its keys
// when it's only an icon (HoverTip, below it); others say `tip` beside them.
Item {
    id: button
    property string icon: ""
    property string text: ""
    property string tip: text
    property string command: ""
    property bool on: false
    property bool enabled: true
    property bool strongOn: false          // the rail's tools: filled with the accent when on
    property int iconSize: 18
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool labelled: text !== ""
    implicitWidth: labelled ? Math.max(52, label.implicitWidth + 14) : 34
    implicitHeight: labelled ? 44 : 34
    opacity: enabled ? 1 : 0.4
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.checkable: on
    Accessible.checked: on
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    readonly property color onBg: strongOn ? c.accent : t.cSelBg
    readonly property color ink: on ? (strongOn ? t.onAccent : t.cSelText) : (labelled ? c.accent : t.cText)

    Rectangle {
        anchors.fill: parent
        radius: button.c.itemRadius
        color: button.on ? button.onBg : (mouse.pressed ? button.t.press : (mouse.containsMouse && button.enabled ? button.c.hover : "transparent"))
        border.width: button.activeFocus ? 2 : 0
        border.color: button.c.accent
    }
    PathIcon {
        id: glyph
        anchors.horizontalCenter: parent.horizontalCenter
        y: button.labelled ? 5 : (parent.height - height) / 2
        size: button.iconSize
        path: button.icon
        color: button.on ? button.ink : (button.labelled && button.t.style !== "mono" ? button.c.accent : button.t.cText)
    }
    Text {
        id: label
        visible: button.labelled
        anchors.horizontalCenter: parent.horizontalCenter
        y: glyph.y + glyph.height + 2
        text: button.text
        color: button.on ? button.ink : button.t.cText
        font.family: button.t.font; font.pixelSize: Theme.fs(11)
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        onClicked: button.clicked()
    }
    // A name for icon-only buttons, after a moment: the command's, with its keys
    HoverTip { target: button; hovered: !button.labelled && button.command !== "" && mouse.containsMouse; command: button.command; text: button.tip }
    Glass {
        kind: "menu"
        visible: !button.labelled && button.command === "" && mouse.containsMouse && tipTimer.done && button.tip !== ""
        z: 50
        x: parent.width + 6; y: (parent.height - height) / 2
        width: tipText.implicitWidth + 16; height: tipText.implicitHeight + 8
        Text {
            id: tipText
            anchors.centerIn: parent
            text: button.tip
            color: button.t.text; font.family: button.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Timer {
        id: tipTimer
        property bool done: false
        interval: 700
        running: mouse.containsMouse && !button.labelled && button.command === ""
        onRunningChanged: if (!running) done = false
        onTriggered: done = true
    }
}
