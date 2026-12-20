import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Control Panel › Software: everything installed, wherever it lives (the
// board "Control Panel › Software"): a ring of where the space goes and the
// homes as tiles (Ferrix Store, the Debian apps box, the Fedora box, add-ons)
// that are also filters; one list by home or by size, each with its
// size and Remove (the shell's dialog, as dragging to the Trash), add-ons
// pointing to Drivers; a box picked shows what it is and sees. Each Linux box
// the person made in Lockers is a home too (key "box:NAME", own: true), with
// its apps that are in Applications: no box is started to show them, so only
// the whole box has a size. Windows apps
// are a home of their own (WindowsApps, `ferrix-windows list`): picked, a card
// of their windows, count and sizes, and the apps as tiles (SoftwareWindows.qml);
// one picked, its page (SoftwareWindowsApp.qml): --page software/windows and
// software/windows/<id>. Then what opens each kind of file, and what starts
// when you log in.
Column {
    id: page
    property var host
    spacing: 14
    // In the page's header, at the right
    property Component headerTools: Component {
        PushButton {
            implicitHeight: 30; fontSize: 12
            text: qsTr("Open Ferrix Store")
            onClicked: { const why = Software.openStore(); if (why && page.host) page.host.toast(why) }
        }
    }
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0EA5E9"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var apps: Software.apps
    readonly property var bySize: apps.slice().sort((a, b) => (b.bytes || 0) - (a.bytes || 0))
    readonly property real biggest: bySize.length ? Math.max(1, bySize[0].bytes || 0) : 1
    readonly property real totalBytes: apps.reduce((n, a) => n + Math.max(0, a.bytes || 0), 0)
    readonly property real ferrixBytes: apps.filter((a) => a.builtIn).reduce((n, a) => n + Math.max(0, a.bytes || 0), 0)
    readonly property int ferrixCount: apps.filter((a) => a.builtIn).length

    function humanSize(bytes) {
        if (!(bytes > 0)) return ""
        const units = ["B", "kB", "MB", "GB", "TB"]
        let v = bytes, i = 0
        while (v >= 1000 && i < units.length - 1) { v /= 1000; ++i }
        return (v < 10 && i > 0 ? v.toFixed(1) : Math.round(v)) + " " + units[i]
    }
    // Icons for the startup list: by the entry's app id, else its own
    function iconFor(id) { const a = apps.find((x) => x.id === id); return a ? a.icon : "" }

    readonly property var kinds: ({
        web: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
        text: "M7 3h7l4 4v14H7z M14 3v4h4 M10 12h5 M10 16h5",
        folders: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
        images: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5h.01",
        pdf: "M7 3h7l4 4v14H7z M14 3v4h4 M9.5 12.5h5 M9.5 16h3",
        music: "M9 18V5l11-2v13 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        video: "M4 6h16v12H4z M10 9.5v5l4.5-2.5z",
        mail: "M3 6h18v12H3z M3 7l9 6 9-6" })

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    component Pill: Rectangle {
        id: pill
        property string text
        property color tone: page.c.muted
        width: pillText.implicitWidth + 16; height: 20
        radius: page.c.square ? 0 : 10
        color: page.c.mono ? page.c.bg : Paint.alpha(tone, 0.12)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
    }
    component CardHead: Item {
        id: head
        property string title
        property string sub
        property string d
        default property alias trailing: headSlot.data
        width: parent ? parent.width : 0; height: 54
        Rectangle {
            id: headIcon
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30; radius: page.c.square ? 0 : 8
            color: page.c.mono ? page.c.bg : page.hue.soft
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            Glyph { anchors.centerIn: parent; px: 17; d: head.d; ink: page.hue.ink }
        }
        Column {
            anchors.left: headIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
            anchors.right: headSlot.left; anchors.rightMargin: 12
            Text { text: head.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { visible: head.sub !== ""; width: parent.width; elide: Text.ElideRight; text: head.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Row { id: headSlot; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; spacing: 8 }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
    }

    Connections {
        target: Software
        function onRemoved(ok, message) { if (page.host) page.host.toast(ok ? qsTr("Removed.") : message) }
    }

    // ---- Windows apps: a home of their own ------------------------------------------------
    readonly property color winHue: "#0891B2"
    property string winApp: ""               // one app's page, by its id ("" for none)
    property string winRemoving: ""          // the name of the one being removed, for the note after
    readonly property var winApps: WindowsApps.apps
    readonly property bool winShown: WindowsApps.available || winApps.length > 0
    readonly property var winHome: {
        const n = winApps.length
        return { key: "windows", name: qsTr("Windows apps"), where: qsTr("Yours, each in walls of its own"),
                 bytes: winApps.reduce((x, a) => x + Math.max(0, a.size || 0), 0), count: n,
                 countText: n === 0 ? qsTr("Not yet") : n === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(n),
                 hue: winHue, d: "M4 5h16v14H4z M4 9h16 M12 9v10 M4 14h16" }
    }
    readonly property var winRows: winApps.map(a => ({
        key: "windows:" + a.id, home: "windows", name: a.name,
        sub: [a.publisher, a.kind === "kept" ? qsTr("kept as it came") : "", a.arch === "i386" ? qsTr("32-bit") : "",
              a.running ? qsTr("open now") : ""].filter(x => !!x).join(" · "),
        appId: ((a.programs || [])[0] || {}).desktop || "", icon: a.iconPath || "", bytes: a.size || 0,
        badge: "", hue: "", label: "", part: false, why: "", action: "windows", removeId: a.id }))
    function scrollTop() {
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    function openWindowsApp(id) { filter = "windows"; winApp = id; scrollTop() }
    function closeWindowsApp(to) { winApp = ""; filter = to || "windows"; scrollTop() }
    // Remove asks first, with the app's other programs named: they go with it
    function askRemoveWindows(id) {
        const a = winApps.find(x => x.id === id)
        if (!a || !page.host) return
        const others = (a.programs || []).length - 1
        const also = others <= 0 ? "" : others === 1 ? qsTr("its other program") : qsTr("its %1 other programs").arg(others)
        page.host.confirm.ask(qsTr("Remove %1 and its files?").arg(a.name),
            (also ? qsTr("%1 and %2 leave your apps and the dock, with its C: drive: its own settings and anything it saved in there.").arg(a.name).arg(also)
                  : qsTr("%1 leaves your apps and the dock, with its C: drive: its own settings and anything it saved in there.").arg(a.name))
            + " " + qsTr("Files in your own folders stay where they are. No password: it’s yours."),
            qsTr("Remove"), () => { page.winRemoving = a.name; WindowsApps.remove(id) })
    }
    Connections {
        target: WindowsApps
        function onFinished(what, id, ok, message) {
            if (!page.host) return
            if (!ok) { page.host.toast(message); return }
            if (what === "remove") {
                page.host.toast(qsTr("%1 was removed.").arg(page.winRemoving || qsTr("The app")))
                if (page.winApp === id) page.closeWindowsApp("windows")
            } else if (what === "reset") {
                page.host.toast(qsTr("Reset: it starts as new the next time it opens."))
            }
        }
    }
    Component.onCompleted: if (WindowsApps.ready) WindowsApps.refresh()
    function openSub(sub) {
        const parts = (sub || "").split("/")
        if (parts[0] !== "windows") return
        filter = "windows"
        winApp = parts[1] || ""
        scrollTop()
    }
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.openSub(host.subPage))
    // Asked again while this page shows (the Installer's "See it in Software": software/windows/<id>)
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "software" && page.winApp !== "") page.closeWindowsApp("all")
            else if (p.startsWith("software/")) page.openSub(p.slice(9))
        }
    }

    // ---- Everything installed, wherever it lives ----------------------------------------
    // (the board "Control Panel › Software": a ring of where the space goes,
    // the four homes as tiles that are also filters, then one list)
    property string filter: Software.startFilter || "all"
    property string sort: Software.startSort || "home"
    property var opened: ({})                 // homes shown in full
    readonly property var homes: Software.homes.concat(winShown ? [winHome] : [])
    readonly property var everything: Software.installed.concat(winRows)
    function homeOf(key) { return homes.find(h => h.key === key) || ({}) }
    // The Linux boxes: the Installer's two and the person's own
    function isBox(key) { return key === "debian" || key === "fedora" || isOwnBox(key) }
    function isOwnBox(key) { return key.startsWith("box:") }
    // The box being looked at went (removed in Lockers, or its last app's entry was all there was)
    onHomesChanged: if (isOwnBox(filter) && Software.installedReady && !homeOf(filter).key) filter = "all"
    // The person's own Flatpak installs ("Just for you") join the ring only when there are some
    readonly property var ringHomes: homes.filter(h => h.key !== "ferrix" && (h.key !== "user" || h.count > 0))
    // A part of a joined line: in a language read from the right, "1.6 GB" stays together
    function inOnePiece(text) { return Say.rightToLeft ? "\u2068" + text + "\u2069" : text }
    // What a home adds to the ring: a Linux that two boxes share counts once
    function ringBytes(h) { return (h.ring === undefined ? h.bytes : h.ring) || 0 }
    readonly property real ringTotal: ringHomes.reduce((n, h) => n + ringBytes(h), 0)
    readonly property int ringCount: everything.filter(r => r.home !== "ferrix" && !r.part).length
    function hueOf(key) {
        const h = homeOf(key).hue || "#64748B"
        return c.mono ? c.text : t.dark ? Qt.lighter(h, 1.35) : h
    }
    readonly property var homeOrder: ["store", "user", "debian", "fedora"].concat(homes.filter(h => h.own).map(h => h.key), ["windows", "addon", "ferrix"])
    readonly property var rows: {
        const out = []
        const pick = everything.filter(r => filter === "all" ? true : r.home === filter)
        if (sort === "size") {
            const sized = pick.filter(r => (r.bytes || 0) > 0).sort((a, b) => b.bytes - a.bytes)
            const shown = opened.size ? sized : sized.slice(0, 11)
            for (const r of shown) out.push({ kind: "item", r: r, showHome: true })
            if (sized.length > shown.length) {
                const rest = sized.slice(shown.length)
                out.push({ kind: "more", home: "size", text: qsTr("And %1 more, each under %2").arg(rest.length).arg(humanSize(rest[0].bytes)) })
            }
            return out
        }
        for (const key of homeOrder) {
            const group = pick.filter(r => r.home === key)
            if (!group.length) continue
            out.push({ kind: "head", home: key })
            const apps = group.filter(r => !r.part).sort((a, b) => (b.bytes || 0) - (a.bytes || 0))
            const parts = group.filter(r => r.part)
            const limit = key === "ferrix" ? 0 : key === "store" ? 3 : 8
            const full = opened[key] || filter === key
            const shown = full ? apps : apps.slice(0, limit)
            for (const r of shown) out.push({ kind: "item", r: r })
            if (apps.length > shown.length) {
                const n = apps.length - shown.length
                out.push({ kind: "more", home: key,
                           text: key === "ferrix" ? qsTr("%1 apps that came with Ferrix").arg(n)
                               : parts.length && !isOwnBox(key) ? qsTr("And %1 more, with their shared runtimes (%2)").arg(n).arg(humanSize(parts.reduce((x, p) => x + p.bytes, 0)))
                               : qsTr("And %1 more").arg(n) })
                if (key === "store") continue          // the runtimes go with the rest
            }
            for (const r of parts) out.push({ kind: "item", r: r })
        }
        return out
    }
    readonly property real biggestRow: Math.max(1, ...everything.map(r => r.bytes || 0), 1)

    component HomeMark: Item {
        id: mark
        property string home
        property int size: 26
        width: size; height: size
        readonly property var h: page.homeOf(home)
        FxIcon { id: markFx; anchors.fill: parent; size: mark.size; visible: !!mark.h.fx && available; iconId: mark.h.fx || "" }
        Rectangle {
            visible: !mark.h.fx || !markFx.available
            anchors.fill: parent
            radius: page.c.square ? 0 : Math.round(mark.size * 0.28)
            color: page.c.mono ? "#000000" : (mark.h.hue || "#64748B")
            // A home drawn as a glyph (Windows apps: a window's four panes)
            Glyph { visible: !!mark.h.d; anchors.centerIn: parent; px: Math.round(mark.size * 0.66); stroke: 2.2; d: mark.h.d || ""; ink: "#FFFFFF" }
            Text {
                visible: !mark.h.d
                anchors.centerIn: parent
                text: mark.h.letter || (mark.h.name || "?").charAt(0)
                color: "#FFFFFF"
                font.family: page.t.font; font.weight: Font.Black; font.pixelSize: Math.round(mark.size * 0.56)
            }
        }
    }

    PageHero {
        id: hero
        visible: !page.isBox(page.filter) && page.filter !== "windows"
        width: parent.width
        hue: "#4F46E5"
        padding: 16
        Item {
            width: parent.width
            height: Math.max(ring.height, tiles.height)
            // The ring: where the space goes
            Canvas {
                id: ring
                width: 128; height: 128
                anchors.verticalCenter: parent.verticalCenter
                property var segs: page.ringHomes.map(h => ({ v: page.ringBytes(h), col: page.hueOf(h.key) }))
                onSegsChanged: requestPaint()
                Connections { target: Theme; function onTChanged() { ring.requestPaint() } }
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    const cx = width / 2, cy = height / 2, r = 50
                    g.lineWidth = 14
                    g.strokeStyle = page.c.mono ? "#FFFFFF" : page.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07)
                    g.beginPath(); g.arc(cx, cy, r, 0, 2 * Math.PI); g.stroke()
                    if (page.c.mono) { g.lineWidth = 1; g.strokeStyle = "#000000"; g.beginPath(); g.arc(cx, cy, r + 7, 0, 2 * Math.PI); g.stroke(); g.beginPath(); g.arc(cx, cy, r - 7, 0, 2 * Math.PI); g.stroke(); g.lineWidth = 14 }
                    const total = page.ringTotal
                    if (total <= 0) return
                    let at = -Math.PI / 2
                    const gap = page.c.mono ? 0.06 : 0.03
                    for (const s of segs) {
                        if (s.v <= 0) continue
                        const sweep = s.v / total * 2 * Math.PI
                        g.strokeStyle = s.col
                        g.beginPath(); g.arc(cx, cy, r, at + gap / 2, at + Math.max(gap, sweep - gap / 2)); g.stroke()
                        at += sweep
                    }
                }
                Column {
                    anchors.centerIn: parent
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.humanSize(page.ringTotal) || "0 B"; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.ringCount === 1 ? qsTr("1 item") : qsTr("%1 items").arg(page.ringCount); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: page.ringHomes.map(h => h.name + " " + (page.humanSize(h.bytes) || "0 B")).join(", ")
            }
            // The homes, also filters
            Grid {
                id: tiles
                anchors.left: ring.right; anchors.leftMargin: 18
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                columns: 2
                spacing: 10
                Repeater {
                    model: page.ringHomes
                    delegate: Rectangle {
                        id: homeTile
                        required property var modelData
                        readonly property bool on: page.filter === modelData.key
                        width: (tiles.width - tiles.spacing) / 2
                        height: 58
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: on ? 2 : 1
                        border.color: on ? page.hueOf(modelData.key) : (page.c.mono ? page.c.text : page.c.cardBorder)
                        Rectangle { x: 0; width: 4; height: parent.height; radius: page.c.square ? 0 : 2; color: page.hueOf(homeTile.modelData.key); visible: !page.c.mono }
                        HomeMark { x: 14; anchors.verticalCenter: parent.verticalCenter; home: homeTile.modelData.key; size: 28 }
                        Column {
                            x: 50; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 50 - sizeCol.width - 20
                            Text { width: parent.width; elide: Text.ElideRight; text: homeTile.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: homeTile.modelData.where; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Column {
                            id: sizeCol
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                            Text { anchors.right: parent.right; text: page.humanSize(homeTile.modelData.bytes) || "—"; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { anchors.right: parent.right; text: homeTile.modelData.countText; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.filter = homeTile.on ? "all" : homeTile.modelData.key }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.name + ", " + (page.humanSize(modelData.bytes) || "") + ", " + modelData.countText
                    }
                }
            }
        }
    }

    // One box, picked: what it is, what it sees, how it updates (a box of the
    // person's own: what Podman says of it without starting it)
    PageHero {
        id: boxHero
        readonly property var b: (Software.boxes || {})[page.filter] || ({})
        readonly property var h: page.homeOf(page.filter)
        readonly property bool gone: b.own === true && !b.exists
        visible: page.isBox(page.filter)
        width: parent.width
        hue: h.hue || "#BE123C"
        padding: 16
        Item {
            width: parent.width
            height: Math.max(boxBig.height, boxTexts.implicitHeight)
            HomeMark { id: boxBig; home: page.filter; size: 52 }
            Column {
                id: boxTexts
                anchors.left: boxBig.right; anchors.leftMargin: 14
                anchors.right: lockersButton.left; anchors.rightMargin: 14
                spacing: 5
                Row {
                    spacing: 10
                    Text { text: boxHero.h.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Text {
                        anchors.baseline: parent.children[0].baseline
                        text: [boxHero.b.os, boxHero.b.who ? qsTr("%1’s").arg(boxHero.b.who) : "", boxHero.b.made ? qsTr("made %1").arg(boxHero.b.made) : "",
                               page.humanSize(boxHero.h.bytes)].filter(x => x).map(page.inOnePiece).join(" · ").replace(/^/, Say.rightToLeft ? "\u200F" : "")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    visible: boxHero.gone
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: boxHero.h.where || ""
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    visible: !boxHero.gone
                    spacing: 6
                    Glyph { anchors.verticalCenter: parent.verticalCenter; px: 14; d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4"; ink: page.c.mono ? page.c.text : boxHero.b.own ? page.c.muted : "#059669" }
                    Text {
                        text: boxHero.b.own ? qsTr("You keep it up to date, in its terminal")
                            : qsTr("Updates itself daily · %1").arg(boxHero.b.updated || "")
                              + ((boxHero.b.repos || []).length ? qsTr(", %1 too").arg((boxHero.b.repos || []).join(", ")) : "")
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Flow {
                    // (a box of the person's own: only when Podman said what it sees)
                    visible: boxHero.b.own !== true || boxHero.b.known === true
                    width: parent.width
                    spacing: 6
                    Text { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("Sees"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    Repeater {
                        model: boxHero.b.folders || []
                        delegate: Rectangle {
                            required property var modelData
                            height: 22; width: folderRow.implicitWidth + 14
                            radius: page.c.square ? 0 : 6
                            color: page.c.mono ? page.c.bg : page.c.card
                            border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                            Row {
                                id: folderRow
                                anchors.centerIn: parent
                                spacing: 5
                                Glyph { anchors.verticalCenter: parent.verticalCenter; px: 12; d: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"; ink: page.hueOf(page.filter) }
                                Text { text: modelData; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    Text {
                        height: 22; verticalAlignment: Text.AlignVCenter
                        text: boxHero.b.own ? ((boxHero.b.folders || []).length ? qsTr("· and its own home folder, %1") : qsTr("only its own home folder, %1")).arg(boxHero.b.home || "")
                            : qsTr("· never hidden settings or other apps’ data") + (boxHero.b.mic === false ? qsTr(" · mic and camera off") : "")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            PushButton {
                id: lockersButton
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 30; fontSize: 12
                text: qsTr("Open in Lockers")
                enabled: !!boxHero.b.exists
                onClicked: { const why = Software.openInLockers(boxHero.b.name || ""); if (why) page.host.toast(why) }
            }
        }
    }

    // Windows apps picked: their windows, count and sizes (the apps' tiles come after the filters)
    SoftwareWindows {
        visible: page.filter === "windows" && page.winApp === ""
        width: parent.width
        page: page
        part: "top"
    }

    // Filters by home, and the order
    Item {
        visible: page.winApp === ""
        width: parent.width
        height: chips.height
        Flow {
            id: chips
            width: parent.width - sortSeg.width - 14
            spacing: 6
            Repeater {
                model: [{ key: "all", name: qsTr("All"), count: page.everything.filter(r => !r.part && r.home !== "ferrix").length }]
                       .concat(page.homes.filter(h => h.count > 0).map(h => ({ key: h.key, name: h.key === "ferrix" ? qsTr("Ferrix") : h.name, count: h.count })))
                delegate: Rectangle {
                    id: chip
                    required property var modelData
                    readonly property bool on: page.filter === modelData.key
                    height: 26; width: chipRow.implicitWidth + 18
                    radius: page.c.square ? 0 : 13
                    color: on ? (page.c.mono ? page.c.text : Paint.alpha(page.c.accent, page.t.dark ? 0.2 : 0.1)) : page.c.card
                    border.width: on ? 1.5 : 1
                    border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.text : page.c.cardBorder)
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            visible: chip.modelData.key !== "all"
                            anchors.verticalCenter: parent.verticalCenter
                            width: 8; height: 8; radius: page.c.square ? 0 : 4
                            color: page.hueOf(chip.modelData.key)
                            border.width: page.c.mono ? 1 : 0; border.color: chip.on ? page.c.bg : page.c.text
                        }
                        Text {
                            text: chip.modelData.name + " · " + chip.modelData.count
                            color: chip.on ? (page.c.mono ? page.c.bg : page.c.accent) : page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: chip.on ? Font.DemiBold : Font.Medium
                        }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.filter = chip.modelData.key }
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: on
                    Accessible.name: chip.modelData.name
                }
            }
        }
        Segmented {
            id: sortSeg
            anchors.right: parent.right; y: 1
            itemHeight: 22; fontSize: 11.5
            options: [{ label: qsTr("By home"), value: "home" }, { label: qsTr("By size"), value: "size" }]
            current: page.sort
            onPicked: (v) => page.sort = v
        }
    }

    // Windows apps picked: the apps as tiles; one picked: its page
    SoftwareWindows {
        visible: page.filter === "windows" && page.winApp === ""
        width: parent.width
        page: page
        part: "list"
    }
    Loader {
        id: winAppLoader
        width: parent.width
        readonly property string shown: page.winApp
        visible: shown !== ""
        onShownChanged: {
            if (shown === "") setSource("")
            else setSource("SoftwareWindowsApp.qml", { page: page, appId: shown })
        }
    }

    // The list
    Card {
        id: appsCard
        visible: page.filter !== "windows" && page.winApp === ""
        width: parent.width
        Text {
            visible: !Software.installedReady
            x: 16; width: parent.width - 32
            topPadding: 14; bottomPadding: 14
            text: qsTr("Looking at what’s installed…")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            visible: Software.installedReady && page.isOwnBox(page.filter) && !page.homeOf(page.filter).count
            x: 16; width: parent.width - 32
            topPadding: 14; bottomPadding: 14
            wrapMode: Text.Wrap
            text: qsTr("None of this box’s apps are in Applications yet. Open it in Lockers to put some there.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Repeater {
            model: page.rows
            delegate: Loader {
                id: rowLoader
                required property var modelData
                required property int index
                width: appsCard.width
                sourceComponent: modelData.kind === "head" ? headRow : modelData.kind === "more" ? moreRow : itemRow
            }
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Text {
            x: 16; width: parent.width - 32
            topPadding: 10; bottomPadding: 12
            wrapMode: Text.Wrap
            text: qsTr("Remove asks once and says what goes with it; your files stay. You can also drag an app from the dock or Applications onto the Trash.")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Component {
        id: headRow
        Rectangle {
            readonly property var hm: page.homeOf(parent ? parent.modelData.home : "")
            readonly property real total: page.everything.filter(r => r.home === hm.key).reduce((n, r) => n + (r.bytes || 0), 0)
            height: 34
            color: page.t.dark ? Qt.rgba(1, 1, 1, 0.04) : page.c.mono ? page.c.bg : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03)
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: page.c.divider; visible: parent.parent && parent.parent.index > 0 }
            HomeMark { x: 16; anchors.verticalCenter: parent.verticalCenter; home: parent.hm.key || ""; size: 20 }
            Text { id: headName; x: 46; anchors.verticalCenter: parent.verticalCenter; text: parent.hm.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { anchors.left: headName.right; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: parent.hm.where || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Text { anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; visible: total > 0; text: page.humanSize(total); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
    }
    Component {
        id: moreRow
        Item {
            height: 30
            Text {
                id: moreText
                x: 60; anchors.verticalCenter: parent.verticalCenter
                text: parent.parent ? parent.parent.modelData.text : ""
                color: page.c.mono ? page.c.text : page.c.accent
                font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                font.underline: moreMouse.containsMouse
            }
            MouseArea {
                id: moreMouse
                anchors.fill: moreText; anchors.margins: -4
                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { const o = Object.assign({}, page.opened); o[parent.parent.modelData.home] = true; page.opened = o }
                Accessible.role: Accessible.Button
                Accessible.name: moreText.text
            }
        }
    }
    Component {
        id: itemRow
        Item {
            id: it
            readonly property var r: parent ? parent.modelData.r : ({})
            readonly property bool showHome: parent ? parent.modelData.showHome === true : false
            height: Math.max(48, itTexts.implicitHeight + 14)
            // A Windows app's row opens its page; another locker's app its diary
            readonly property string diary: it.r.diary || ""
            Rectangle {
                visible: (it.r.home === "windows" || it.diary !== "") && rowMouse.containsMouse
                anchors.fill: parent
                color: page.c.hover
            }
            MouseArea {
                id: rowMouse
                enabled: it.r.home === "windows" || it.diary !== ""
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: it.diary !== "" ? page.host.open("security/diary/" + it.diary) : page.openWindowsApp(it.r.removeId)
                Accessible.role: Accessible.Button
                Accessible.name: it.diary !== "" ? qsTr("What %1 did: its diary").arg(it.r.name || "") : (it.r.name || "")
            }
            Rectangle { x: 60; anchors.top: parent.top; width: parent.width - 60; height: 1; color: page.c.divider; opacity: 0.6 }
            Item {
                id: itIcon
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30
                WinIcon { visible: it.r.home === "windows"; anchors.fill: parent; size: 30; source: it.r.home === "windows" ? (it.r.icon || "") : ""; name: it.r.name || ""; key: it.r.removeId || "" }
                AppIcon {
                    visible: !it.r.part && it.r.home !== "addon" && it.r.home !== "windows"
                    anchors.fill: parent; size: 30
                    appId: it.r.appId || ""
                    icon: it.r.icon || ""
                    badge: it.r.badge || ""
                    badgeColor: it.r.hue || "#64748B"
                }
                FxIcon { visible: it.r.home === "addon"; anchors.fill: parent; size: 30; iconId: it.r.fx || "drivers" }
                Rectangle {
                    visible: !!it.r.part
                    anchors.fill: parent; anchors.margins: 3
                    radius: page.c.square ? 0 : 6
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.hueOf(it.r.home), 0.14)
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Glyph { anchors.centerIn: parent; px: 15; d: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M12 12l8-4.5 M12 12v9 M12 12L4 7.5"; ink: page.hueOf(it.r.home) }
                }
            }
            Column {
                id: itTexts
                x: 60; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 16 - (it.showHome ? 430 : 330)
                Row {
                    spacing: 6
                    Text { text: it.r.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium; elide: Text.ElideRight; width: Math.min(implicitWidth, itTexts.width - (labelPill.visible ? labelPill.width + 6 : 0)) }
                    Pill { id: labelPill; visible: (it.r.label || "") !== ""; anchors.verticalCenter: parent.verticalCenter; text: it.r.label || ""; tone: page.hueOf(it.r.home); height: 17 }
                }
                Text { width: parent.width; elide: Text.ElideRight; text: it.r.sub || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
            // Its home, in the size order
            Row {
                visible: it.showHome
                x: parent.width - 16 - 430; anchors.verticalCenter: parent.verticalCenter
                width: 96
                spacing: 6
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: page.c.square ? 0 : 4; color: page.hueOf(it.r.home) }
                Text { width: 82; elide: Text.ElideRight; text: page.homeOf(it.r.home).name || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
            // Its size, against the biggest
            Rectangle {
                visible: (it.r.bytes || 0) > 0
                x: parent.width - 16 - 330; anchors.verticalCenter: parent.verticalCenter
                width: 150; height: 6; radius: page.c.square ? 0 : 3
                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.07)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Rectangle { width: Math.max(3, parent.width * Math.min(1, (it.r.bytes || 0) / page.biggestRow)); height: parent.height; radius: parent.radius; color: page.hueOf(it.r.home) }
            }
            Text {
                x: parent.width - 16 - 172; anchors.verticalCenter: parent.verticalCenter
                width: 64; horizontalAlignment: Text.AlignRight
                text: page.humanSize(it.r.bytes)
                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
            PushButton {
                visible: it.r.action === "remove" || it.r.action === "removePackage" || it.r.action === "drivers" || it.r.action === "removeAddon" || it.r.action === "windows"
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 26; fontSize: 11.5
                width: 90
                text: it.r.action === "drivers" ? qsTr("In Drivers") : qsTr("Remove")
                onClicked: {
                    if (it.r.action === "drivers") { page.host.open("drivers"); return }
                    if (it.r.action === "windows") { page.askRemoveWindows(it.r.removeId); return }
                    if (it.r.action === "removeAddon") {
                        page.host.confirm.ask(qsTr("Remove %1?").arg(it.r.name), qsTr("It goes from the system at the next restart and can be fetched again when it’s needed. Your files stay where they are."),
                                              qsTr("Remove"), () => Addons.remove(it.r.removeId))
                        return
                    }
                    if (it.r.action === "removePackage") {
                        const home = page.homeOf(it.r.home).name || ""
                        page.host.confirm.ask(qsTr("Remove %1?").arg(it.r.name), qsTr("Ferrix takes it out of the %1, with the parts only it needed, and its commands go from Ferrix Terminal. Your files stay where they are. No password: the box is yours.").arg(home),
                                              qsTr("Remove"), () => Software.removePackage(it.r.removeId))
                        return
                    }
                    const why = ControlPanel.uninstall(it.r.removeId)
                    if (why) page.host.toast(why)
                }
                Accessible.name: (it.r.action === "drivers" ? qsTr("%1 in Drivers") : qsTr("Remove %1")).arg(it.r.name || "")
            }
            Text {
                visible: it.r.action === "none" && (it.r.why || "") !== ""
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                width: 90; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: it.r.why || ""
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
    }

    // ---- Opens with --------------------------------------------------------------------
    Card {
        visible: page.winApp === ""
        width: parent.width
        CardHead { title: qsTr("Default apps"); sub: qsTr("Which app opens each kind of file"); d: "M5 12h14 M13 6l6 6l-6 6" }
        Grid {
            id: opens
            x: 14
            width: parent.width - 28
            topPadding: 14; bottomPadding: 14
            columns: width > 640 ? 4 : 2
            spacing: 10
            Repeater {
                model: Software.defaults
                delegate: Rectangle {
                    id: kind
                    required property var modelData
                    readonly property var chosen: modelData.options.find((o) => o.value === modelData.current)
                    width: (opens.width - (opens.columns - 1) * opens.spacing) / opens.columns
                    height: 134
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.025)
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.divider
                    // The kind of file → the app that opens it
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 12
                        spacing: 8
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36; height: 36; radius: page.c.square ? 0 : 18
                            color: page.c.mono ? page.c.bg : page.hue.soft
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Glyph { anchors.centerIn: parent; px: 19; d: page.kinds[kind.modelData.id] || page.kinds.text; ink: page.hue.ink }
                        }
                        Glyph { anchors.verticalCenter: parent.verticalCenter; px: 14; stroke: 2.2; d: "M5 12h14 M13 6l6 6l-6 6"; ink: page.c.muted }
                        Item {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36; height: 36
                            AppIcon {
                                anchors.fill: parent
                                visible: kind.modelData.current !== ""
                                size: 36
                                appId: kind.modelData.current
                                icon: kind.modelData.currentIcon || ""
                            }
                            Rectangle {
                                visible: kind.modelData.current === ""
                                anchors.fill: parent; radius: page.c.square ? 0 : 9
                                color: "transparent"; border.width: 1.5; border.color: page.c.divider
                                Text { anchors.centerIn: parent; text: "?"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                            }
                        }
                    }
                    Text {
                        x: 10; y: 58; width: parent.width - 20
                        horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        text: kind.modelData.label
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Dropdown {
                        x: 10; y: 86
                        width: parent.width - 20
                        fontSize: 11
                        menu: page.host ? page.host.menu : null
                        enabled: kind.modelData.options.length > 0
                        options: kind.modelData.options
                        current: kind.modelData.current
                        text: kind.modelData.options.length ? labelFor(current) || qsTr("Nothing chosen") : qsTr("No app installed")
                        onPicked: (v) => { const why = Software.setDefault(kind.modelData.id, v); if (why) page.host.toast(why) }
                        Accessible.name: kind.modelData.label + ": " + text
                    }
                }
            }
        }
    }

    // ---- Starting with you -------------------------------------------------------------
    Card {
        visible: page.winApp === ""
        width: parent.width
        CardHead {
            title: qsTr("Start when you log in")
            sub: Software.startup.length === 0 ? "" : qsTr("%1 of %2 on").arg(Software.startup.filter((s) => s.on).length).arg(Software.startup.length)
            d: "M12 3v9 M6.3 7.5a8 8 0 1 0 11.4 0"
            PushButton {
                text: qsTr("Add app…")
                implicitHeight: 28; fontSize: 12
                enabled: Software.ready
                onClicked: page.host.picker.open(qsTr("Start when you log in"), Software.startupCandidates(), "",
                                                 (id) => { const why = Software.addStartup(id); if (why) page.host.toast(why) })
            }
        }
        Text {
            visible: Software.startup.length === 0
            x: 16; width: parent.width - 32
            topPadding: 12; bottomPadding: 14
            wrapMode: Text.Wrap
            text: qsTr("Nothing starts on its own. Add an app to have it open every time you log in.")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Repeater {
            model: Software.startup
            delegate: Item {
                id: start
                required property var modelData
                required property int index
                width: parent.width
                height: Math.max(54, startTexts.implicitHeight + 18)
                AppIcon {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    size: 30
                    opacity: start.modelData.on ? 1 : 0.5
                    appId: start.modelData.file.replace(/\.desktop$/, "")
                    icon: start.modelData.icon || page.iconFor(start.modelData.file.replace(/\.desktop$/, ""))
                }
                Column {
                    id: startTexts
                    x: 60; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 16 - startRight.width - 14
                    spacing: 1
                    Text { width: parent.width; wrapMode: Text.Wrap; text: start.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: start.modelData.system ? (start.modelData.comment || qsTr("Comes with Ferrix")) : (start.modelData.comment || qsTr("Added by you")); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Row {
                    id: startRight
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    PushButton {
                        visible: !start.modelData.system
                        anchors.verticalCenter: parent.verticalCenter
                        implicitHeight: 26; fontSize: 12
                        text: qsTr("Remove")
                        onClicked: Software.removeStartup(start.modelData.file)
                    }
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Start %1 when you log in").arg(start.modelData.name)
                        checked: start.modelData.on
                        onToggled: (on) => { const why = Software.setStartup(start.modelData.file, on); if (why) page.host.toast(why) }
                    }
                }
                Rectangle { visible: start.index < Software.startup.length - 1; x: 60; anchors.bottom: parent.bottom; width: parent.width - 60; height: 1; color: page.c.divider }
            }
        }
    }
}
