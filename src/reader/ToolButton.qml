import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// A button of the document toolbar: an icon over a short label (the
// design's toolbar), or an icon alone (the tool rail, small actions). Its tip
// (HoverTip, below it): one that runs a command of the window's list
// (`command`) names it and its keys; others say `tip` (and `keys`). One with
// its label shows a tip only for the command's keys.
Item {
    id: button
    property string icon: ""
    property string text: ""
    property string tip: text
    property string keys: ""               // its key, for one that runs no command ("Esc")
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
        lineWidth: Icons.stroke(size)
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
    // Its command's keys, if it has any (the window's list, as its menus show them)
    readonly property var host: button.Window.window
    function hasKey() {
        const w = button.host
        if (!w || typeof w.commandEntries !== "function") return false
        for (const e of w.commandEntries()) {
            if (!e) continue
            if (e.id === command) return !!e.shortcut
            for (const s of (e.submenu || [])) if (s && s.id === command) return !!s.shortcut
        }
        return false
    }
    readonly property bool keyed: labelled && command !== "" && mouse.containsMouse && hasKey()
    // A name for icon-only buttons, after a moment: the command's, with its keys; a
    // labelled one's only when it has keys ("Save (Ctrl+S)")
    HoverTip {
        target: button
        hovered: mouse.containsMouse && (!button.labelled || button.keyed)
        command: button.command
        text: button.keys !== "" ? button.tip + " (" + button.keys + ")" : button.tip
    }
}
