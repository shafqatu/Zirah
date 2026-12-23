.pragma library

// Every action of Zirah Terminal and its keys, in one table: the window's
// keyboard shortcuts, its menus, the palette (Ctrl+Shift+P), Settings › Keys
// and the top bar's menus (the Commands session builds Terminal's command list
// from it) all read it. A person's own keys are TerminalApp.keyOverrides
// ({ id: ["Ctrl+Shift+X"] }, an empty list: none); the rest keep these.
//
// Keys are QKeySequence's portable text. Everything else goes to the program
// in the terminal: Ctrl+letters, F1, F10 and Alt+letters always do. F11 is the
// window's, as in other terminals (full screen; the title bar does it, so it has
// no case in Main.qml's run() and no Shortcut of the table's own).

function list() {
    const tabs = qsTr("Tabs"), sides = qsTr("Sides"), text = qsTr("Text"), cmds = qsTr("Commands"), view = qsTr("View"), win = qsTr("Window")
    return [
        { id: "newTab", name: qsTr("New Tab"), group: tabs, keys: ["Ctrl+Shift+T"] },
        { id: "newWindow", name: qsTr("New Window"), group: tabs, keys: ["Ctrl+Shift+N"] },
        { id: "close", name: qsTr("Close This Side or Tab"), group: tabs, keys: ["Ctrl+Shift+W"] },
        { id: "nextTab", name: qsTr("Next Tab"), group: tabs, keys: ["Ctrl+PgDown"] },
        { id: "prevTab", name: qsTr("Previous Tab"), group: tabs, keys: ["Ctrl+PgUp"] },
        { id: "moveTabRight", name: qsTr("Move Tab Right"), group: tabs, keys: ["Ctrl+Shift+PgDown"] },
        { id: "moveTabLeft", name: qsTr("Move Tab Left"), group: tabs, keys: ["Ctrl+Shift+PgUp"] },

        { id: "splitRight", name: qsTr("Split Right"), group: sides, keys: ["Ctrl+Shift+D"] },
        { id: "splitDown", name: qsTr("Split Down"), group: sides, keys: ["Ctrl+Shift+E"] },
        { id: "nextSide", name: qsTr("Go to the Next Side"), group: sides, keys: ["Ctrl+Shift+Right"] },
        { id: "prevSide", name: qsTr("Go to the Previous Side"), group: sides, keys: ["Ctrl+Shift+Left"] },
        { id: "zoomSide", name: qsTr("Zoom This Side"), group: sides, keys: ["Ctrl+Shift+Z"] },
        { id: "evenSides", name: qsTr("Even Out the Sides"), group: sides, keys: [] },
        { id: "swapSide", name: qsTr("Swap with the Next Side"), group: sides, keys: [] },
        { id: "sideToTab", name: qsTr("Move to a New Tab"), group: sides, keys: [] },
        { id: "typeAll", name: qsTr("Type in All Sides"), group: sides, keys: [] },

        { id: "copy", name: qsTr("Copy"), group: text, keys: ["Ctrl+Shift+C"] },
        { id: "paste", name: qsTr("Paste"), group: text, keys: ["Ctrl+Shift+V"] },
        { id: "selectAll", name: qsTr("Select All"), group: text, keys: ["Ctrl+Shift+A"] },
        { id: "find", name: qsTr("Find…"), group: text, keys: ["Ctrl+Shift+F"] },
        { id: "pickLink", name: qsTr("Open a Link with the Keyboard"), group: text, keys: ["Ctrl+Shift+O"] },
        { id: "copyLastOutput", name: qsTr("Copy the Last Output"), group: text, keys: ["Ctrl+Shift+Y"] },
        { id: "clear", name: qsTr("Clear Scrollback"), group: text, keys: ["Ctrl+Shift+K"] },

        { id: "palette", name: qsTr("Commands…"), group: cmds, keys: ["Ctrl+Shift+P"] },
        { id: "lastCommand", name: qsTr("Go Back to the Last Command"), group: cmds, keys: ["Ctrl+Shift+Up"] },
        { id: "nextCommand", name: qsTr("Go On to the Next Command"), group: cmds, keys: ["Ctrl+Shift+Down"] },
        { id: "saveCommand", name: qsTr("Save a Command…"), group: cmds, keys: [] },
        { id: "files", name: qsTr("Open in Files"), group: cmds, keys: [] },

        { id: "zoomIn", name: qsTr("Zoom In"), group: view, keys: ["Ctrl+=", "Ctrl++"] },
        { id: "zoomOut", name: qsTr("Zoom Out"), group: view, keys: ["Ctrl+-"] },
        { id: "zoomReset", name: qsTr("Actual Size"), group: view, keys: ["Ctrl+0"] },
        { id: "looks", name: qsTr("Looks…"), group: view, keys: [] },

        { id: "fullScreen", name: qsTr("Enter Full Screen"), group: win, keys: ["F11"] },
        { id: "settings", name: qsTr("Settings…"), group: win, keys: ["Ctrl+,"] },
        { id: "closeWindow", name: qsTr("Close Window"), group: win, keys: ["Ctrl+Shift+Q"] }
    ]
}

// An action's keys, the person's own where they changed them
function keysOf(action, overrides) {
    const own = overrides ? overrides[action.id] : undefined
    return own !== undefined && own !== null ? own : action.keys
}

// The keys shown beside an action in a menu: its first ones, "" without
function keyText(id, all, overrides) {
    for (let i = 0; i < all.length; ++i)
        if (all[i].id === id) { const k = keysOf(all[i], overrides); return k.length ? k[0] : "" }
    return ""
}

// Every key the window takes (TerminalView.windowKeys: the rest go to the program)
function windowKeys(all, overrides) {
    const out = []
    for (let i = 0; i < all.length; ++i) out.push(...keysOf(all[i], overrides))
    return out
}
