import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Downloads

// Zirah Downloads, as on the design's board, in the window USB Maker draws:
// the theme's backdrop with three floating panels. At the left the lists,
// the speed limit, hours and settings, and what Downloads is waiting on; in
// the middle what's happening (Add links, Pause all) and the downloads; at
// the right the chosen one's pieces and details. Closing the window leaves
// downloads going; the dock shows their progress.
Window {
    id: win
    width: 1180; height: 720
    // (the list between the sidebar and the details keeps room for a row's name,
    // bar and speed; at 960, a small screen at 150 %, the details are 20 narrower)
    minimumWidth: 960; minimumHeight: 520
    visible: Downloads.windowShown
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Downloads")
    onVisibleChanged: if (!visible) Downloads.windowShown = false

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
    readonly property bool mono: t.style === "mono"
    readonly property var counts: Downloads.counts
    property string sheet: ""          // "", "add", "settings"

    // Words and bars in a tone that reads on this theme's page
    function tone(name) {
        const dark = Theme.dark
        switch (name) {
        case "ok": return mono ? c.text : (dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35))
        case "warn": return mono ? c.text : (dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6))
        case "bad": return mono ? c.text : (dark ? Qt.lighter(c.bad, 1.3) : c.bad)
        case "accent": return mono ? c.text : (dark ? Qt.lighter(c.accent, 1.2) : Qt.darker(c.accent, 1.08))
        case "runFill": return mono ? c.text : c.accent
        case "warnFill": return mono ? c.text : c.warn
        case "okFill": return mono ? c.text : c.ok
        case "muted": return c.muted
        default: return c.text
        }
    }

    function openSheet(name) {
        if (name === "add") addSheet.reset()
        sheet = name
        if (name === "add") addSheet.focusLinks()
    }

    Connections {
        target: Downloads
        function onShowRequested(links) {
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise()
            win.requestActivate()
            if (links.length > 0) {
                win.openSheet("add")
                addSheet.setLinks(links.join("\n"))
            }
        }
    }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // The per-download ones act on the chosen download (the Details pane's); the
    // first row is chosen by itself, so none is chosen only in an empty list
    CommandList {
        id: commands
        window: win
        appName: qsTr("Downloads")
        helpAbout: "app:org.zirah.Downloads"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "download", title: qsTr("Download"), icon: "M12 4v11 M7 10l5 5 5-5 M5 20h14" }]
        entries: () => {
            const d = Downloads.selected
            const has = !!d && d.id !== undefined
            const pick = qsTr("Choose a download first")
            const why = (text) => has ? text : pick
            const group = Downloads.list.group
            const ready = win.sheet === "add" ? addSheet.ready : 0
            return [
                { id: "addLinks", menu: "file", label: qsTr("Add Links…"), shortcut: "Ctrl+N", words: qsTr("new url address download") },
                { id: "addChecked", menu: "file",
                  label: ready > 1 ? qsTr("Download %1 Files").arg(ready) : ready === 1 ? qsTr("Download 1 File") : qsTr("Download the Added Links"),
                  shortcut: "Ctrl+Return", enabled: ready > 0,
                  reason: win.sheet === "add" ? qsTr("No link is ready yet") : qsTr("Add links first"), words: qsTr("start") },
                { separator: true, menu: "file" },
                { id: "openFile", menu: "file", label: qsTr("Open"), enabled: has && d.done, reason: why(qsTr("It hasn’t finished yet")),
                  words: qsTr("run launch") },
                { id: "showInFiles", menu: "file", label: qsTr("Show in Files"), enabled: has && (d.done || d.watchingNow),
                  reason: why(qsTr("It hasn’t finished yet")), words: qsTr("folder reveal where") },

                commands.std("paste", { label: qsTr("Paste Links"), enabled: win.sheet === "", reason: qsTr("Close the sheet first"),
                                        words: qsTr("clipboard url address") }),
                { id: "copyLink", menu: "edit", label: qsTr("Copy Link"), enabled: has && d.hasLink,
                  reason: why(qsTr("This one has no link")), words: qsTr("clipboard url address") },
                { separator: true, menu: "edit" },
                commands.std("preferences", { words: qsTr("preferences options speed limit hours schedule folder") }),

                { id: "group:all", menu: "view", label: qsTr("All Downloads"), checked: group === "all" },
                { id: "group:downloading", menu: "view", label: qsTr("Downloading"), checked: group === "downloading" },
                { id: "group:waiting", menu: "view", label: qsTr("Waiting"), checked: group === "waiting", words: qsTr("queued paused") },
                { id: "group:finished", menu: "view", label: qsTr("Finished"), checked: group === "finished", words: qsTr("done complete") },
                { id: "group:problem", menu: "view", label: qsTr("Needs You"), checked: group === "problem",
                  words: qsTr("failed problem error checksum") },

                { id: "pause", menu: "download", label: qsTr("Pause"), enabled: has && d.canPause, reason: why(qsTr("It isn’t downloading")),
                  words: qsTr("stop hold") },
                { id: "resume", menu: "download", label: qsTr("Resume"), enabled: has && d.canResume, reason: why(qsTr("It isn’t paused")),
                  words: qsTr("continue carry on") },
                { id: "startNow", menu: "download", label: qsTr("Start Now"), enabled: has && d.canStart,
                  reason: why(qsTr("It isn’t waiting for its turn or the set hours")), words: qsTr("begin queue") },
                { id: "cancel", menu: "download", label: qsTr("Cancel Download"), enabled: has && (d.canPause || d.canResume),
                  reason: why(qsTr("It isn’t downloading")), words: qsTr("stop abort") },
                { id: "retry", menu: "download", label: has && d.mismatch ? qsTr("Download Again") : qsTr("Try Again"),
                  enabled: has && (d.failed || d.mismatch) && d.canRetry,
                  reason: why(has && d.watched ? qsTr("%1 downloads it itself").arg(d.appName || "") : qsTr("Only a download that stopped or didn’t match")),
                  words: qsTr("retry restart") },
                { id: "checksum", menu: "download", label: qsTr("Check with a Checksum…"), enabled: has && d.needsChecksum,
                  reason: why(qsTr("It has a checksum already")), words: qsTr("sha256 sha512 hash verify") },
                { id: "keepAnyway", menu: "download", label: qsTr("Keep It Anyway…"), enabled: has && d.mismatch,
                  reason: why(qsTr("Only a file that didn’t match its checksum")), words: qsTr("checksum mismatch unlock") },
                { separator: true, menu: "download" },
                { id: "pauseAll", menu: "download", label: qsTr("Pause All"), enabled: Downloads.anythingToPause,
                  reason: qsTr("Nothing is downloading"), words: qsTr("stop everything") },
                { id: "resumeAll", menu: "download", label: qsTr("Resume All"), enabled: Downloads.anythingPaused,
                  reason: qsTr("Nothing is paused"), words: qsTr("continue everything") },
                { id: "downloadAnyway", menu: "download", label: qsTr("Download Anyway"), enabled: (Downloads.banner.action || "") !== "",
                  reason: qsTr("Nothing waits for a network that isn’t metered"), words: qsTr("metered mobile data hotspot") },
                { separator: true, menu: "download" },
                { id: "remove", menu: "download", label: qsTr("Remove from List"), enabled: has && (d.done || d.failed),
                  reason: why(qsTr("Only a finished or stopped download")), words: qsTr("forget delete") },
                { id: "deleteFile", menu: "download", label: qsTr("Delete File"), enabled: has && d.mismatch,
                  reason: why(qsTr("Only a file that didn’t match its checksum")), words: qsTr("remove erase") },
                { id: "clearFinished", menu: "download", label: qsTr("Clear Finished"), enabled: (win.counts.finished || 0) > 0,
                  reason: qsTr("Nothing has finished"), words: qsTr("remove forget done list") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        if (id.startsWith("group:")) { Downloads.list.group = id.slice(6); return }
        const d = Downloads.selected
        const one = d && d.id !== undefined ? d.id : ""
        switch (id) {
        case "addLinks": openSheet("add"); break
        case "addChecked": if (sheet === "add") addSheet.add(); break
        case "paste": openSheet("add"); addSheet.pasteLinks(); break
        case "preferences": openSheet("settings"); break
        case "pauseAll": Downloads.pauseAll(); break
        case "resumeAll": Downloads.resumeAll(); break
        case "downloadAnyway": Downloads.downloadAnyway(); break
        case "clearFinished": Downloads.clearFinished(); break
        }
        if (one === "") return
        switch (id) {
        case "openFile": Downloads.openFile(one); break
        case "showInFiles": Downloads.showInFiles(one); break
        case "copyLink": Downloads.copyLink(one); break
        case "pause": Downloads.pause(one); break
        case "resume": Downloads.resume(one); break
        case "startNow": Downloads.startNow(one); break
        case "cancel": case "remove": Downloads.remove(one, false); break
        case "retry": Downloads.retry(one); break
        case "deleteFile": Downloads.remove(one, true); break
        case "keepAnyway": details.askKeep(); break
        case "checksum": details.focusChecksum(); break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["Ctrl+N", "Ctrl+L"]; onActivated: win.run("addLinks") }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.run("preferences") }
    // (Esc with the menu card open closes the card, not the sheet)
    Shortcut { sequence: "Escape"; enabled: win.sheet !== "" && !commands.shown; onActivated: win.sheet = "" }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: win.sheet === ""
        onActivated: win.run("paste")
    }

    readonly property var groups: [
        { key: "all", label: qsTr("All"), title: qsTr("All downloads"), glyph: "all" },
        { key: "downloading", label: qsTr("Downloading"), title: qsTr("Downloading"), glyph: "down" },
        { key: "waiting", label: qsTr("Waiting"), title: qsTr("Waiting"), glyph: "clock" },
        { key: "finished", label: qsTr("Finished"), title: qsTr("Finished"), glyph: "check" },
        { key: "problem", label: qsTr("Needs you"), title: qsTr("Needs you"), glyph: "warn" }
    ]

    // A row in the sidebar: an icon, a label, and on the right a count or a value
    component SideRow: Rectangle {
        id: sideRow
        property bool on: false
        property string glyph: ""
        property string label: ""
        property string value: ""
        property string command: ""      // a command with keys: its tip names them
        signal activated()
        readonly property var t: Theme.t
        readonly property color ink: on ? t.selText : t.sideText
        readonly property color flat: on ? t.selBg : (rowMouse.containsMouse || activeFocus ? t.sideHover : "transparent")
        width: parent ? parent.width : 0; height: 32
        radius: Theme.c.itemRadius
        gradient: Gradient {
            GradientStop { position: 0; color: sideRow.on && sideRow.t.selGrad.length === 2 ? sideRow.t.selGrad[0] : sideRow.flat }
            GradientStop { position: 1; color: sideRow.on && sideRow.t.selGrad.length === 2 ? sideRow.t.selGrad[1] : sideRow.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label + (value !== "" ? ", " + value : "")
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; name: sideRow.glyph; size: 16; lineWidth: 2; color: sideRow.on ? sideRow.t.selIcon : sideRow.ink }
        Text {
            x: 36; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - valueText.width - 14
            elide: Text.ElideRight
            text: sideRow.label; color: sideRow.ink
            font.family: sideRow.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
        }
        Text {
            id: valueText
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            text: sideRow.value
            color: sideRow.on ? sideRow.t.selText : sideRow.t.sideMuted
            font.family: sideRow.t.font; font.pixelSize: Theme.fs(12)
        }
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sideRow.activated() }
        HoverTip { target: sideRow; hovered: rowMouse.containsMouse && sideRow.command !== ""; command: sideRow.command }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // lists, the downloads and the chosen one floating on it as panels
        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            commands: commands
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- Sidebar ----
        Panel {
            id: sidebar
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 228
            height: frame.height - y - frame.gap
            Column {
                id: sideColumn
                x: 10; y: 14
                width: parent.width - 20
                spacing: 2

                // Who this is, as USB Maker's sidebar starts
                Item {
                    width: parent.width; height: 58
                    AppIcon {
                        id: appMark
                        x: 4; anchors.verticalCenter: parent.verticalCenter
                        appId: "org.zirah.Downloads"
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
                            text: qsTr("Downloads")
                            color: win.t.sideText
                            font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: qsTr("Big files, fetched safely")
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Item { width: 1; height: 8 }

                Repeater {
                    model: win.groups
                    delegate: Rectangle {
                        id: entry
                        required property var modelData
                        readonly property bool on: Downloads.list.group === modelData.key
                        readonly property int n: win.counts[modelData.key] || 0
                        readonly property bool alert: modelData.key === "problem" && n > 0
                        readonly property color ink: on ? win.t.selText : win.t.sideText
                        readonly property color flat: on ? win.t.selBg : (entryMouse.containsMouse ? win.t.sideHover : "transparent")
                        width: parent.width; height: 34
                        radius: win.c.itemRadius
                        gradient: Gradient {
                            GradientStop { position: 0; color: entry.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : entry.flat }
                            GradientStop { position: 1; color: entry.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : entry.flat }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label + ", " + n
                        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; name: entry.modelData.glyph; size: 16; color: entry.on ? win.t.selIcon : entry.ink }
                        Text {
                            x: 36; anchors.verticalCenter: parent.verticalCenter
                            text: entry.modelData.label; color: entry.ink
                            font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        }
                        Rectangle {
                            visible: entry.n > 0 || entry.modelData.key === "all"
                            anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(20, countText.implicitWidth + 12); height: 18
                            radius: win.c.square ? 0 : 9
                            color: entry.alert ? (win.mono ? win.c.text : win.c.bad)
                                               : Qt.rgba(Qt.color(entry.ink).r, Qt.color(entry.ink).g, Qt.color(entry.ink).b, win.mono ? 0 : 0.14)
                            border.width: win.mono && !entry.alert ? 1 : 0
                            border.color: entry.ink
                            Text { id: countText; anchors.centerIn: parent; text: entry.n; color: entry.alert ? (win.mono ? win.c.bg : "#FFFFFF") : entry.ink; font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                        readonly property string command: "group:" + modelData.key
                        MouseArea { id: entryMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.run(entry.command) }
                    }
                }

                // How fast and when, and the rest of the settings
                Text {
                    leftPadding: 8; topPadding: 16; bottomPadding: 4
                    text: qsTr("Speed and hours")
                    color: win.t.sideMuted
                    font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                SideRow { glyph: "gauge"; label: Downloads.speedLabel; onActivated: win.run("preferences") }
                SideRow { glyph: "clock"; label: Downloads.scheduleLabel; onActivated: win.run("preferences") }
                SideRow {
                    command: "preferences"
                    glyph: "gear"; label: qsTr("Settings…"); on: win.sheet === "settings"
                    Accessible.name: qsTr("Downloads settings")
                    onActivated: if (win.sheet === "settings") win.sheet = ""; else win.run(command)
                }
            }
            // What Downloads is waiting on, or not (when there's room)
            Column {
                id: statusColumn
                visible: sidebar.height - sideColumn.y - sideColumn.height > height + 24
                anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                x: 16; width: parent.width - 30
                spacing: 10
                Rectangle { width: parent.width; height: 1; color: win.t.sideBorder }
                Repeater {
                    model: Downloads.status
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        width: parent.width
                        readonly property color ink: modelData.tone === "ok" ? (win.t.dark ? "#4ADE80" : win.tone("ok"))
                                                   : modelData.tone === "warn" ? (win.t.dark ? "#FBBF24" : win.tone("warn"))
                                                   : win.t.sideText
                        Glyph { name: modelData.icon; size: 15; lineWidth: 2.2; color: win.mono ? win.t.sideText : parent.ink; y: 1 }
                        Column {
                            width: parent.width - 23
                            spacing: 2
                            Text { width: parent.width; text: modelData.label; wrapMode: Text.WordWrap; color: modelData.tone === "warn" && !win.mono ? parent.parent.ink : win.t.sideText; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { width: parent.width; visible: text !== ""; text: modelData.sub; wrapMode: Text.WordWrap; color: win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
            }
        }

        // ---- Details: a panel on the right ----
        Panel {
            id: detailsPanel
            kind: "side"
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidebar.y; height: sidebar.height
            width: Math.round(Math.min(340, Math.max(frame.width < 980 ? 268 : 288, frame.width * 0.27)))
            Details {
                id: details
                anchors.fill: parent
                toneColor: win.tone
                onChosen: (id) => win.run(id)
            }
        }

        // ---- The list ----
        Panel {
            id: listPanel
            anchors.left: sidebar.right; anchors.leftMargin: frame.gap
            anchors.right: detailsPanel.left; anchors.rightMargin: frame.gap
            y: sidebar.y; height: sidebar.height

        // What's happening, Add links and Pause all
        Item {
            id: toolbar
            width: parent.width; height: 60
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
            Column {
                x: 18; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - toolRight.width - 30
                spacing: 1
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: (win.groups.find(g => g.key === Downloads.list.group) || win.groups[0]).title
                    color: win.c.text
                    font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: Downloads.summary
                    color: win.tone(Downloads.summaryTone)
                    font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Row {
                id: toolRight
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton {
                    // One button, two commands in the menus (Pause All, Resume All)
                    readonly property string command: Downloads.anythingToPause ? "pauseAll" : "resumeAll"
                    text: Downloads.anythingToPause ? qsTr("Pause all") : qsTr("Resume all")
                    enabled: Downloads.anythingToPause || Downloads.anythingPaused
                    onClicked: win.run(command)
                }
                PushButton {
                    id: addLinksButton
                    readonly property string command: "addLinks"
                    text: qsTr("Add links"); primary: true; onClicked: win.run(command)
                    HoverHandler { id: addLinksHover }
                    HoverTip { target: addLinksButton; hovered: addLinksHover.hovered; command: addLinksButton.command }
                }
            }
        }

        Item {
            id: listArea
            anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
            width: parent.width

            Rectangle {
                id: banner
                readonly property var b: Downloads.banner
                visible: b.kind !== undefined
                x: 14; y: 12
                width: parent.width - 28
                height: visible ? Math.max(58, bannerText.implicitHeight + 24) : 0
                radius: win.c.itemRadius
                color: win.mono ? win.c.bg : Qt.rgba(Qt.color(win.c.warn).r, Qt.color(win.c.warn).g, Qt.color(win.c.warn).b, 0.12)
                border.width: win.mono ? 2 : 1
                border.color: win.mono ? win.c.text : Qt.rgba(Qt.color(win.c.warn).r, Qt.color(win.c.warn).g, Qt.color(win.c.warn).b, 0.45)
                Glyph { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 22; name: banner.b.kind === "metered" ? "wifi" : (banner.b.kind === "schedule" ? "clock" : "warn"); color: win.tone("warn") }
                Column {
                    id: bannerText
                    x: 48; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 48 - (anyway.visible ? anyway.width + 28 : 14)
                    spacing: 2
                    Text { width: parent.width; text: banner.b.title || ""; wrapMode: Text.WordWrap; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; text: banner.b.text || ""; wrapMode: Text.WordWrap; color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                }
                PushButton {
                    id: anyway
                    visible: (banner.b.action || "") !== ""
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property string command: "downloadAnyway"
                    text: banner.b.action || ""
                    primary: true
                    onClicked: win.run(command)
                }
            }

            ListView {
                id: list
                anchors.top: banner.visible ? banner.bottom : parent.top
                anchors.topMargin: banner.visible ? 4 : 6
                anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                x: 10; width: parent.width - 20
                clip: true
                model: Downloads.list
                boundsBehavior: Flickable.StopAtBounds
                section.property: "section"
                section.delegate: Text {
                    required property string section
                    width: list.width
                    topPadding: 12; bottomPadding: 4; leftPadding: 8
                    text: section
                    color: win.c.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
                delegate: DownloadRow {
                    selected: Downloads.selectedId === id
                    toneColor: win.tone
                    onClicked: Downloads.selectedId = id
                    onDoubleClicked: { Downloads.selectedId = id; win.run("openFile") }
                }
                // Nothing yet: the app's picture and how to start
                Column {
                    visible: list.count === 0
                    anchors.centerIn: parent
                    width: parent.width - 60
                    spacing: 12
                    AppIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: Downloads.list.group === "all"
                        appId: "org.zirah.Downloads"
                        size: 64
                        opacity: 0.9
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: Downloads.list.group === "all" ? qsTr("Nothing here yet. Add links, paste one with Ctrl+V, or download something bigger than %1 MB in Firefox. Big downloads of apps in Linux boxes and from Zirah Store show here too.").arg(Downloads.settings.firefoxMinMB)
                                                             : qsTr("Nothing here.")
                        color: win.c.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
            ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: list.top; anchors.bottom: list.bottom }
            DropArea {
                anchors.fill: parent
                enabled: win.sheet === ""
                onDropped: (drop) => {
                    const text = drop.hasUrls ? drop.urls.map(u => u.toString()).join("\n") : drop.text
                    if (!text) return
                    win.openSheet("add")
                    addSheet.setLinks(text)
                }
            }
            Rectangle {
                visible: Downloads.message !== ""
                anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width - 40, toastText.implicitWidth + 32); height: toastText.implicitHeight + 18
                radius: win.c.itemRadius
                color: win.t.popSolid; border.width: 1; border.color: win.t.popBorder
                Text { id: toastText; anchors.centerIn: parent; width: parent.width - 32; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; text: Downloads.message; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        // ---- Sheets, over the window under the title bar ----
        Item {
            anchors.top: titleBar.bottom; anchors.bottom: parent.bottom
            width: parent.width
            AddSheet {
                id: addSheet
                visible: win.sheet === "add"
                menu: contextMenu
                toneColor: win.tone
                onDismissed: { win.sheet = ""; Downloads.clearChecked() }
            }
            SettingsSheet {
                id: settingsSheet
                visible: win.sheet === "settings"
                menu: contextMenu
                onDismissed: win.sheet = ""
            }
        }
        ContextMenu { id: contextMenu; anchors.fill: parent }
    }
}
