import QtQuick
import Zirah.Ui

// What a control does, after the pointer rests on it: below it (above it near
// the window's foot), on the window's top layer, kept inside the window, in
// the in-app menus' frame (Glass "menu": an edge and a shadow in every look).
// The one tip of every app and the shell (docs/design.md, "Tips").
//   HoverTip { target: button; hovered: mouse.containsMouse; commands: commands; command: button.command; text: button.tip }
// The words are the command's in the window's list (CommandList.tipOf(id): its
// menu name and keys), asked only when the tip shows; `text` when the button
// runs no command. Long words wrap (at most 320 wide).
//
// The first tip waits Theme.tipWait; the next one, while the pointer goes along
// a row of buttons, comes at once (Theme.tipWarmUntil). A click, a key or the
// wheel anywhere in the program puts tips away until the pointer leaves and
// comes back (Theme.tipHush, src/common/tipwatch.h); that also shows words cut
// short ("…") in full with this tip, without each label having one.
// A window can show its tips elsewhere (`tipHost` on the window: the shell's
// top bar has no room under it, so its tips go to the strip under the bar).
// tipBeside: true puts it beside the control, past its far edge (on the left in
// a window read from the right, as the whole window is turned), for a tall row
// in a list where a tip under it would cover the next row; under it where
// there's no room beside it. (Not "side": several files call an outer item that.)
Item {
    id: tip
    objectName: "zirahTip"
    property Item target: null
    property bool hovered: false
    property var commands: null        // the window's CommandList
    property string command: ""
    property string text: ""
    property bool tipBeside: false     // beside the control, not under it (see above)
    property bool shown: false
    // Put away by a click or a key until the pointer leaves the control
    property bool hushed: false
    readonly property var t: Theme.t
    readonly property var host: target && target.Window.window ? target.Window.window : null
    readonly property var away: host && host.tipHost ? host.tipHost : null
    readonly property string words: {
        if (!shown) return ""
        const own = command === "" ? ""
                  : commands && typeof commands.tipOf === "function" ? commands.tipOf(command)
                  : host && typeof host.tipOf === "function" ? host.tipOf(command) : ""
        return own !== "" ? own : text
    }
    // Waiting or showing: the program's watch counts these (it only puts tips away while there are some)
    readonly property bool busy: (shown || timer.running) && hovered
    onBusyChanged: Theme.tipsBusy += busy ? 1 : -1
    Component.onDestruction: { if (busy) Theme.tipsBusy -= 1; if (away && shown) away.hide(tip) }
    readonly property bool drawn: shown && hovered && !hushed && words !== "" && !away
    parent: host ? host.contentItem : target
    visible: drawn
    z: 1000
    width: Math.min(label.implicitWidth, 320 - 16) + 16
    height: label.height + 8

    onHoveredChanged: {
        if (hovered && !hushed) {
            timer.interval = Date.now() < Theme.tipWarmUntil ? 60 : Theme.tipWait
            timer.restart()
        } else put()
        if (!hovered) hushed = false
    }
    // Gone: a neighbour's tip may come at once for a moment (as on a toolbar)
    function put() {
        timer.stop()
        if (shown && !hushed) Theme.tipWarmUntil = Date.now() + 1000
        if (away && shown) away.hide(tip)
        shown = false
    }
    Connections {
        target: Theme
        function onTipHushChanged() {
            if (!tip.busy) return
            tip.timer.stop()
            if (tip.away && tip.shown) tip.away.hide(tip)
            tip.shown = false
            tip.hushed = true
            Theme.tipWarmUntil = 0
        }
    }
    // Shown now (the program's watch: words cut short, after the pointer rested)
    function showNow() { if (hovered) place() }
    function place() {
        if (!target || !parent || hushed) return
        shown = true
        if (words === "") { shown = false; return }
        if (away) { away.show(tip); return }
        // The target's box from two corners: in a window read from the right a part
        // kept upright (a keypad) is turned back, so its left edge is on the right
        // here (src/language/turner.h)
        const a = target.mapToItem(parent, 0, 0), b = target.mapToItem(parent, target.width, target.height)
        const left = Math.min(a.x, b.x), right = Math.max(a.x, b.x)
        const top = Math.min(a.y, b.y), bottom = Math.max(a.y, b.y)
        if (tipBeside && right + 6 + width + 4 <= parent.width) {
            x = right + 6
            y = Math.max(4, Math.min(Math.round((top + bottom - height) / 2), parent.height - height - 4))
            return
        }
        x = Math.max(4, Math.min((left + right - width) / 2, parent.width - width - 4))
        if (bottom + 6 + height + 4 <= parent.height) y = bottom + 6
        else if (top - height - 6 >= 4) y = top - height - 6
        else y = Math.max(4, parent.height - height - 4)
    }
    property alias timer: timer
    Timer { id: timer; interval: Theme.tipWait; onTriggered: tip.place() }

    Glass {
        anchors.fill: parent
        kind: "menu"
        radius: tip.t.popRadius > 0 ? 5 : 0
    }
    Text {
        id: label
        x: 8; y: 4
        width: Math.min(implicitWidth, 320 - 16)
        text: tip.words
        wrapMode: Text.Wrap
        color: tip.t.text
        font.family: tip.t.font; font.pixelSize: Theme.fs(11)
    }
    Accessible.role: Accessible.ToolTip
    Accessible.name: words
}
