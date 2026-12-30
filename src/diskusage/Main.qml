import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.DiskUsage
import "parts.js" as PJ

// Disks (was Disk Usage), two tabs. Space: how full the drive is, a map of your home folder (or a
// removable drive) to click through, the largest things in it, and ways to
// free space. The window as USB Maker draws it: the theme's backdrop with
// the drives in a sidebar and the chosen one floating beside it as panels.
// Each drive carries its health (Zirah's disk watcher, every 10 minutes): a
// pill in the sidebar, and for a disk that needs care a card over the map
// with what to do and its bad blocks (or read errors) week by week.
// Parts: every disk drawn to scale as its parts, with what each holds, what's
// locked and why, and the changes Zirah allows, one at a time (PartsView).
Window {
    id: win
    width: 1120; height: 760
    minimumWidth: 780; minimumHeight: 500
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Disks")
    property string tab: "space"             // space | parts
    onTabChanged: if (tab === "parts" && !Parts.looked && !Parts.looking) Parts.look()
    Component.onCompleted: if (tab === "parts" && !Parts.looking) Parts.look()

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // Where in the map we are: names from the top
    property var path: []
    readonly property var here: Disk.revision >= 0 ? Disk.children(path) : []    // (read again after each scan)
    readonly property var top: Disk.revision >= 0 ? Disk.children([]) : []
    readonly property var drive: {
        for (const d of Disk.drives) if (d.mount === Disk.drive) return d
        return Disk.drives.length ? Disk.drives[0] : ({})
    }
    Connections { target: Disk; function onDriveChanged() { win.path = [] } }
    // A health tone's colours (ok, warn, bad, none), the same in every Zirah picture of a disk
    function toneInk(k) { return c.mono ? c.text : k === "ok" ? c.ok : k === "warn" ? (t.dark ? "#FBBF24" : "#B45309") : k === "bad" ? c.bad : c.muted }
    function toneSoft(k) {
        if (c.mono) return "transparent"
        const base = k === "ok" ? c.ok : k === "warn" ? "#F59E0B" : k === "bad" ? c.bad : c.muted
        return Qt.rgba(Qt.color(base).r, Qt.color(base).g, Qt.color(base).b, k === "none" ? 0.1 : 0.14)
    }
    readonly property var health: drive.health || ({})
    readonly property bool needsCare: health.tone === "warn" || health.tone === "bad"

    readonly property var hues: ["#2563EB", "#059669", "#7C3AED", "#DB2777", "#D97706", "#0891B2", "#64748B", "#4F46E5", "#B45309"]
    function mix(a, b, amount) {
        function p(h) { return [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)) }
        const x = p(a), y = p(b)
        return "#" + x.map((v, i) => ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2)).join("")
    }
    // A colour per top-level folder; inside one, its shades
    function colorAt(index, item) {
        if (item && item.rest) return { bg: c.mono ? "#FFFFFF" : "#94A3B8", fg: c.mono ? "#000000" : "#FFFFFF" }
        if (c.mono) return index % 2 === 0 ? { bg: "#000000", fg: "#FFFFFF" } : { bg: "#FFFFFF", fg: "#000000" }
        let i = index
        let lift = 0
        if (path.length) {
            i = Math.max(0, top.findIndex(x => x.name === path[0]))
            lift = 0.12 * (index % 3) + 0.1
        }
        let base = hues[i % hues.length]
        if (t.style === "unix" || t.style === "gray") base = mix(base, "#9A9A9A", 0.45)
        return { bg: lift ? mix(base, "#FFFFFF", lift) : base, fg: "#FFFFFF" }
    }
    function overallColor(hue) {
        if (hue < 0) return c.mono ? c.bg : c.segBg
        if (c.mono) return hue === 0 ? c.text : (hue === 2 ? "#777777" : "#BBBBBB")
        const base = hues[hue % hues.length]
        return t.style === "unix" || t.style === "gray" ? mix(base, "#9A9A9A", 0.45) : base
    }

    // The Parts tab's disk
    property string partsPath: ""
    readonly property var partsDisk: {
        const all = Parts.disks
        for (const d of all) if (d.path === partsPath) return d
        return all.length ? all[0] : ({})
    }
    function glyphPath(g) {
        return g === "hdd" ? "M4 4h16v16H4z M12 8.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M7.5 17.5h.01"
             : g === "usb" ? "M8 3h8v6H8z M6 9h12v12H6z M10 5v2 M14 5v2"
             : g === "stick" ? "M8 3h8v6H8z M6 9h12v12H6z M10 5v2 M14 5v2 M9.5 15.5l2 2l3-4"
             : "M3 13h18v6H3z M5 13l2-7h10l2 7 M17 16h.01"
    }

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    property bool showBuild: false

    function act(tip) {
        switch (tip.id) {
        case "trash":
            confirmDialog.ask(qsTr("Empty the Trash?"), qsTr("Everything in it (%1) is deleted for good.").arg(tip.size), qsTr("Empty Trash"),
                              () => { const why = Disk.emptyTrash(); win.toast(why || qsTr("The Trash is empty.")) })
            break
        case "downloads": Disk.showInFiles(tip.path || Disk.fullPath([]) + "/Downloads"); break   // (by its name in the person's language)
        case "caches": Disk.showInFiles(Disk.fullPath([]) + "/.cache"); break
        case "thumbnails": { const why = Disk.clearThumbnails(); toast(why || qsTr("Thumbnails cleared.")); break }
        case "build": showBuild = !showBuild; break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "F5"; onActivated: win.run("refresh") }
    Shortcut { sequence: "Backspace"; enabled: win.tab === "space" && win.path.length > 0; onActivated: win.run("up") }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check. Drive is the Space tab's, Disk the Parts tab's ----
    // The "Free up space" rows' commands (their buttons' words come from scanner.cpp)
    readonly property var tipCommands: ({ trash: "emptyTrash", downloads: "reviewDownloads", thumbnails: "clearThumbnails",
                                          caches: "reviewCaches", build: "buildFolders" })
    function freeTip(id) { return Disk.tips.find(x => x.id === id) || null }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Disks")
        helpAbout: "app:org.zirah.DiskUsage"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("view"), commands.stdMenu("go"), commands.stdMenu("tools"),
                { id: "drive", title: qsTr("Drive"), icon: "M3 13h18v6H3z M5 13l2-7h10l2 7 M17 16h.01" },
                { id: "disk", title: qsTr("Disk"), icon: "M3 6h18v12H3z M7 10h6 M7 14h3 M16.5 12h.01" }]
        entries: () => {
            const space = win.tab === "space"
            const parts = win.tab === "parts"
            const toSpace = qsTr("Switch to Space first")
            const list = [
                { id: "showSpace", menu: "view", label: qsTr("Space", "the view of what takes up a drive, beside Parts (not the key)"), checked: space, words: qsTr("usage map folders largest") },
                { id: "showParts", menu: "view", label: qsTr("Parts"), checked: parts, words: qsTr("partitions") },
                { separator: true, menu: "view" },
                { id: "refresh", menu: "view", label: parts ? qsTr("Look Again") : qsTr("Scan Again"), shortcut: "F5",
                  enabled: parts ? !Parts.looking && !Parts.job.running : !Disk.scanning,
                  reason: parts ? (Parts.looking ? qsTr("Looking at the disks…") : qsTr("A change is running")) : qsTr("Scanning now"),
                  words: qsTr("refresh reload rescan") },
                { id: "up", menu: "go", label: qsTr("Up One Folder"), shortcut: "Backspace", enabled: space && win.path.length > 0,
                  reason: space ? qsTr("You’re at the top") : toSpace, words: qsTr("back parent enclosing") },
                // Drive: the Space tab's drive
                { id: "showInFiles", menu: "drive", label: qsTr("Show in Files"), enabled: space, reason: toSpace, words: qsTr("open folder") } ]
            const care = !space ? toSpace : qsTr("Only when the drive needs care")
            list.push({ separator: true, menu: "drive" },
                      { id: "backUpNow", menu: "drive", label: qsTr("Back Up Now"), enabled: space && win.needsCare && win.drive.root === true,
                        reason: space && win.needsCare ? qsTr("Only for this computer’s own drive") : care, words: qsTr("backup copy save") },
                      { id: "copyToComputer", menu: "drive", label: qsTr("Copy to This Computer…"), enabled: space && win.needsCare && win.drive.root !== true,
                        reason: space && win.needsCare ? qsTr("Only for a plugged-in drive") : care, words: qsTr("backup rescue save") },
                      { id: "healthDetails", menu: "drive", label: qsTr("Details in Hardware"), enabled: space && win.needsCare,
                        reason: care, words: qsTr("health smart bad blocks errors") })
            // Tools: ways to free space (this computer's own drive, once scanned)
            const labels = { trash: qsTr("Empty Trash…"), downloads: qsTr("Review Old Downloads…"), thumbnails: qsTr("Clear Thumbnails"),
                             caches: qsTr("Review App Caches…"), build: win.showBuild && space ? qsTr("Hide Project Build Folders") : qsTr("Review Project Build Folders…") }
            const none = { trash: qsTr("The Trash is empty"), downloads: qsTr("No old downloads"), thumbnails: qsTr("No thumbnails to clear"),
                           caches: qsTr("No app caches"), build: qsTr("No project build folders") }
            const words = { trash: qsTr("delete free space bin"), downloads: qsTr("free space delete"), thumbnails: qsTr("free space cache pictures"),
                            caches: qsTr("free space cache clear"), build: qsTr("free space node_modules target") }
            for (const id of ["trash", "downloads", "thumbnails", "caches", "build"]) {
                const tip = win.freeTip(id)
                list.push({ id: win.tipCommands[id], menu: "tools", label: labels[id], enabled: !!tip && tip.action !== "",
                            reason: tip ? none[id] : Disk.tips.length > 0 ? none[id] : Disk.scanning ? qsTr("Scanning now") : qsTr("Only for this computer’s own drive"),
                            words: words[id] })
                if (id === "trash") list.push({ separator: true, menu: "tools" })
            }
            // Disk: the Parts tab's picked part (PartsView knows what its card offers)
            return list.concat(partsView.commandEntries(parts))
        }
        onTriggered: (id) => win.run(id)
    }
    // Every command, from the menus, the buttons and the keys
    function run(id) {
        switch (id) {
        case "showSpace": tab = "space"; return
        case "showParts": tab = "parts"; return
        case "refresh": if (tab === "parts") Parts.look(); else Disk.rescan(); return
        case "up": if (path.length > 0) path = path.slice(0, -1); return
        case "showInFiles": Disk.showInFiles(Disk.fullPath(path)); return
        case "backUpNow": Disk.backUpNow(); return
        case "copyToComputer": Disk.showInFiles(drive.mount); return     // (only opens the drive in Files, for now)
        case "healthDetails": Disk.healthDetails(health.key || ""); return
        case "buildFolders":
            // (its folders show on the Space tab)
            if (tab !== "space") { tab = "space"; showBuild = true; return }
            break
        }
        for (const k in tipCommands) {
            if (tipCommands[k] !== id) continue
            const tip = freeTip(k)
            if (tip) act(tip)
            return
        }
        partsView.perform(id)
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // drives and the chosen one floating on it as panels
        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            commands: commands
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- sidebar: the app, the drives, and scanning ----
        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap

            Column {
                id: sideColumn
                x: 10; y: 14
                width: parent.width - 20
                spacing: 4

                // Who this is, as USB Maker's sidebar starts
                Item {
                    width: parent.width; height: 58
                    AppIcon {
                        id: appMark
                        x: 4; anchors.verticalCenter: parent.verticalCenter
                        appId: "org.zirah.DiskUsage"
                        size: 42
                    }
                    Column {
                        anchors.left: appMark.right; anchors.leftMargin: 12
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: qsTr("Disks")
                            color: win.t.sideText
                            font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: qsTr("Space and parts")
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }

                Text {
                    visible: win.tab === "space"
                    leftPadding: 8; topPadding: 12; bottomPadding: 2
                    text: qsTr("Drives")
                    color: win.t.sideMuted
                    font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }

                // Each drive: its name, how full, and what it is
                Repeater {
                    id: drives
                    model: Disk.drives
                    delegate: Rectangle {
                        id: driveRow
                        required property var modelData
                        readonly property bool on: modelData.mount === Disk.drive
                        readonly property real used: modelData.total ? (modelData.total - modelData.free) / modelData.total : 0
                        readonly property color ink: on ? win.t.selText : win.t.sideText
                        readonly property color flat: on ? win.t.selBg : (driveMouse.containsMouse || activeFocus ? win.t.sideHover : "transparent")
                        visible: win.tab === "space"
                        width: sideColumn.width
                        height: driveColumn.implicitHeight + 18
                        radius: win.t.appRadius > 0 ? 8 : 0
                        gradient: Gradient {
                            GradientStop { position: 0; color: driveRow.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : driveRow.flat }
                            GradientStop { position: 1; color: driveRow.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : driveRow.flat }
                        }
                        activeFocusOnTab: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                        Keys.onReturnPressed: Disk.drive = modelData.mount
                        Keys.onSpacePressed: Disk.drive = modelData.mount
                        PathIcon {
                            id: driveIcon
                            x: 11; y: 11
                            size: 18; lineWidth: 1.8
                            path: driveRow.modelData.root ? "M3 13h18v6H3z M5 13l2-7h10l2 7 M17 16h.01"
                                                          : "M8 3h8v6H8z M6 9h12v12H6z M10 5v2 M14 5v2"
                            color: driveRow.on ? win.t.selIcon : driveRow.ink
                        }
                        Column {
                            id: driveColumn
                            x: 39; y: 9
                            width: parent.width - x - 10
                            spacing: 4
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: driveRow.modelData.label
                                color: driveRow.ink
                                font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            // How full, as Files' sidebar shows its drives
                            Rectangle {
                                width: parent.width; height: 5
                                radius: win.c.square ? 0 : 2.5
                                readonly property color base: driveRow.on && Qt.color(win.t.selBg).a > 0.9 ? win.t.selText : win.t.sideText
                                color: win.c.mono ? "transparent" : Qt.rgba(Qt.color(base).r, Qt.color(base).g, Qt.color(base).b, 0.16)
                                border.width: win.c.mono ? 1 : 0; border.color: driveRow.ink
                                Rectangle {
                                    width: Math.max(parent.height, parent.width * driveRow.used); height: parent.height; radius: parent.radius
                                    color: win.c.mono || (driveRow.on && Qt.color(win.t.selBg).a > 0.9) ? driveRow.ink
                                         : (driveRow.used > 0.9 ? win.t.warnDot : win.t.accent)
                                }
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: driveRow.modelData.total
                                      ? qsTr("%1 free").arg(win.human(driveRow.modelData.free)) + " · " + driveRow.modelData.note
                                      : driveRow.modelData.note
                                color: driveRow.ink
                                opacity: 0.8
                                font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            // Its health, in a word or two
                            Rectangle {
                                readonly property var h: driveRow.modelData.health || ({})
                                visible: h.pill !== undefined
                                width: healthRow.implicitWidth + 14; height: 20
                                radius: win.c.square ? 0 : 10
                                color: win.c.mono ? "transparent" : (driveRow.on && Qt.color(win.t.selBg).a > 0.9 ? Qt.rgba(1, 1, 1, 0.92) : win.toneSoft(h.tone))
                                border.width: win.c.mono ? 1 : 0; border.color: driveRow.ink
                                Row {
                                    id: healthRow
                                    x: 7; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    PathIcon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: 10; lineWidth: 2.6; color: win.toneInk(parent.parent.h.tone)
                                        path: parent.parent.h.tone === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : parent.parent.h.tone === "none" ? "M6 12h12" : "M12 4l9 16H3z M12 10v4 M12 17h.01"
                                    }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: parent.parent.h.pill || ""; color: win.toneInk(parent.parent.h.tone); font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                }
                            }
                        }
                        MouseArea { id: driveMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Disk.drive = driveRow.modelData.mount }
                    }
                }

                // Parts: the disks inside, then the ones plugged in, each drawn small
                Repeater {
                    model: win.tab === "parts" ? [{ h: qsTr("Inside this computer"), list: Parts.disks.filter(d => !d.removable) },
                                                  { h: qsTr("Plugged in"), list: Parts.disks.filter(d => d.removable) }] : []
                    delegate: Column {
                        id: sect
                        required property var modelData
                        visible: modelData.list.length > 0
                        width: sideColumn.width
                        spacing: 4
                        Text {
                            leftPadding: 8; topPadding: 12; bottomPadding: 2
                            text: sect.modelData.h
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Repeater {
                            model: sect.modelData.list
                            delegate: Rectangle {
                                id: diskRow
                                required property var modelData
                                readonly property bool on: modelData.path === win.partsDisk.path
                                readonly property color ink: on ? win.t.selText : win.t.sideText
                                readonly property color flat: on ? win.t.selBg : (diskMouse.containsMouse || activeFocus ? win.t.sideHover : "transparent")
                                width: sideColumn.width
                                height: diskCol.implicitHeight + 18
                                radius: win.t.appRadius > 0 ? 8 : 0
                                gradient: Gradient {
                                    GradientStop { position: 0; color: diskRow.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : diskRow.flat }
                                    GradientStop { position: 1; color: diskRow.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : diskRow.flat }
                                }
                                activeFocusOnTab: true
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.title
                                Accessible.checked: on
                                Keys.onReturnPressed: win.partsPath = modelData.path
                                Keys.onSpacePressed: win.partsPath = modelData.path
                                PathIcon {
                                    x: 11; y: 11
                                    size: 18; lineWidth: 1.8
                                    path: win.glyphPath(diskRow.modelData.glyph)
                                    color: diskRow.on ? win.t.selIcon : diskRow.ink
                                }
                                Column {
                                    id: diskCol
                                    x: 39; y: 9
                                    width: parent.width - x - 10
                                    spacing: 5
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: diskRow.modelData.title + " · " + diskRow.modelData.sizeText
                                        color: diskRow.ink
                                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                    }
                                    // Its parts, small
                                    Row {
                                        id: mini
                                        width: parent.width; height: 6
                                        spacing: 1
                                        readonly property var segs: diskRow.modelData.segments || []
                                        readonly property real all: segs.reduce((a, s) => a + s.size, 0) || 1
                                        Repeater {
                                            model: mini.segs
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: Math.max(3, (mini.width - (mini.segs.length - 1)) * modelData.size / mini.all)
                                                height: 6
                                                color: modelData.kind === "gap" ? Qt.rgba(Qt.color(diskRow.ink).r, Qt.color(diskRow.ink).g, Qt.color(diskRow.ink).b, 0.16)
                                                                                : PJ.colors(modelData.cls, win.t, win.c).bg
                                                border.width: win.c.mono ? 1 : 0; border.color: diskRow.ink
                                            }
                                        }
                                    }
                                    Text {
                                        width: parent.width; wrapMode: Text.Wrap
                                        visible: text !== ""
                                        text: diskRow.modelData.sub || ""
                                        color: diskRow.ink; opacity: 0.8
                                        font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                    Rectangle {
                                        visible: (diskRow.modelData.tagText || "") !== ""
                                        width: tagText.implicitWidth + 14; height: 20
                                        radius: win.c.square ? 0 : 10
                                        readonly property color tone: diskRow.modelData.tagKind === "new" ? win.c.ok : win.t.sideText
                                        color: win.c.mono ? "transparent" : (diskRow.on && Qt.color(win.t.selBg).a > 0.9 ? Qt.rgba(1, 1, 1, 0.92) : Qt.rgba(tone.r, tone.g, tone.b, 0.14))
                                        border.width: win.c.mono ? 1 : 0; border.color: diskRow.ink
                                        Text {
                                            id: tagText
                                            anchors.centerIn: parent
                                            text: diskRow.modelData.tagText || ""
                                            color: win.c.mono ? diskRow.ink : (diskRow.on && Qt.color(win.t.selBg).a > 0.9 ? "#1F2937" : (diskRow.modelData.tagKind === "new" ? win.c.ok : diskRow.ink))
                                            font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                                        }
                                    }
                                }
                                MouseArea { id: diskMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.partsPath = diskRow.modelData.path }
                            }
                        }
                    }
                }
                Text {
                    visible: win.tab === "parts" && Parts.lookError !== ""
                    width: parent.width; leftPadding: 8; rightPadding: 8; topPadding: 12
                    wrapMode: Text.Wrap
                    text: Parts.lookError
                    color: win.t.sideText
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // Parts: when the disks were looked at; and again
            Column {
                visible: win.tab === "parts"
                anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                x: 18; width: parent.width - 36
                spacing: 10
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: Parts.looking ? qsTr("Looking at the disks…") : (Parts.lookedAt ? qsTr("Looked at %1").arg(Parts.lookedAt) : "")
                    color: win.t.sideMuted
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                PushButton {
                    id: lookAgain
                    property string command: "refresh"; width: parent.width; text: qsTr("Look again"); enabled: !Parts.looking && !Parts.job.running; onClicked: win.run(command)
                    HoverHandler { id: lookAgainHover }
                    HoverTip { target: lookAgain; hovered: lookAgainHover.hovered; commands: commands; command: lookAgain.command; text: lookAgain.text }   // (F5)
                }
            }

            // Scanning: how far, or when; and again
            Column {
                visible: win.tab === "space"
                anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                x: 18; width: parent.width - 36
                spacing: 10
                Row {
                    width: parent.width
                    spacing: 8
                    // Busy: three dots going round
                    Row {
                        id: busyDots
                        visible: Disk.scanning
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: 3
                            delegate: Rectangle {
                                required property int index
                                width: 5; height: 5; radius: win.c.square ? 0 : 2.5
                                color: win.c.mono ? win.t.sideText : win.t.accent
                                opacity: (dotTimer.step % 3) === index ? 1 : 0.3
                            }
                        }
                        Timer { id: dotTimer; property int step: 0; interval: 260; repeat: true; running: busyDots.visible && !Theme.reduceMotion; onTriggered: step++ }
                    }
                    Text {
                        width: parent.width - (busyDots.visible ? busyDots.width + 8 : 0)
                        wrapMode: Text.Wrap
                        text: Disk.scanning ? qsTr("Looking… %1 items so far").arg(Disk.scanned.toLocaleString(Qt.locale(), "f", 0))
                                            : (Disk.lastScan ? qsTr("Looked at %1").arg(Disk.lastScan) : "")
                        color: win.t.sideMuted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                PushButton {
                    id: rescan; property string command: "refresh"; width: parent.width; text: qsTr("Scan again"); enabled: !Disk.scanning; onClicked: win.run(command)
                    HoverHandler { id: rescanHover }
                    HoverTip { target: rescan; hovered: rescanHover.hovered; commands: commands; command: rescan.command; text: rescan.text }   // (F5)
                }
            }
        }

        // ---- the chosen drive ----
        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

        // Space | Parts
        Segmented {
            id: tabs
            z: 5
            anchors.right: parent.right; anchors.rightMargin: 26
            y: 24
            options: [{ label: qsTr("Space", "the view of what takes up a drive, beside Parts (not the key)"), value: "space" }, { label: qsTr("Parts"), value: "parts" }]
            current: win.tab
            onPicked: (v) => win.run(v === "parts" ? "showParts" : "showSpace")
        }
        PartsView {
            id: partsView
            visible: win.tab === "parts" && !!win.partsDisk.path
            anchors.fill: parent
            disk: win.partsDisk
            onCommandAsked: (id) => win.run(id)
            onEraseAsked: (d) => eraseDialog.open(d)
            onRestartAsked: (d) => confirmDialog.ask(qsTr("Restart from the Zirah USB stick?"),
                                                    qsTr("Save your work first: the computer restarts now, once, from the stick. Next time it starts from this disk again."),
                                                    qsTr("Restart"), () => Parts.restartToStick(d.path))
        }

        // Parts before there's a disk to show: looking (an administrator's password first), or why not
        Column {
            visible: win.tab === "parts" && !win.partsDisk.path
            anchors.centerIn: parent
            width: Math.min(parent.width - 80, 420)
            spacing: 12
            PathIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                size: 44; lineWidth: 1.6
                color: Parts.lookError !== "" ? win.c.danger : win.c.accent
                path: "M3 6h18v12H3z M7 10h6 M7 14h3 M16.5 12h.01"
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: Parts.lookError !== "" ? qsTr("Couldn’t look at the disks") : qsTr("Looking at the disks…")
                color: win.c.text
                font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.2
                text: Parts.lookError !== "" ? Parts.lookError
                      : qsTr("Seeing every part of every disk, and what’s on it, needs an administrator’s password. Nothing changes.")
                color: win.c.muted
                font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            PushButton {
                id: lookAgainToo
                property string command: "refresh"
                visible: Parts.lookError !== "" && !Parts.looking
                anchors.horizontalCenter: parent.horizontalCenter
                primary: true
                text: qsTr("Look again")
                onClicked: win.run(command)
                HoverHandler { id: lookAgainTooHover }
                HoverTip { target: lookAgainToo; hovered: lookAgainTooHover.hovered; commands: commands; command: lookAgainToo.command; text: lookAgainToo.text }   // (F5)
            }
        }

        Flickable {
            id: flick
            visible: win.tab === "space"
            anchors.fill: parent
            clip: true
            contentHeight: page.height + 48
            boundsBehavior: Flickable.StopAtBounds
            interactive: false
            WheelHandler {
                // Qt on Wayland reports every wheel as a touchpad's
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => {
                    const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                    flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
                }
            }

            Column {
                id: page
                x: 26; y: 22
                width: flick.width - 52
                spacing: 18

                // The drive, and how full it is
                Column {
                    width: parent.width
                    spacing: 10
                    Item {
                        width: parent.width; height: headCol.height
                        Column {
                            id: headCol
                            width: parent.width - tabs.width - 16
                            spacing: 2
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: win.drive.label || ""
                                color: win.c.text
                                font.family: win.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Row {
                                spacing: 8
                                Text {
                                    id: usedText
                                    text: qsTr("%1 used").arg(win.drive.total ? win.human(win.drive.total - win.drive.free) : "")
                                    color: win.c.text
                                    font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                                }
                                Text {
                                    anchors.baseline: usedText.baseline
                                    text: win.drive.total ? qsTr("of %1 · %2 free").arg(win.human(win.drive.total)).arg(win.human(win.drive.free)) : ""
                                    color: win.c.muted
                                    font.family: win.t.font; font.pixelSize: Theme.fs(13)
                                }
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width; height: 22
                        radius: win.c.square ? 0 : 6
                        color: win.c.segBg
                        border.width: 1; border.color: win.c.mono ? win.c.text : win.c.divider
                        clip: true
                        Row {
                            x: 1; y: 1; height: parent.height - 2
                            Repeater {
                                model: Disk.overall
                                delegate: Rectangle {
                                    required property var modelData
                                    width: (page.width - 2) * modelData.share
                                    height: parent.height
                                    color: win.overallColor(modelData.hue)
                                }
                            }
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 18
                        Repeater {
                            model: Disk.overall
                            delegate: Row {
                                required property var modelData
                                spacing: 6
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: win.c.square ? 0 : 3; color: win.overallColor(modelData.hue); border.width: 1; border.color: win.c.mono ? win.c.text : win.c.divider }
                                Text { text: modelData.label; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
                                Text { text: modelData.text; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }

                // A disk that needs care: what it found, what to do, and how it's going week by week
                Rectangle {
                    id: careCard
                    visible: win.needsCare
                    width: parent.width
                    height: Math.max(careTexts.implicitHeight, 84) + 28
                    radius: win.c.square ? 0 : 10
                    color: win.c.mono ? win.c.bg : win.toneSoft(win.health.tone)
                    border.width: 1
                    border.color: win.c.mono ? win.c.text : Qt.rgba(Qt.color(win.toneInk(win.health.tone)).r, Qt.color(win.toneInk(win.health.tone)).g, Qt.color(win.toneInk(win.health.tone)).b, 0.4)
                    // The disk, drawn: a platter with its bad spots and the arm
                    Rectangle {
                        id: careArt
                        x: 16; anchors.verticalCenter: parent.verticalCenter
                        width: 70; height: 56; radius: win.c.square ? 0 : 8
                        color: win.c.mono ? win.c.bg : (win.t.dark ? Qt.rgba(1, 1, 1, 0.08) : "#F1F5F9")
                        border.width: 1.5; border.color: win.c.mono ? win.c.text : "#64748B"
                        Rectangle { x: 10; y: 7; width: 42; height: 42; radius: 21; color: "transparent"; border.width: 1.5; border.color: win.c.mono ? win.c.text : "#64748B" }
                        Rectangle { x: 28; y: 25; width: 6; height: 6; radius: 3; color: win.c.mono ? win.c.text : "#64748B" }
                        Repeater {
                            model: [[16, 16], [40, 12], [18, 36], [42, 34], [30, 42]]
                            delegate: Rectangle { required property var modelData; x: modelData[0]; y: modelData[1]; width: 4; height: 4; radius: 2; color: win.c.mono ? win.c.text : win.c.bad }
                        }
                        PathIcon { x: 34; y: 4; size: 30; lineWidth: 2; color: win.c.mono ? win.c.text : "#475569"; path: "M20 3 L9 17" }
                    }
                    Column {
                        id: careTexts
                        anchors.left: careArt.right; anchors.leftMargin: 16
                        anchors.right: careChart.visible ? careChart.left : parent.right; anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: win.health.tone === "bad" ? qsTr("%1: back up now").arg(win.health.title || "") : (win.health.pill || "") + ": " + qsTr("copy off what you need")
                            color: win.toneInk(win.health.tone)
                            font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: (win.health.text || "") + (win.drive.root ? "" : " " + qsTr("Don’t keep the only copy of anything here."))
                            color: win.c.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Row {
                            spacing: 14
                            PushButton {
                                property string command: "backUpNow"
                                visible: win.drive.root === true
                                text: qsTr("Back up now")
                                primary: win.health.tone === "bad"
                                onClicked: win.run(command)
                            }
                            PushButton {
                                property string command: "copyToComputer"
                                visible: win.drive.root !== true
                                text: qsTr("Copy to this computer…")
                                onClicked: win.run(command)
                            }
                            Text {
                                property string command: "healthDetails"
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Details in Hardware")
                                color: win.c.mono ? win.c.text : win.t.accent
                                font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                font.underline: win.c.mono || detailsMouse.containsMouse
                                Accessible.role: Accessible.Link; Accessible.name: text
                                MouseArea { id: detailsMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                            }
                        }
                    }
                    // Bad blocks (or read errors), week by week
                    Item {
                        id: careChart
                        readonly property var weeks: win.health.weeks || []
                        readonly property real peak: Math.max(1, ...weeks)
                        visible: weeks.length > 0 && careCard.width > 640
                        anchors.right: parent.right; anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 160; height: 76
                        Accessible.role: Accessible.Graphic
                        Accessible.name: chartTitle.text + ": " + weeks.join(", ")
                        Text { id: chartTitle; text: win.health.weeksOf === "bad" ? qsTr("Bad blocks, by week") : qsTr("Read errors, by week"); color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5) }
                        Row {
                            y: 18; height: 42
                            spacing: 4
                            Repeater {
                                model: careChart.weeks
                                delegate: Item {
                                    required property var modelData
                                    required property int index
                                    width: (careChart.width - 7 * 4) / 8; height: parent.height
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: Math.max(2, parent.height * modelData / careChart.peak)
                                        radius: win.c.square ? 0 : 1.5
                                        color: win.c.mono ? win.c.text : index === careChart.weeks.length - 1 || modelData >= careChart.peak * 0.6 ? "#F59E0B" : (win.t.dark ? Qt.rgba(1, 1, 1, 0.3) : "#CBD5E1")
                                    }
                                }
                            }
                        }
                        Text { y: 64; text: qsTr("8 weeks ago"); color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10) }
                        Text { y: 64; anchors.right: parent.right; text: qsTr("this week"); color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }

                // The map, and the largest things
                Item {
                    width: parent.width
                    height: Math.max(mapColumn.height, largest.height)
                    Column {
                        id: mapColumn
                        width: parent.width - largest.width - 16
                        spacing: 8
                        Row {
                            spacing: 4
                            height: 28
                            PushButton {
                                id: upButton
                                property string command: "up"
                                width: 28; implicitHeight: 28; padding: 0
                                text: "↑"
                                enabled: win.path.length > 0
                                Accessible.name: qsTr("Up one folder")
                                onClicked: win.run(command)
                                HoverHandler { id: upHover }
                                HoverTip { target: upButton; hovered: upHover.hovered; commands: commands; command: upButton.command }
                            }
                            // The folders down to here; a deep path keeps its end in view, its start cut
                            Item {
                                width: mapColumn.width - upButton.width - 4
                                height: 28
                                clip: true
                                Row {
                                    x: Math.min(0, parent.width - width)
                                    height: 28
                                    spacing: 4
                                    Repeater {
                                        model: [Disk.rootName].concat(win.path)
                                        delegate: Row {
                                            id: crumb
                                            required property string modelData
                                            required property int index
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 4
                                            Text {
                                                visible: crumb.index > 0
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: "›"; color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                                            }
                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                leftPadding: 4; rightPadding: 4
                                                text: crumb.modelData
                                                color: crumb.index === win.path.length ? win.c.text : win.c.muted
                                                font.family: win.t.font; font.pixelSize: Theme.fs(13)
                                                font.weight: crumb.index === win.path.length ? Font.DemiBold : Font.Normal
                                                MouseArea { anchors.fill: parent; onClicked: win.path = win.path.slice(0, crumb.index) }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Treemap {
                            width: parent.width; height: 400
                            items: win.here
                            colorFor: (i) => win.colorAt(i, win.here[i])
                            onOpened: (item) => win.path = win.path.concat([item.name])
                            Text {
                                visible: Disk.scanning && win.here.length === 0
                                anchors.centerIn: parent
                                text: qsTr("Looking at what's here…")
                                color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                            }
                        }
                        Row {
                            spacing: 10
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                // (beside Show in Files, on two lines when narrow)
                                width: Math.max(0, Math.min(implicitWidth, mapColumn.width - showButton.width - 10))
                                wrapMode: Text.Wrap
                                text: qsTr("Bigger boxes take more space. Click a folder to look inside.")
                                color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                            }
                            PushButton {
                                id: showButton
                                property string command: "showInFiles"
                                implicitHeight: 26; fontSize: 12
                                text: qsTr("Show in Files")
                                onClicked: win.run(command)
                            }
                        }
                    }
                    Card {
                        id: largest
                        anchors.right: parent.right
                        width: Math.min(320, page.width * 0.34)
                        Item {
                            width: parent.width; height: 38
                            Text {
                                x: 14; width: parent.width - 28; anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                text: qsTr("Largest in %1").arg(win.path.length ? win.path[win.path.length - 1] : Disk.rootName)
                                color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
                        }
                        Repeater {
                            model: win.here.slice(0, 12)
                            delegate: Rectangle {
                                id: big
                                required property var modelData
                                required property int index
                                width: largest.width; height: 40
                                color: mouse.containsMouse && modelData.dir ? win.c.hover : "transparent"
                                Rectangle { x: 14; anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: win.c.square ? 0 : 3; color: win.colorAt(big.index, big.modelData).bg; border.width: 1; border.color: win.c.mono ? win.c.text : win.c.divider }
                                Column {
                                    x: 34; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 34 - 90
                                    spacing: 4
                                    Text { width: parent.width; elide: Text.ElideMiddle; text: big.modelData.name; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
                                    Rectangle {
                                        width: parent.width; height: 5; radius: win.c.square ? 0 : 2.5; color: win.c.segBg
                                        border.width: win.c.mono ? 1 : 0; border.color: win.c.text
                                        Rectangle { width: Math.max(parent.height, parent.width * big.modelData.size / Math.max(1, win.here[0].size)); height: parent.height; radius: parent.radius; color: win.c.mono ? win.c.text : win.colorAt(big.index, big.modelData).bg }
                                    }
                                }
                                Text { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; text: big.modelData.sizeText; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: if (big.modelData.dir) win.path = win.path.concat([big.modelData.name]) }
                            }
                        }
                        Item { width: 1; height: 6 }
                    }
                }

                // Ways to free space
                Card {
                    visible: Disk.tips.length > 0
                    width: parent.width
                    Item {
                        width: parent.width; height: 38
                        Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Free up space"); color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
                    }
                    Repeater {
                        model: Disk.tips
                        delegate: Column {
                            id: tip
                            required property var modelData
                            required property int index
                            width: page.width
                            SettingRow {
                                title: tip.modelData.title
                                subtitle: tip.modelData.detail
                                divider: tip.index < Disk.tips.length - 1 || (tip.modelData.id === "build" && win.showBuild)
                                Row {
                                    spacing: 14
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: tip.modelData.size; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                    PushButton {
                                        property string command: win.tipCommands[tip.modelData.id] || ""
                                        visible: tip.modelData.action !== ""
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: tip.modelData.id === "build" && win.showBuild ? qsTr("Hide") : tip.modelData.action
                                        onClicked: command !== "" ? win.run(command) : win.act(tip.modelData)
                                    }
                                }
                            }
                            Repeater {
                                model: tip.modelData.id === "build" && win.showBuild ? tip.modelData.folders : []
                                delegate: SettingRow {
                                    required property var modelData
                                    title: modelData.path.replace(/^\/home\/[^/]+/, "~")
                                    subtitle: modelData.sizeText
                                    PushButton { implicitHeight: 26; fontSize: 12; text: qsTr("Show in Files"); onClicked: Disk.showInFiles(modelData.path) }
                                }
                            }
                        }
                    }
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: 2; height: parent.height - 4 }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 50
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 24
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
        EraseDialog { id: eraseDialog; cornerRadius: win.radius; onErasing: (kind, name) => partsView.eraseStarted(kind, name) }
        ConfirmDialog { id: confirmDialog }
    }

    // Sizes as Files shows them (powers of 1000)
    function human(bytes) {
        if (!bytes) return "0 B"
        const units = ["B", "kB", "MB", "GB", "TB"]
        let v = bytes, u = 0
        while (v >= 1000 && u < units.length - 1) { v /= 1000; ++u }
        return (v < 10 && u > 0 ? v.toFixed(1) : Math.round(v)) + " " + units[u]
    }
}
