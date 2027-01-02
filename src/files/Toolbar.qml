import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Files

// The top of the folder panel: back and forward, the path as pills you can
// click (and drop files on) and a button that copies it, then a new folder,
// icons or list, the order, the details pane and search. Typing in a folder
// (or Ctrl+L, or a click beside the pills) turns the pills into the path as
// text, with the folders and files it could go on to. The buttons are the
// window's commands (its CommandList, `commands`): what doesn't fit goes into
// More (OverflowRow), Copy Path and Side by Side first, the guide last.
//
// In Files it's in the window's title bar (TitleBar's middle, 0.9.7 "Window
// headroom": the second row went into the header): inHeader, as high as the
// bar, in its colours (ink), with no line under it.
Item {
    id: bar
    required property var host
    required property FolderModel folder
    property var commands: null          // the window's CommandList
    property alias searchText: input.text
    // The file picker other apps get (src/portal/apps/Picker.qml) uses this bar
    // too: there, no Copy Path, Side by Side or Details
    property bool picker: false
    property bool inHeader: false
    property color ink: c.text
    property color inkMuted: c.muted
    // Glass: its words on the clear pane get the title's halo (TitleBar.halo),
    // so they read over the darker parts of any wallpaper
    property bool halo: false
    // The height of its pills, fields and buttons: less in a title bar
    readonly property real ch: inHeader ? Math.max(22, Math.min(30, height - 6)) : 32   // (26 in the 32-point row)
    // A light wash behind a group, on the panel or on the title bar
    function wash(dark, light) { return inHeader ? Qt.alpha(ink, dark) : (t.dark ? Qt.rgba(1, 1, 1, dark) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, light)) }
    signal escapePressed()
    // In the header (inHeader) the space beside the path's pills is the title bar's:
    // a drag moves the window, a double click maximizes it (Main.qml passes them on)
    signal headerDragged()
    signal headerDoubleClicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool narrow: width < 620
    height: 52

    function focusSearch() { input.forceActiveFocus(); input.selectAll() }
    function clearSearch() { input.text = "" }

    // ---- typing a path ----
    property bool editing: false
    property var hints: []        // [{ name, path, isDir }] where the text could go on to
    property string hintPrefix: ""
    property int pick: -1         // the hint Enter takes (-1: the text itself)
    property string pathError: ""
    readonly property bool canEditPath: !folder.isApps && !folder.isTrash && !folder.isRecent && !folder.isNetwork && folder.path.startsWith("/")
    // Start with what was typed in the folder ("" edits the whole path): a
    // name goes on from this folder, "/" starts at the top, "~" at home
    function startPathEdit(typed) {
        if (!canEditPath) return false
        const here = folder.path === "/" ? "" : folder.path
        const text = typed === "" ? folder.path : (typed === "/" || typed === "~") ? typed : here + "/" + typed
        editing = true
        pathInput.text = text
        pathInput.forceActiveFocus()
        if (typed === "") pathInput.selectAll()
        else pathInput.cursorPosition = text.length
        updateHints()
        return true
    }
    function endPathEdit(backToFiles) {
        if (!editing) return
        editing = false
        hints = []; pick = -1; pathError = ""
        if (backToFiles) escapePressed()
    }
    function updateHints() {
        pathError = ""
        const c = FileOps.complete(pathInput.text, folder.path, 8)
        hints = c.items
        hintPrefix = c.prefix
        // Enter takes the best match for a name being typed; after a "/", the folder itself
        let best = c.prefix !== "" && c.items.length ? 0 : -1
        for (let i = 0; i < c.items.length; ++i) if (c.items[i].name.toLowerCase() === c.prefix.toLowerCase()) { best = i; break }
        pick = best
        // A name typed in this folder is chosen in it too, as typing did before
        if (c.dir === folder.path && c.prefix !== "") host.selectMatch(c.prefix)
    }
    function completeHint() {
        const h = hints[pick >= 0 ? pick : 0]
        if (!h) return
        pathInput.text = h.path + (h.isDir && h.path !== "/" ? "/" : "")
        pathInput.cursorPosition = pathInput.text.length
        updateHints()
    }
    function go() {
        let target = "", isDir = false
        const h = pick >= 0 ? hints[pick] : null
        if (h) { target = h.path; isDir = h.isDir }
        else {
            const r = FileOps.resolvePath(pathInput.text, folder.path)
            if (!r.exists) { pathError = qsTr("There’s nothing at %1").arg(r.path); return }
            target = r.path; isDir = r.isDir
        }
        endPathEdit(false)
        clearSearch()
        if (isDir) { folder.path = target; escapePressed() }
        else host.showInFolder(target)   // a file: chosen in its folder (Enter opens it)
    }

    Rectangle { visible: !bar.inHeader; anchors.bottom: parent.bottom; x: 0; width: parent.width; height: 1; color: bar.c.divider }

    // ---- back, forward ----
    // In the title bar the room can be small: a full top bar leaves a maximized
    // window little of its row. Then the path gives way first, the tools fold
    // into More, back and forward go (Go › Back and Forward, Alt+Left and
    // Alt+Right), and search narrows last, to its magnifier (the bar keeps a
    // joined window 160 for this: TopBar.qml titleMin). Worked out from fixed sizes only,
    // never from where things are now.
    readonly property real toolsMin: viewSeg.width + tools.spacing + moreWidth
    readonly property real searchWide: bar.width >= 760 ? 190 : (bar.width >= 560 ? 130 : 112)
    readonly property bool navShown: !inHeader || bar.width >= nav.width + 10 + toolsMin + 6 + searchWide
    // where the path starts (after back and forward, if they're there)
    readonly property real navEnd: navShown ? nav.x + nav.width + 10 : 0
    // what search may have in the title bar, beside the tools that always stay
    readonly property real searchRoom: bar.width - navEnd - toolsMin - 6
    Rectangle {
        id: nav
        x: bar.inHeader ? 0 : 12; anchors.verticalCenter: parent.verticalCenter
        visible: bar.navShown
        width: navRow.width + 4; height: bar.ch
        radius: bar.square ? 0 : 9
        color: bar.mono ? "transparent" : bar.wash(0.06, 0.045)
        border.width: bar.mono || bar.t.bevel ? 1 : 0
        border.color: bar.mono ? bar.t.cText : bar.c.divider
        Row {
            id: navRow
            x: 2; anchors.verticalCenter: parent.verticalCenter
            ToolButton { width: 30; height: bar.ch - 4; onBar: bar.inHeader; ink: bar.ink; icon: "M15 6l-6 6l6 6"; lineWidth: 2.2; label: qsTr("Back"); command: "back"; enabled: bar.folder.canGoBack; onClicked: bar.host.run("back") }
            ToolButton { width: 30; height: bar.ch - 4; onBar: bar.inHeader; ink: bar.ink; icon: "M9 6l6 6l-6 6"; lineWidth: 2.2; label: qsTr("Forward"); command: "forward"; enabled: bar.folder.canGoForward; onClicked: bar.host.run("forward") }
        }
    }

    // ---- the path ----
    // Pills from the start of the path (Home, a drive, or the Computer) to
    // this folder; the start scrolls out of sight when it doesn't fit.
    readonly property var crumbs: {
        const p = bar.folder.path
        if (!p) return []
        if (p === "applications:") return [{ label: qsTr("Applications"), path: p, fx: "", line: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z", fg: "#4F46E5", bg: "#E0E7FF" }]
        if (p === "network:") return [{ label: qsTr("Network"), path: p, fx: "", line: "M4 5h16v10H4z M8 19h8 M12 15v4", fg: "#0D9488", bg: "#CCFBF1" }]
        if (p === "recent:") return [{ label: qsTr("Recent"), path: p, fx: "", line: "M12 7v5l3 2 M12 3a9 9 0 1 0 0.01 0z", fg: "#7C3AED", bg: "#EDE9FE" }]
        if (p === FileOps.trashPath) return [{ label: qsTr("Trash"), path: p, fx: "trash", line: "", fg: "", bg: "" }]
        const home = FileOps.homePath
        let base = null
        for (const d of FileOps.drives)
            if (d.path && (p === d.path || p.startsWith(d.path + "/"))) base = { label: d.name, path: d.path, fx: "", drive: true }
        if (!base && (p === home || p.startsWith(home + "/"))) base = { label: qsTr("Home"), path: home, fx: "home" }
        if (!base) base = { label: qsTr("Computer"), path: "/", fx: "", line: "M3 5h18v11H3z M8 20h8 M12 16v4", fg: "#475569", bg: "#E2E8F0" }
        const list = [base]
        let acc = base.path === "/" ? "" : base.path
        for (const name of p.slice(base.path.length).split("/").filter(s => s !== "")) {
            acc += "/" + name
            const place = FileOps.places.find(x => x.path === acc)
            list.push(place ? { label: name, path: acc, fx: place.fx, line: place.fx ? "" : place.icon, fg: place.fg, bg: place.bg }
                            : { label: name, path: acc, fx: "" })
        }
        return list
    }

    // The pills that fit, from this folder back; the ones before it fold
    // into a "…" pill that lists them
    Item {
        id: crumbArea
        anchors.left: parent.left; anchors.leftMargin: bar.navEnd
        anchors.right: tools.left; anchors.rightMargin: copyPath.visible ? 4 : 10
        anchors.verticalCenter: parent.verticalCenter
        height: bar.ch
        clip: true
        visible: !bar.editing
        // A click beside the pills: type the path instead. In the header that space
        // is the title bar's too: a drag moves the window and a double click
        // maximizes it, so the click waits out a double click's time first
        MouseArea {
            anchors.fill: parent
            enabled: bar.canEditPath || bar.inHeader
            cursorShape: bar.canEditPath ? Qt.IBeamCursor : Qt.ArrowCursor
            property point pressAt
            property bool canDrag: false
            property bool moved: false      // the release after a move is no click
            onPressed: (e) => { pressAt = Qt.point(e.x, e.y); canDrag = bar.inHeader; moved = false }
            onReleased: canDrag = false
            onCanceled: canDrag = false
            onPositionChanged: (e) => {
                if (pressed && canDrag && (Math.abs(e.x - pressAt.x) > 3 || Math.abs(e.y - pressAt.y) > 3)) {
                    canDrag = false; moved = true; typeSoon.stop(); bar.headerDragged()
                }
            }
            onClicked: {
                if (!bar.canEditPath || moved) return
                if (bar.inHeader) typeSoon.restart(); else bar.startPathEdit("")
            }
            onDoubleClicked: { canDrag = false; typeSoon.stop(); if (bar.inHeader) bar.headerDoubleClicked() }
            Timer { id: typeSoon; interval: Qt.styleHints.mouseDoubleClickInterval; onTriggered: bar.startPathEdit("") }
        }
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Path")
        readonly property real moreWidth: 40
        readonly property int firstShown: {
            let used = 0
            for (let i = crumbs.count - 1; i >= 0; --i) {
                const it = crumbs.itemAt(i)
                if (!it) return 0
                const room = width - (i > 0 ? moreWidth : 0)
                if (i < crumbs.count - 1 && used + it.fullWidth > room) return i + 1
                used += it.fullWidth
            }
            return 0
        }
        function hiddenMenu() {
            const list = []
            for (let i = firstShown - 1; i >= 0; --i) list.push({ id: "crumb:" + bar.crumbs[i].path, label: bar.crumbs[i].label })
            const p = more.mapToItem(bar.host.popupMenu, 0, more.height + 4)
            bar.host.popupMenu.openAt(p.x, p.y, list)
        }

        Row {
            height: parent.height
            // (in the title bar a sliver of a pill is no use: then it's all title bar)
            visible: !bar.inHeader || crumbArea.width >= 44
            Rectangle {
                id: more
                visible: crumbArea.firstShown > 0
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: bar.ch - 4
                radius: bar.square ? 0 : 8
                color: moreMouse.containsMouse ? (bar.mono ? bar.t.cHover : bar.wash(0.07, 0.05)) : "transparent"
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: qsTr("Folders before these")
                PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.6; path: "M5.5 12h.01 M12 12h.01 M18.5 12h.01"; color: bar.inkMuted }
                MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; onClicked: crumbArea.hiddenMenu() }
                HoverTip { target: more; hovered: moreMouse.containsMouse; text: qsTr("Folders before these") }
            }
            Repeater {
                id: crumbs
                model: bar.crumbs
                delegate: Row {
                    id: crumb
                    required property var modelData
                    required property int index
                    readonly property bool last: index === crumbs.count - 1
                    // Its width shown in full, whether or not it's shown now
                    readonly property bool iconShown: index === 0 || last
                    readonly property real fullWidth: (index > 0 ? 14 : 0) + (iconShown ? 41 : 16) + labelMetrics.advanceWidth
                    visible: index >= crumbArea.firstShown
                    height: crumbArea.height
                    spacing: 0
                    TextMetrics { id: labelMetrics; text: crumb.modelData.label; font: labelText.font }
                    PathIcon {
                        visible: crumb.index > 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14; size: 12; lineWidth: 2.2
                        path: "M9 6l6 6l-6 6"
                        color: bar.inkMuted
                        opacity: 0.6
                    }
                    Rectangle {
                        id: pill
                        anchors.verticalCenter: parent.verticalCenter
                        width: pillRow.width + 16; height: bar.ch - 4
                        radius: bar.square ? 0 : 8
                        color: pillDrop.ok ? (bar.mono ? bar.t.cHover : Qt.rgba(Qt.color(bar.t.accent).r, Qt.color(bar.t.accent).g, Qt.color(bar.t.accent).b, 0.16))
                             : crumb.last ? (bar.mono ? "transparent" : bar.wash(0.08, 0.055))
                             : pillMouse.containsMouse ? (bar.mono ? bar.t.cHover : bar.wash(0.06, 0.04))
                             : "transparent"
                        border.width: (crumb.last && bar.mono) || pillDrop.ok ? 1 : 0
                        border.color: bar.mono ? bar.t.cText : bar.t.accent
                        Accessible.role: Accessible.Button
                        Accessible.name: crumb.last ? crumb.modelData.label : qsTr("Go to %1").arg(crumb.modelData.label)
                        Row {
                            id: pillRow
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            spacing: 7
                            Item {
                                visible: crumb.iconShown
                                width: 18; height: 18
                                anchors.verticalCenter: parent.verticalCenter
                                FxIcon { id: fx; anchors.centerIn: parent; size: 18; iconId: crumb.modelData.fx || ""; visible: available }
                                IconTile {
                                    anchors.centerIn: parent
                                    visible: !fx.available && !!crumb.modelData.line
                                    size: 18; path: crumb.modelData.line || ""; fg: crumb.modelData.fg || "#475569"; bg: crumb.modelData.bg || "#E2E8F0"
                                }
                                FileIcon {
                                    anchors.centerIn: parent
                                    visible: !fx.available && !crumb.modelData.line
                                    kind: crumb.modelData.drive ? "drive" : (crumb.modelData.fx === "home" ? "home" : (crumb.modelData.fx === "trash" ? "trash" : "folder"))
                                    scale: 18 / 56 * 1.05
                                }
                            }
                            Text {
                                id: labelText
                                anchors.verticalCenter: parent.verticalCenter
                                // The folder itself may be cut short when even it alone doesn't fit
                                width: Math.min(labelMetrics.advanceWidth + 1, Math.max(40, crumbArea.width - (crumb.index > 0 ? 14 : 0) - (crumbArea.firstShown > 0 ? crumbArea.moreWidth : 0) - 41))
                                elide: Text.ElideMiddle
                                text: crumb.modelData.label
                                color: crumb.last ? bar.ink : bar.inkMuted
                                style: bar.halo ? Text.Outline : Text.Normal
                                styleColor: bar.t.titleHalo
                                font.family: bar.t.font; font.pixelSize: Theme.fs(13)
                                font.weight: crumb.last ? Font.DemiBold : Font.Medium
                            }
                        }
                        MouseArea {
                            id: pillMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: if (!crumb.last) { bar.clearSearch(); bar.folder.path = crumb.modelData.path }
                        }
                        // Files dropped on a pill go to that folder
                        DropArea {
                            id: pillDrop
                            anchors.fill: parent
                            enabled: !crumb.last && crumb.modelData.path.startsWith("/")
                            keys: ["text/uri-list"]
                            property bool ok: false
                            onEntered: (drag) => { ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), crumb.modelData.path); if (!ok) drag.accepted = false }
                            onExited: ok = false
                            onDropped: (drop) => { ok = false; if (bar.host.dropInto(drop.urls, crumb.modelData.path)) drop.accept(Qt.MoveAction) }
                        }
                    }
                }
            }
        }
    }

    // ---- the path as text ----
    Rectangle {
        id: pathField
        visible: bar.editing
        anchors.left: parent.left; anchors.leftMargin: bar.navEnd
        anchors.right: tools.left; anchors.rightMargin: copyPath.visible ? 4 : 10
        anchors.verticalCenter: parent.verticalCenter
        height: bar.ch
        radius: bar.square ? 0 : 9
        color: bar.mono ? bar.t.cBg : bar.c.fieldBg
        border.width: 2
        border.color: bar.pathError !== "" ? (bar.mono ? bar.t.cText : bar.t.danger) : (bar.mono ? bar.t.cText : bar.t.accent)
        PathIcon {
            id: pathGlyph
            x: 10; anchors.verticalCenter: parent.verticalCenter
            size: 15; lineWidth: 2
            path: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
            color: bar.c.text; opacity: 0.6
        }
        TextInput {
            id: pathInput
            anchors.left: pathGlyph.right; anchors.leftMargin: 8
            anchors.right: parent.right; anchors.rightMargin: 10
            height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: bar.c.fieldText
            selectionColor: bar.t.accent
            selectedTextColor: bar.t.onAccent
            selectByMouse: true
            font.family: bar.t.monoFont || bar.t.font; font.pixelSize: Theme.fs(13)
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Path")
            Accessible.description: qsTr("Type a folder’s path. Tab completes, Enter goes there, Escape cancels.")
            onTextEdited: bar.updateHints()
            onActiveFocusChanged: if (!activeFocus) bar.endPathEdit(false)
            Keys.onEscapePressed: bar.endPathEdit(true)
            Keys.onReturnPressed: bar.go()
            Keys.onEnterPressed: bar.go()
            Keys.onTabPressed: bar.completeHint()
            Keys.onUpPressed: if (bar.hints.length) bar.pick = Math.max(-1, bar.pick - 1)
            Keys.onDownPressed: if (bar.hints.length) bar.pick = Math.min(bar.hints.length - 1, bar.pick + 1)
        }
    }
    // Where it could go on to: the folders and files whose names start with
    // what's typed (the typed part in bold); a click goes there
    Glass {
        id: hintCard
        kind: "menu"
        visible: bar.editing && (bar.hints.length > 0 || bar.pathError !== "")
        x: pathField.x
        y: pathField.y + pathField.height + 6
        z: 20
        width: Math.max(pathField.width, 320)
        height: hintColumn.height + 12
        Column {
            id: hintColumn
            x: 6; y: 6
            width: parent.width - 12
            Text {
                visible: bar.pathError !== ""
                width: parent.width
                leftPadding: 10; topPadding: 6; bottomPadding: 6
                elide: Text.ElideMiddle
                text: bar.pathError
                color: bar.mono ? bar.t.text : bar.t.danger
                font.family: bar.t.font; font.pixelSize: Theme.fs(13)
            }
            Repeater {
                model: bar.pathError === "" ? bar.hints : []
                delegate: Rectangle {
                    id: hint
                    required property var modelData
                    required property int index
                    readonly property bool lit: bar.pick === index
                    width: hintColumn.width; height: Math.max(30, Theme.fs(13) + 16)
                    radius: bar.square ? 0 : 6
                    color: lit ? (bar.mono ? bar.t.text : bar.t.cSelBg) : (hintMouse.containsMouse ? bar.t.hover : "transparent")
                    readonly property color ink: lit ? (bar.mono ? bar.t.popSolid : bar.t.cSelText) : bar.t.text
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    PathIcon {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 1.9
                        path: hint.modelData.isDir ? "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
                                                   : "M6 3h9l4 4v14H6z M14 3v5h5"
                        color: hint.lit ? hint.ink : (bar.mono ? bar.t.text : (hint.modelData.isDir ? bar.t.accent : bar.t.muted))
                    }
                    Text {
                        x: 34; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 10
                        elide: Text.ElideRight
                        textFormat: Text.StyledText
                        // the typed part in bold, the rest as it is
                        function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
                        text: "<b>" + esc(hint.modelData.name.slice(0, bar.hintPrefix.length)) + "</b>" + esc(hint.modelData.name.slice(bar.hintPrefix.length))
                              + (hint.modelData.isDir ? "/" : "")
                        color: hint.ink
                        font.family: bar.t.font; font.pixelSize: Theme.fs(13)
                    }
                    MouseArea {
                        id: hintMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { bar.pick = hint.index; bar.go() }
                    }
                }
            }
            Text {
                width: parent.width
                leftPadding: 10; topPadding: 6; bottomPadding: 4
                text: qsTr("Tab completes · Enter goes there · Esc cancels")
                color: bar.t.muted
                font.family: bar.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // ---- tools ----
    // The row is as wide as its buttons, or as there's room for beside the
    // path (at least this much of it); what doesn't fit goes into More
    readonly property real minCrumbs: 140
    readonly property var toolItems: [copyPath, newFolderTool, viewSeg, sortButton, sideButton, detailsButton, guide]
    readonly property real moreWidth: { for (const k of tools.children) if (k.radius !== undefined) return k.width; return 44 }
    readonly property real toolsNeeded: {
        let w = 0, n = 0
        for (const k of toolItems) if (k.shownHere) { w += k.width; ++n }
        return w + Math.max(0, n - 1) * tools.spacing
    }
    // What's shown now: the rest of the row is empty, and the path has it
    readonly property real toolsUsed: {
        const out = tools.folded
        let w = 0, n = 0
        for (const k of toolItems) if (k.shownHere && out.indexOf(k) < 0) { w += k.width; ++n }
        if (out.length) { w += moreWidth; ++n }
        return w + Math.max(0, n - 1) * tools.spacing
    }
    // Search: this folder at once, then the folders inside it
    Rectangle {
        id: search
        objectName: "guideSearch"      // (GuidePane.qml rings it)
        anchors.right: parent.right; anchors.rightMargin: bar.inHeader ? 0 : 12
        anchors.verticalCenter: parent.verticalCenter
        readonly property bool open: input.activeFocus || input.text !== ""
        readonly property real wide: open ? (bar.narrow ? 190 : 240) : bar.searchWide
        width: bar.inHeader ? Math.max(40, Math.min(wide, bar.searchRoom)) : wide
        Behavior on width { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
        height: bar.ch
        radius: bar.square ? 0 : 9
        // (typing in it: the field's own colours, on a title bar too)
        readonly property bool lit: input.activeFocus || !bar.inHeader
        // (on Glass's clear pane, the look's own field: a dark wash there took its word under 4.5:1)
        color: input.activeFocus && !bar.mono ? bar.c.fieldBg : (bar.mono ? bar.t.cBg : bar.halo ? bar.t.toolInputBg : bar.wash(0.07, 0.05))
        border.width: input.activeFocus ? 2 : (bar.mono || bar.t.bevel || (bar.t.style === "gel" && !bar.inHeader) ? 1 : 0)
        border.color: input.activeFocus ? (bar.mono ? bar.t.cText : bar.t.accent) : (bar.mono ? bar.t.cText : bar.c.fieldBorder)
        // Unix Classic: a sunken field
        Item {
            visible: bar.t.toolInputInset && !input.activeFocus
            anchors.fill: parent
            Rectangle { width: parent.width; height: 2; color: "#5E6373" }
            Rectangle { width: 2; height: parent.height; color: "#5E6373" }
            Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: "#E6E8EE" }
            Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: "#E6E8EE" }
        }
        PathIcon {
            id: glass
            x: 10; anchors.verticalCenter: parent.verticalCenter
            size: 15; lineWidth: 2.1
            path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
            color: search.lit ? bar.c.text : bar.ink; opacity: 0.6
        }
        TextInput {
            id: input
            anchors.left: glass.right; anchors.leftMargin: 7
            anchors.right: clearButton.visible ? clearButton.left : parent.right; anchors.rightMargin: 6
            height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: search.lit ? bar.c.fieldText : bar.ink
            selectionColor: bar.t.accent
            selectedTextColor: bar.t.onAccent
            font.family: bar.t.font; font.pixelSize: Theme.fs(13)
            onTextChanged: searchDelay.restart()
            Keys.onEscapePressed: { text = ""; bar.escapePressed() }
            Keys.onDownPressed: bar.escapePressed()
            Keys.onReturnPressed: bar.escapePressed()
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search %1").arg(bar.folder.title)
            Text {
                visible: !input.text
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                elide: Text.ElideRight
                text: search.open ? qsTr("Search %1").arg(bar.folder.title) : qsTr("Search")
                color: search.lit ? bar.c.muted : bar.inkMuted; opacity: bar.halo && !search.lit ? 1 : 0.85
                style: bar.halo && !search.lit ? Text.Outline : Text.Normal
                styleColor: bar.t.titleHalo
                font: input.font
            }
        }
        // Typing pauses a moment before the folders inside are searched
        Timer { id: searchDelay; interval: input.text === "" ? 0 : 180; onTriggered: bar.folder.filter = input.text }
        Rectangle {
            id: clearButton
            visible: input.text !== ""
            anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter
            width: 18; height: 18; radius: bar.square ? 0 : 9
            color: bar.mono ? bar.t.cText : (clearMouse.containsMouse ? bar.c.muted : Qt.rgba(Qt.color(bar.c.muted).r, Qt.color(bar.c.muted).g, Qt.color(bar.c.muted).b, 0.55))
            PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3.2; path: "M6 6l12 12 M18 6L6 18"; color: bar.mono ? bar.t.cBg : bar.t.cBg }
            MouseArea { id: clearMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: { input.text = ""; bar.escapePressed() } }
            HoverTip { target: clearButton; hovered: clearMouse.containsMouse; text: qsTr("Clear search") + " (Esc)" }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Clear search")
        }
    }

    OverflowRow {
        id: tools
        commands: bar.commands
        ink: bar.inHeader ? bar.ink : bar.t.toolText
        spacing: 6
        height: bar.ch
        anchors.verticalCenter: parent.verticalCenter
        // (never over back and forward, nor past the start: the window's buttons are there)
        x: Math.max(bar.navEnd, search.x - 6 - bar.toolsUsed)
        // (never narrower than what always stays and More)
        width: Math.max(viewSeg.width + spacing + bar.moreWidth,
                        Math.min(bar.toolsNeeded, search.x - 6 - (bar.navEnd + bar.minCrumbs)))

        // Copy Path: this folder's path, as text
        ToolButton {
            id: copyPath
            property int keep: 0
            readonly property bool shownHere: bar.canEditPath && !bar.picker
            visible: shownHere
            command: bar.picker ? "" : "copyFolderPath"
            iconSize: 16
            onBar: bar.inHeader; ink: bar.ink
            icon: "M9 9h10v11H9z M15 9V5H5v11h4"
            label: qsTr("Copy Path")
            onClicked: bar.host.run("copyFolderPath")
        }
        Item {
            id: newFolderTool
            property string command: "newFolder"
            property int keep: 2
            readonly property string icon: newFolderButton.icon
            readonly property bool shownHere: !bar.folder.isTrash && !bar.folder.isApps && !bar.folder.isRecent && !bar.folder.isNetwork
            visible: shownHere
            width: newFolderRow.width; height: 30
            Row {
                id: newFolderRow
                height: parent.height
                spacing: 6
                ToolButton {
                    id: newFolderButton
                    anchors.verticalCenter: parent.verticalCenter
                    onBar: bar.inHeader; ink: bar.ink
                    command: "newFolder"
                    icon: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M12 10.5v5 M9.5 13h5"
                    label: qsTr("New Folder")
                    onClicked: bar.host.run("newFolder")
                }
                Rectangle {   // a hairline between making and viewing
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1; height: 18; color: bar.inHeader ? Qt.alpha(bar.ink, 0.25) : bar.c.divider
                }
            }
        }
        // Icons or a list
        Rectangle {
            id: viewSeg
            readonly property bool shownHere: true
            width: viewRow.width + 4; height: bar.ch
            radius: bar.square ? 0 : 9
            color: bar.mono ? "transparent" : bar.wash(0.06, 0.045)
            border.width: bar.mono || bar.t.bevel ? 1 : 0
            border.color: bar.mono ? bar.t.cText : bar.c.divider
            Accessible.role: Accessible.PageTabList
            Accessible.name: qsTr("View")
            Row {
                id: viewRow
                x: 2; anchors.verticalCenter: parent.verticalCenter
                ToolButton {
                    width: 30; height: bar.ch - 4; iconSize: 16
                    onBar: bar.inHeader; ink: bar.ink
                    icon: "M4.5 4.5h6v6h-6z M13.5 4.5h6v6h-6z M4.5 13.5h6v6h-6z M13.5 13.5h6v6h-6z"
                    label: qsTr("Icons"); command: "grid"; checkable: true; checked: !bar.host.listMode
                    onClicked: bar.host.run("grid")
                }
                ToolButton {
                    width: 30; height: bar.ch - 4; iconSize: 16
                    onBar: bar.inHeader; ink: bar.ink
                    icon: "M9 6h11 M9 12h11 M9 18h11 M4.5 6h.01 M4.5 12h.01 M4.5 18h.01"
                    lineWidth: 2.1
                    label: qsTr("List"); command: "list"; checkable: true; checked: bar.host.listMode
                    onClicked: bar.host.run("list")
                }
            }
        }
        ToolButton {
            id: sortButton
            property int keep: 3
            readonly property bool shownHere: !bar.folder.isApps
            visible: shownHere
            command: "sort"
            onBar: bar.inHeader; ink: bar.ink
            icon: "M7 5v14 M3.5 15.5L7 19l3.5-3.5 M17 19V5 M13.5 8.5L17 5l3.5 3.5"
            label: qsTr("Sort")
            onClicked: { const p = mapToItem(bar.host.popupMenu, 0, height + 4); bar.host.sortMenu(p.x - bar.host.popupMenu.menuWidth + width, p.y) }
        }
        ToolButton {
            id: sideButton
            property int keep: 1
            readonly property bool shownHere: !bar.picker
            visible: shownHere
            command: bar.picker ? "" : "sideBySide"
            onBar: bar.inHeader; ink: bar.ink
            icon: "M4 5h7v14H4z M13 5h7v14h-7z"
            label: qsTr("Side by Side")
            checkable: true; checked: !bar.picker && bar.host.sideBySide
            onClicked: bar.host.run("sideBySide")
        }
        ToolButton {
            id: detailsButton
            property int keep: 4
            readonly property bool shownHere: !bar.picker && !bar.host.sideBySide
            visible: shownHere
            command: bar.picker ? "" : "details"
            onBar: bar.inHeader; ink: bar.ink
            // (the pane needs a wider window: greyed, its tip says why)
            enabled: bar.picker || bar.host.detailsRoom
            icon: "M4 5h16a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1z M14.5 5v14"
            label: qsTr("Details")
            checkable: true; checked: !bar.picker && bar.host.detailsOn && !bar.host.guideOn
            onClicked: bar.host.run("details")
        }
        // What you can do with what's chosen, beside the files (GuidePane.qml)
        Rectangle {
            id: guide
            property string command: bar.picker ? "" : "guide"
            property int keep: 5
            readonly property bool shownHere: !bar.picker && !bar.host.sideBySide
            visible: shownHere
            readonly property bool on: !bar.picker && bar.host.guideOn
            readonly property bool him: Appearance.prefs["professor.show"] !== false
            width: guideRow.width + 14; height: bar.ch
            radius: bar.square ? 0 : 9
            color: on ? (bar.mono ? bar.t.cText : Qt.rgba(Qt.color(bar.t.accent).r, Qt.color(bar.t.accent).g, Qt.color(bar.t.accent).b, bar.t.dark ? 0.24 : 0.14))
                 : guideMouse.containsMouse ? bar.c.hover : "transparent"
            border.width: activeFocus ? 2 : bar.mono || bar.t.bevel ? 1 : 0
            border.color: activeFocus ? (bar.mono ? bar.t.cText : bar.t.accent) : bar.mono ? bar.t.cText : bar.c.divider
            activeFocusOnTab: true
            function toggle() { bar.host.run("guide") }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Guide")
            Accessible.checkable: true
            Accessible.checked: on
            Accessible.onPressAction: toggle()
            Keys.onReturnPressed: toggle()
            Keys.onSpacePressed: toggle()
            Row {
                id: guideRow
                x: 7; anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Image {
                    visible: guide.him
                    width: Math.min(26, bar.ch - 4); height: width; anchors.verticalCenter: parent.verticalCenter
                    source: guide.him ? "file:///usr/share/zirah/professor/face-" + (bar.t.style === "mono" ? "pen" : "ink") + ".webp" : ""
                    sourceSize: Qt.size(96, 96); smooth: true; mipmap: true
                }
                PathIcon { visible: !guide.him; size: 17; anchors.verticalCenter: parent.verticalCenter; color: guide.on && bar.mono ? bar.t.cBg : bar.ink; path: "M9 9.5a3 3 0 1 1 4.2 2.8c-.8.4-1.2 1-1.2 2 M12 17.5v.01 M12 3a9 9 0 1 0 0.01 0" }
                Text {
                    visible: bar.width >= 700 || !guide.him
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Guide")
                    color: guide.on && bar.mono ? bar.t.cBg : bar.ink
                    style: bar.halo ? Text.Outline : Text.Normal
                    styleColor: bar.t.titleHalo
                    font.family: bar.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
            }
            MouseArea { id: guideMouse; anchors.fill: parent; hoverEnabled: true; onClicked: guide.toggle() }
            HoverTip { target: guide; hovered: guideMouse.containsMouse; command: guide.command; text: qsTr("Guide") }
        }
    }

    Connections {
        target: bar.folder
        function onPathChanged() { if (bar.folder.filter === "") input.text = ""; bar.endPathEdit(false) }
        function onFilterChanged() { if (bar.folder.filter === "" && input.text !== "" && !searchDelay.running) input.text = "" }
    }
}
