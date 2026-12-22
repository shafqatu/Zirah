import QtQuick
import Zirah.Ui

// An icon button's name and keys after a short hover, below it, on the
// window's top layer (as the menu button's own tip, src/ui/MenuButton.qml).
// The words are the command's in the window's list (CommandList.tipOf(id)),
// asked only when the tip shows; `text` when the button runs no command.
//   HoverTip { target: button; hovered: mouse.containsMouse; commands: commands; command: button.command; text: button.tip }
Rectangle {
    id: tip
    property Item target: null
    property bool hovered: false
    property var commands: null        // the window's CommandList
    property string command: ""
    property string text: ""
    property bool shown: false
    readonly property var t: Theme.t
    readonly property var host: target && target.Window.window ? target.Window.window : null
    readonly property string words: {
        if (!shown) return ""
        const own = command === "" ? ""
                  : commands && typeof commands.tipOf === "function" ? commands.tipOf(command)
                  : host && typeof host.tipOf === "function" ? host.tipOf(command) : ""
        return own !== "" ? own : text
    }
    parent: host ? host.contentItem : target
    visible: shown && hovered && words !== ""
    z: 1000
    width: label.implicitWidth + 16; height: 22
    radius: t.popRadius > 0 ? 5 : 0
    color: t.popSolid; border.width: 1; border.color: t.popBorder
    onHoveredChanged: {
        if (hovered) timer.restart()
        else { timer.stop(); shown = false }
    }
    function place() {
        if (!target || !parent) return
        shown = true
        const p = target.mapToItem(parent, (target.width - width) / 2, target.height + 6)
        x = Math.max(4, Math.min(p.x, parent.width - width - 4))
        y = p.y + height + 4 > parent.height ? target.mapToItem(parent, 0, 0).y - height - 6 : p.y
    }
    Timer { id: timer; interval: 700; onTriggered: tip.place() }
    Text {
        id: label
        anchors.centerIn: parent
        text: tip.words
        color: tip.t.text
        font.family: tip.t.font; font.pixelSize: Theme.fs(11)
    }
}
