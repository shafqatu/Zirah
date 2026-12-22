import QtQuick
import Zirah.Ui
import Zirah.Shell

// A plugin's item on the top bar was clicked (BarSlot.qml): its menu, drawn
// by the shell from what the plugin said (Plugins, pluginitems.cpp) — a
// title, a line under it, its rows — and always, last, which plugin it comes
// from and the way to Control Panel › Widgets & plugins. A click on a row
// sends the plugin the row's name, nothing more. The canvas board
// "WidgetsPlugins", step "On the bar".
ShellMenu {
    id: menu
    menuWidth: 300
    readonly property var p: Plugins.items[Plugins.menuFor] || null
    readonly property var own: p ? p.rows.map(r => r.line
        ? null
        : { label: r.label, d: r.symbol !== "" ? BarItems.symbolPath(r.symbol) : "",
            radio: r.radio, toggle: r.check, checked: r.on,
            act: () => { Plugins.pick(Plugins.menuFor, r.name); if (!r.check) Shell.closePanels() } }) : []
    // A line between rows becomes the next row's gap
    readonly property var body: {
        const out = []
        let gap = false
        for (const r of own) {
            if (r === null) { gap = true; continue }
            out.push(Object.assign({ gap: gap }, r))
            gap = false
        }
        return out
    }
    rows: p === null ? [] : [{ title: true, label: p.head !== "" ? p.head : p.from, sub: p.sub }].concat(
        body,
        [{ foot: true, gap: true, d: BarItems.icons.plug,
           label: qsTr("From %1, a plugin · Widgets & plugins…").arg("\u2068" + p.from + "\u2069"),
           act: () => Plugins.openSettings() }])
}
