import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Environment & Aliases: variables for your programs and
// short names for Terminal commands, checked as you type. At the top, the
// search path drawn as a stack of folders in the order they're searched
// (yours first, Zirah's, yours last), each with how many programs it
// holds, and how many variables and aliases you keep.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#7C3AED"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // The whole search path, in order: [{ path, count, kind: first | zirah | last, same }]
    readonly property var stack: {
        if (pathRev < 0) return []
        const out = []
        const first = folderList(true), last = folderList(false), all = first.concat(last)
        for (const p of first) out.push({ path: p, kind: "first", same: false, count: Environment.checkFolder(p, true, all.filter(x => x !== p)).count || 0 })
        for (const f of systemFolders) out.push({ path: f.path, kind: "zirah", count: f.count, same: f.note.indexOf(String(f.count)) < 0 })
        for (const p of last) out.push({ path: p, kind: "last", same: false, count: Environment.checkFolder(p, false, all.filter(x => x !== p)).count || 0 })
        return out
    }
    readonly property int programCount: stack.filter(f => !f.same).reduce((n, f) => n + (f.count || 0), 0)
    readonly property var whichNow: Environment.which(whichName, folderList(true), folderList(false))
    property string tab: "vars"
    onHostChanged: if (host && ["vars", "path", "aliases"].indexOf(host.subPage) >= 0) tab = host.subPage
    property bool varsChanged: false
    property bool aliasesChanged: false
    property bool pathChanged: false
    readonly property bool unsaved: varsChanged || aliasesChanged || pathChanged   // the window asks before leaving
    property int pathRev: 0                      // bumped on every change, so the checks run again
    property string whichName: "python3"
    readonly property var systemFolders: Environment.systemFolders()

    ListModel { id: vars }
    ListModel { id: aliases }
    ListModel { id: folders }     // your PATH folders in order; first: before Zirah's

    function load() {
        vars.clear()
        for (const v of Environment.variables()) if (v.name !== "PATH") vars.append(v)
        const pf = Environment.pathFolders()
        folders.clear()
        for (const f of pf.before) folders.append({ path: f, first: true })
        for (const f of pf.after) folders.append({ path: f, first: false })
        pathChanged = false
        ++pathRev
        aliases.clear()
        for (const a of Environment.aliases()) aliases.append(a)
        varsChanged = false
        aliasesChanged = false
    }
    Component.onCompleted: load()

    function names(model, except) {
        const out = []
        for (let i = 0; i < model.count; ++i) if (i !== except) out.push(model.get(i).name.trim())
        return out
    }
    // Plain objects: ListModel rows don't reach C++ as maps
    function rows(model) {
        const out = []
        for (let i = 0; i < model.count; ++i) {
            const r = model.get(i)
            out.push(model === vars ? { name: r.name, value: r.value, scope: r.scope } : { name: r.name, command: r.command })
        }
        return out
    }
    function folderList(first) {
        const out = []
        if (pathRev < 0) return out
        for (let i = 0; i < folders.count; ++i) if (folders.get(i).first === first) out.push(folders.get(i).path)
        return out
    }
    function saveVars() {
        // PATH lives on its own tab: keep it as saved
        const all = rows(vars)
        if (all.some(r => r.name.trim() === "PATH")) { host.toast(qsTr("Set PATH on the Search path (PATH) tab.")); tab = "path"; return }
        const pf = Environment.pathFolders()
        if (pf.before.length || pf.after.length) all.push({ name: "PATH", value: pf.before.concat(["$PATH"], pf.after).join(":"), scope: "all" })
        const why = Environment.saveVariables(all)
        if (why) { host.toast(why); return }
        varsChanged = false
        host.toast(qsTr("Saved. Programs you start from now on see the new values."))
    }
    function othersFor(p) {
        const all = folderList(true).concat(folderList(false))
        const i = all.indexOf(p)
        if (i >= 0) all.splice(i, 1)
        return all
    }
    function touched() { pathChanged = true; ++pathRev }
    function savePath() {
        const why = Environment.savePath(folderList(true), folderList(false))
        if (why) { host.toast(why); return }
        pathChanged = false
        host.toast(qsTr("Saved. Programs you start from now on, and new Terminal tabs, use the new search path."))
    }
    // Move a folder up or down; past Zirah's folders it changes sides
    function moveFolder(i, step) {
        const f = folders.get(i)
        const j = i + step
        if (j >= 0 && j < folders.count && folders.get(j).first === f.first) { folders.move(i, j, 1); touched(); return }
        if (step < 0 && !f.first) { folders.setProperty(i, "first", true); touched() }
        else if (step > 0 && f.first) { folders.setProperty(i, "first", false); touched() }
    }
    function addFolder(path, first) {
        const p = path.trim().replace(/\/+$/, "")
        if (!p) return
        const check = Environment.checkFolder(p, first, folderList(true).concat(folderList(false)))
        if (check.kind === "bad") { host.toast(check.text); return }
        if (first) {
            let at = 0
            while (at < folders.count && folders.get(at).first) ++at
            folders.insert(at, { path: p, first: true })
        } else {
            folders.append({ path: p, first: false })
        }
        touched()
    }

    function saveAliases() {
        const why = Environment.saveAliases(rows(aliases))
        if (why) { host.toast(why); return }
        aliasesChanged = false
        host.toast(qsTr("Saved. New Terminal tabs use them."))
    }

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }

    // ---- The search path, as a stack of folders ------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        padding: 18
        // Side by side, or the picture above the words when the window is narrow
        Grid {
            id: heroRow
            width: parent.width
            columns: width >= 600 ? 2 : 1
            verticalItemAlignment: Grid.AlignVCenter
            spacing: 22
            // The stack
            Item {
                id: stackPic
                width: heroRow.columns === 2 ? Math.min(400, Math.round(heroRow.width * 0.56)) : heroRow.width
                height: stackCol.height + 4
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The search path, in order: %1").arg(page.stack.map(f => f.path).join(", "))
                // Searched top to bottom
                Shape {
                    x: 0; y: 8
                    width: 14; height: Math.max(20, stackCol.height - 8)
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: page.c.mono ? page.c.text : page.hue.mid; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M7 0 V" + (stackCol.height - 12) + " M2 " + (stackCol.height - 18) + " L7 " + (stackCol.height - 12) + " L12 " + (stackCol.height - 18) }
                    }
                }
                Column {
                    id: stackCol
                    x: 22
                    width: parent.width - 22
                    spacing: 3
                    Repeater {
                        model: page.stack
                        delegate: Item {
                            id: folder
                            required property var modelData
                            required property int index
                            readonly property bool mine: modelData.kind !== "zirah"
                            readonly property color fill: page.c.mono ? page.c.bg : mine ? (modelData.kind === "first" ? Paint.mix(page.c.warn, page.c.bg, 0.75) : page.hue.soft) : page.c.card
                            readonly property color edge: page.c.mono ? page.c.text : mine ? (modelData.kind === "first" ? page.c.warn : page.hue.mid) : page.hue.line
                            // Each a little further in, like a stack
                            x: Math.min(index, 8) * 4
                            width: parent.width - Math.min(index, 8) * 4
                            height: 29
                            // The tab
                            Rectangle {
                                x: 8; y: 0; width: 30; height: 8
                                radius: page.c.square ? 0 : 3
                                color: folder.fill
                                border.width: 1; border.color: folder.edge
                            }
                            Rectangle {
                                y: 4; width: parent.width; height: 25
                                radius: page.c.square ? 0 : 5
                                color: folder.fill
                                border.width: 1; border.color: folder.edge
                                Text {
                                    x: 10; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - x - countLabel.width - 18
                                    elide: Text.ElideMiddle
                                    text: folder.modelData.path
                                    color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11)
                                }
                                Row {
                                    id: countLabel
                                    anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 5
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: folder.modelData.same ? qsTr("same as above") : folder.modelData.count === 1 ? qsTr("1 program") : qsTr("%1 programs").arg(folder.modelData.count)
                                        color: folder.modelData.same ? page.c.muted : page.c.text
                                        font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: folder.modelData.same ? Font.Normal : Font.Medium
                                    }
                                    Glyph {
                                        visible: !folder.mine
                                        anchors.verticalCenter: parent.verticalCenter
                                        px: 11; stroke: 2.4; d: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; ink: page.c.muted
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // In words, and what you keep
            Column {
                width: heroRow.columns === 2 ? parent.width - stackPic.width - heroRow.spacing : parent.width
                spacing: 10
                Column {
                    width: parent.width
                    spacing: 2
                    Text { text: qsTr("WHERE PROGRAMS ARE FOUND"); color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("%1 folders, searched in order").arg(page.stack.length)
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("%1 programs in all. The first with a name wins; Zirah’s folders, locked, always stay.").arg(page.programCount)
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                // Which python3 runs
                Rectangle {
                    width: parent.width
                    height: whichCol.implicitHeight + 18
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                    Column {
                        id: whichCol
                        x: 12; y: 9
                        width: parent.width - 24
                        spacing: 2
                        Text { text: qsTr("Typing “%1” runs").arg(page.whichName); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        Text {
                            width: parent.width; elide: Text.ElideMiddle
                            text: page.whichNow.length && page.whichNow[0].runs ? page.whichNow[0].path : qsTr("Nothing by that name")
                            color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [{ tab: "vars", n: vars.count, label: qsTr("variables") }, { tab: "aliases", n: aliases.count, label: qsTr("aliases") },
                                { tab: "path", n: page.stack.filter(f => f.kind !== "zirah").length, label: qsTr("folders of yours") }]
                        delegate: Rectangle {
                            id: keep
                            required property var modelData
                            readonly property bool on: page.tab === modelData.tab
                            width: (parent.width - 16) / 3; height: 56
                            radius: page.c.itemRadius
                            color: page.c.mono ? page.c.bg : page.c.card
                            border.width: on ? 2 : 1
                            border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : keepMouse.containsMouse ? page.hue.mid : (page.c.mono ? page.c.text : page.hue.line)
                            Column {
                                anchors.centerIn: parent
                                width: parent.width - 12
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: String(keep.modelData.n); color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: keep.modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            MouseArea { id: keepMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = keep.modelData.tab }
                            Accessible.role: Accessible.Button
                            Accessible.name: keep.modelData.n + " " + keep.modelData.label
                        }
                    }
                }
            }
        }
    }

    Segmented {
        options: [{ label: qsTr("Variables"), value: "vars" }, { label: qsTr("Search path (PATH)"), value: "path" }, { label: qsTr("Aliases"), value: "aliases" }]
        current: page.tab
        itemHeight: 28; fontSize: 13
        onPicked: (v) => page.tab = v
    }

    // A note under a row: what it does, or what's wrong
    component Note: Row {
        id: note
        property var check: ({ text: "", kind: "none" })
        visible: check.text !== ""
        spacing: 6
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 7; height: 7; radius: page.c.square ? 0 : 3.5
            color: note.check.kind === "bad" ? page.c.bad : note.check.kind === "warn" ? page.c.warn : note.check.kind === "ok" ? page.c.ok : page.c.muted
        }
        Text {
            text: note.check.text
            color: note.check.kind === "bad" ? page.c.bad : page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- variables ----------------------------------------------------------------
    Card {
        visible: page.tab === "vars"
        width: parent.width
        Text {
            x: 16; width: parent.width - 32
            topPadding: 12; bottomPadding: 12
            wrapMode: Text.Wrap
            text: qsTr("Programs you start after saving see these values. Programs already running keep their old ones. “Terminal only” values are seen by commands you run in Terminal.")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Row {
            x: 16; spacing: 10
            topPadding: 8; bottomPadding: 8
            Repeater {
                model: [[qsTr("Name"), 200], [qsTr("Value"), Math.max(120, page.width - 32 - 200 - 150 - 28 - 30)], [qsTr("For"), 150]]
                delegate: Text {
                    required property var modelData
                    width: modelData[1]
                    text: modelData[0]
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Repeater {
            model: vars
            delegate: Column {
                id: vrow
                required property int index
                required property string name
                required property string value
                required property string scope
                readonly property var check: name.trim() === "PATH"
                    ? ({ text: qsTr("PATH has its own tab: Search path (PATH)."), kind: "bad" })
                    : Environment.checkVariable(name.trim(), value, page.names(vars, index))
                width: page.width
                spacing: 4
                topPadding: 8; bottomPadding: 8
                Row {
                    x: 16; spacing: 10
                    Field {
                        width: 200; mono: true
                        name: qsTr("Name")
                        text: vrow.name
                        warn: vrow.check.kind === "bad" && vrow.name !== ""
                        onEdited: { vars.setProperty(vrow.index, "name", text); page.varsChanged = true }
                    }
                    Field {
                        width: Math.max(120, page.width - 32 - 200 - 150 - 28 - 30)
                        mono: true
                        name: qsTr("Value")
                        text: vrow.value
                        warn: vrow.check.kind === "warn" || vrow.check.kind === "bad"
                        onEdited: { vars.setProperty(vrow.index, "value", text); page.varsChanged = true }
                    }
                    Dropdown {
                        width: 150
                        menu: page.host ? page.host.menu : null
                        fontSize: 12
                        options: [{ value: "all", label: qsTr("All programs") }, { value: "terminal", label: qsTr("Terminal only") }]
                        current: vrow.scope
                        onPicked: (v) => { vars.setProperty(vrow.index, "scope", v); page.varsChanged = true }
                    }
                    PushButton {
                        id: varRemove
                        width: 28; implicitHeight: 28; padding: 0
                        text: "✕"
                        Accessible.name: qsTr("Remove %1").arg(vrow.name)
                        onClicked: { vars.remove(vrow.index); page.varsChanged = true }
                        HoverHandler { id: varRemoveHover }
                        HoverTip { target: varRemove; hovered: varRemoveHover.hovered; text: qsTr("Remove") }
                    }
                }
                Note { x: 226; check: vrow.check }
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
            }
        }
        Item {
            width: parent.width; height: 54
            PushButton {
                id: addVar
                x: 16; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Add variable")
                onClicked: { vars.append({ name: "", value: "", scope: "all" }); page.varsChanged = true }
            }
            // (after the button, however long its words: German's "Variable hinzufügen")
            Text {
                anchors.left: addVar.right; anchors.leftMargin: 12
                anchors.right: varButtons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: qsTr("Saved to %1").arg(Environment.variablesFile.replace(/^\/home\/[^/]+/, "~"))
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                id: varButtons
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PushButton { text: qsTr("Revert"); enabled: page.varsChanged; onClicked: page.load() }
                PushButton { text: qsTr("Save"); primary: true; enabled: page.varsChanged; onClicked: page.saveVars() }
            }
        }
    }

    // ---- search path ----------------------------------------------------------------
    component FolderRow: Item {
        id: fr
        property int number: 0
        property string path: ""
        property var check: ({ text: "", kind: "none" })
        property bool locked: false
        property int row: -1
        width: parent ? parent.width : 0
        height: 46
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Text { x: 10; width: 22; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: String(fr.number); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        PathIcon {
            x: 42; anchors.verticalCenter: parent.verticalCenter
            size: 16
            path: fr.locked ? "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"
                  : (fr.check.kind === "warn" || fr.check.kind === "bad" ? "M12 3l9 16H3z M12 10v4 M12 17h.01" : "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z")
            color: fr.locked ? page.c.muted : (fr.check.kind === "bad" ? page.c.bad : (fr.check.kind === "warn" ? page.c.warn : page.c.accent))
        }
        Column {
            x: 68; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (fr.locked ? 110 : 110)
            Text { width: parent.width; elide: Text.ElideMiddle; text: fr.path; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12) }
            Text { width: parent.width; elide: Text.ElideRight; text: fr.check.text; color: fr.check.kind === "bad" ? page.c.bad : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
        Text {
            visible: fr.locked
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Set by Zirah"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            visible: !fr.locked
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Repeater {
                model: [{ d: "M6 15l6-6l6 6", n: qsTr("Move up"), act: -1 }, { d: "M6 9l6 6l6-6", n: qsTr("Move down"), act: 1 }, { d: "M6 6l12 12 M18 6L6 18", n: qsTr("Remove"), act: 0 }]
                delegate: Rectangle {
                    id: folderTool
                    required property var modelData
                    width: 30; height: 30; radius: page.c.itemRadius
                    color: btnMouse.containsMouse ? page.c.hover : "transparent"
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: modelData.d; color: page.c.text }
                    MouseArea {
                        id: btnMouse; anchors.fill: parent; hoverEnabled: true
                        onClicked: { if (modelData.act === 0) { folders.remove(fr.row); page.touched() } else page.moveFolder(fr.row, modelData.act) }
                    }
                    HoverTip { target: folderTool; hovered: btnMouse.containsMouse; text: folderTool.modelData.n }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.n + " " + fr.path
                }
            }
        }
    }
    component GroupLabel: Text {
        leftPadding: 16; topPadding: 12; bottomPadding: 6
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }

    Row {
        visible: page.tab === "path"
        width: parent.width
        spacing: 16
        Card {
            id: pathCard
            width: parent.width - side.width - 16
            Column {
                width: parent.width
                padding: 0
                Text {
                    x: 16; width: parent.width - 32; topPadding: 12
                    text: qsTr("Where programs are found")
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    x: 16; width: parent.width - 32; bottomPadding: 10
                    wrapMode: Text.Wrap
                    text: qsTr("Folders are searched top to bottom; the first program with the name wins. Zirah’s own folders are always there, so commands can’t go missing.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                GroupLabel { text: qsTr("YOURS, SEARCHED FIRST · they win over Zirah’s commands") }
                Repeater {
                    model: folders
                    delegate: FolderRow {
                        required property var model
                        visible: model.first
                        height: model.first ? 46 : 0
                        row: model.index
                        number: model.index + 1
                        path: model.path
                        check: model.first && page.pathRev >= 0 ? Environment.checkFolder(model.path, true, page.othersFor(model.path)) : ({ text: "", kind: "none" })
                    }
                }
                Text {
                    visible: page.folderList(true).length === 0
                    x: 16; bottomPadding: 6
                    text: qsTr("None. Folders you add here would override Zirah’s commands.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                GroupLabel { text: qsTr("ZIRAH · always there, in this order") }
                Repeater {
                    model: page.systemFolders
                    delegate: FolderRow {
                        required property var modelData
                        required property int index
                        locked: true
                        number: page.folderList(true).length + index + 1
                        path: modelData.path
                        check: ({ text: modelData.note, kind: "none" })
                    }
                }
                GroupLabel { text: qsTr("YOURS, SEARCHED LAST · safe: Zirah’s commands win") }
                Repeater {
                    model: folders
                    delegate: FolderRow {
                        required property var model
                        visible: !model.first
                        height: !model.first ? 46 : 0
                        row: model.index
                        number: model.index + 1 + page.systemFolders.length
                        path: model.path
                        check: !model.first && page.pathRev >= 0 ? Environment.checkFolder(model.path, false, page.othersFor(model.path)) : ({ text: "", kind: "none" })
                    }
                }
                Item {
                    width: parent.width; height: 96
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Row {
                        x: 16; y: 14
                        spacing: 8
                        Field { id: newFolder; width: Math.max(140, pathCard.width - 32 - 16 - placeAt.width - addButton.width); mono: true; placeholder: "~/.local/bin"; name: qsTr("Folder to add"); onAccepted: { page.addFolder(text, placeAt.current === "first"); text = "" } }
                        Segmented {
                            id: placeAt
                            anchors.verticalCenter: parent.verticalCenter
                            options: [{ label: qsTr("Search it last"), value: "last" }, { label: qsTr("First"), value: "first" }]
                            current: "last"
                            onPicked: (v) => current = v
                        }
                        PushButton { id: addButton; text: qsTr("Add folder"); onClicked: { page.addFolder(newFolder.text, placeAt.current === "first"); newFolder.text = "" } }
                    }
                    Row {
                        anchors.right: parent.right; anchors.rightMargin: 16; y: 56
                        spacing: 10
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("For your account only"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        PushButton { text: qsTr("Revert"); enabled: page.pathChanged; onClicked: page.load() }
                        PushButton { text: qsTr("Save"); primary: true; enabled: page.pathChanged; onClicked: page.savePath() }
                    }
                }
            }
        }
        Column {
            id: side
            width: 300
            spacing: 14
            Card {
                width: parent.width
                padding: 14
                spacing: 8
                Text { text: qsTr("Which program runs?"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Type a command to see where it comes from."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Field { width: parent.width; mono: true; text: page.whichName; name: qsTr("Command"); onEdited: page.whichName = text }
                Repeater {
                    model: Environment.which(page.whichName, page.folderList(true), page.folderList(false))
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        Rectangle { y: 5; width: 8; height: 8; radius: page.c.square ? 0 : 4; color: modelData.runs ? page.c.ok : page.c.muted }
                        Column {
                            Text { text: modelData.path; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12) }
                            Text { text: modelData.note; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
            }
            Card {
                width: parent.width
                padding: 14
                spacing: 8
                Text { text: qsTr("Can this break anything?"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Repeater {
                    model: [qsTr("Only your account changes. Zirah, the login screen and other people never read these settings."),
                            qsTr("Zirah’s folders always stay, in their order, so a mistake can’t hide every command."),
                            qsTr("Folders that anyone can write to are refused: a program dropped there could pretend to be a command."),
                            qsTr("Revert undoes unsaved changes; removing a folder later puts things back as they were.")]
                    delegate: Row {
                        required property string modelData
                        spacing: 8
                        PathIcon { y: 2; size: 14; lineWidth: 2.4; path: "M5 12l5 5L20 7"; color: page.c.ok }
                        Text { width: side.width - 28 - 22; wrapMode: Text.Wrap; text: modelData; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }
    }

    // ---- aliases ------------------------------------------------------------------
    Card {
        visible: page.tab === "aliases"
        width: parent.width
        Text {
            x: 16; width: parent.width - 32
            topPadding: 12; bottomPadding: 12
            wrapMode: Text.Wrap
            text: qsTr("Short names for commands you type in Terminal. New Terminal tabs pick them up.")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Row {
            x: 16; spacing: 10
            topPadding: 8; bottomPadding: 8
            Text { width: 160; text: qsTr("You type"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            Item { width: 24; height: 1 }
            Text { text: qsTr("Zirah runs"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Repeater {
            model: aliases
            delegate: Column {
                id: arow
                required property int index
                required property string name
                required property string command
                readonly property var check: Environment.checkAlias(name.trim(), command, page.names(aliases, index))
                width: page.width
                spacing: 4
                topPadding: 8; bottomPadding: 8
                Row {
                    x: 16; spacing: 10
                    Field {
                        width: 160; mono: true
                        name: qsTr("Alias")
                        text: arow.name
                        warn: arow.check.kind !== "none" && arow.check.kind !== "ok"
                        onEdited: { aliases.setProperty(arow.index, "name", text); page.aliasesChanged = true }
                    }
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 2
                        path: "M5 12h14 M13 6l6 6l-6 6"
                        color: page.c.muted
                    }
                    Field {
                        width: Math.max(160, page.width - 32 - 160 - 24 - 28 - 30)
                        mono: true
                        name: qsTr("Command")
                        text: arow.command
                        onEdited: { aliases.setProperty(arow.index, "command", text); page.aliasesChanged = true }
                    }
                    PushButton {
                        id: aliasRemove
                        width: 28; implicitHeight: 28; padding: 0
                        text: "✕"
                        Accessible.name: qsTr("Remove %1").arg(arow.name)
                        onClicked: { aliases.remove(arow.index); page.aliasesChanged = true }
                        HoverHandler { id: aliasRemoveHover }
                        HoverTip { target: aliasRemove; hovered: aliasRemoveHover.hovered; text: qsTr("Remove") }
                    }
                }
                Note { x: 16; check: arow.check }
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
            }
        }
        Item {
            width: parent.width; height: 54
            PushButton {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Add alias")
                onClicked: { aliases.append({ name: "", command: "" }); page.aliasesChanged = true }
            }
            Text {
                anchors.left: parent.left; anchors.leftMargin: 120
                anchors.right: aliasButtons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                text: qsTr("Saved to %1").arg(Environment.aliasesFile.replace(/^\/home\/[^/]+/, "~"))
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                id: aliasButtons
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PushButton { text: qsTr("Revert"); enabled: page.aliasesChanged; onClicked: page.load() }
                PushButton { text: qsTr("Save"); primary: true; enabled: page.aliasesChanged; onClicked: page.saveAliases() }
            }
        }
    }
}
