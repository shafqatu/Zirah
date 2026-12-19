import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Control Panel › Backup (the canvas board "System: printers, updates,
// backup and privacy"): encrypted copies of the home folder on a drive (or
// another computer, over SSH), every hour while it's plugged in, keeping
// hourly ones for a day, daily ones for a month and weekly ones after that.
// The top card says how it went and how full the drive is, and draws every
// backup you can go back to by that rule; the tiles say where, what, when
// and what's kept; a card about the password, and one for the older versions
// kept on this computer itself (VersionsCard.qml). The backups are made
// by ferrix-backup from a user timer (src/backup): this page sets it up,
// starts and stops it, and shows what it wrote. Restore a file is its own
// dialog (RestoreDialog.qml).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0284C7"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property bool dark: Paint.isDark(c)
    readonly property color fill: c.mono ? c.text : hue.mid
    readonly property color link: c.mono ? c.text : c.accent
    readonly property color warnInk: c.mono ? c.text : dark ? Paint.mix(c.warn, "#FFFFFF", 0.25) : "#B45309"
    readonly property var st: Backup.status
    readonly property var where: Backup.where
    readonly property bool server: where.kind === "sftp"
    readonly property bool plugged: where.plugged === true
    readonly property bool running: st.running === true || st.starting === true
    property double now: Date.now()
    property string dialog: ""             // where | existing | server | what | password | retype
    property string shownPassword: ""      // only while the password dialog is open
    property bool passwordFresh: false
    property var existing: ({})            // the backup on a drive to use: { uuid, label, backups, choice, canStartNew }
    property bool awaitingWhen: false

    Timer { interval: 30000; running: true; repeat: true; onTriggered: page.now = Date.now() }
    Component.onCompleted: Backup.active = true
    Component.onDestruction: {
        Backup.keepEscape = false
        Backup.active = false
        Backup.endBrowsing()
    }
    // Escape closes this page's dialogs instead of leaving the page
    Binding { target: Backup; property: "keepEscape"; value: page.dialog !== "" || restore.visible }

    Connections {
        target: Backup
        function onPasswordShown(password, fresh) {
            page.shownPassword = password
            page.passwordFresh = fresh
            page.dialog = "password"
        }
        function onSetUpDone() {
            if (["where", "existing", "server", "retype"].indexOf(page.dialog) >= 0) page.dialog = ""
        }
        function onMessage(text) {
            if (restore.visible) restore.note(text)
            else if (page.host) page.host.toast(text)
        }
        function onRestored(ok, words, folder) {
            if (!restore.visible && page.host) page.host.toast(words)
        }
    }
    Connections {
        target: page.host ? page.host.menu : null
        enabled: page.awaitingWhen
        function onChosen(id) {
            page.awaitingWhen = false
            if (id.startsWith("every:")) Backup.setEvery(parseInt(id.slice(6)))
        }
        // (the menu closes before it says what was chosen)
        function onClosed() { Qt.callLater(() => page.awaitingWhen = false) }
    }

    // ---- words -------------------------------------------------------------------------------
    function clock(ms) { return new Date(ms).toLocaleTimeString(Qt.locale(), "HH:mm") }
    function dayStart(ms) { const d = new Date(ms); d.setHours(0, 0, 0, 0); return d.getTime() }
    function count(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    // "28 minutes ago"
    function ago(ms) {
        const s = Math.max(0, (now - ms) / 1000)
        if (s < 90) return qsTr("just now")
        const m = Math.round(s / 60)
        if (m < 60) return qsTr("%1 minutes ago").arg(m)
        const h = Math.round(m / 60)
        if (h < 24) return h === 1 ? qsTr("an hour ago") : qsTr("%1 hours ago").arg(h)
        const d = Math.round(h / 24)
        return d === 1 ? qsTr("yesterday") : qsTr("%1 days ago").arg(d)
    }
    // "today at 19:02", "on Friday 27 November at 19:02"
    function when(ms) {
        const today0 = dayStart(now)
        if (ms >= today0) return qsTr("today at %1").arg(clock(ms))
        if (ms >= today0 - 86400000) return qsTr("yesterday at %1").arg(clock(ms))
        return qsTr("on %1 at %2").arg(new Date(ms).toLocaleDateString(Qt.locale(), "dddd d MMMM")).arg(clock(ms))
    }
    // The same, starting a sentence
    function whenStart(ms) {
        const today0 = dayStart(now)
        if (ms >= today0) return qsTr("Today at %1").arg(clock(ms))
        if (ms >= today0 - 86400000) return qsTr("Yesterday at %1").arg(clock(ms))
        return qsTr("%1 at %2").arg(new Date(ms).toLocaleDateString(Qt.locale(), "dddd d MMMM")).arg(clock(ms))
    }
    // "at 20:00", "tomorrow at 09:00"
    function ahead(ms) {
        const today0 = dayStart(now)
        if (ms < today0 + 86400000) return qsTr("at %1").arg(clock(ms))
        if (ms < today0 + 2 * 86400000) return qsTr("tomorrow at %1").arg(clock(ms))
        return qsTr("on %1 at %2").arg(new Date(ms).toLocaleDateString(Qt.locale(), "dddd d MMMM")).arg(clock(ms))
    }
    function duration(seconds) {
        const m = Math.round(seconds / 60)
        if (m <= 1) return qsTr("a minute")
        if (m < 60) return qsTr("%1 minutes").arg(m)
        return qsTr("%1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60)
    }
    function driveFacts(d) {
        const facts = [Backup.bytes(d.size), qsTr("%1 free").arg(Backup.bytes(d.free))]
        if (d.fsType) facts.push(d.fsType)
        if (d.readOnly) facts.push(qsTr("can only be read"))
        else if (!d.uuid) facts.push(qsTr("Ferrix can’t tell it apart from other drives"))
        if (d.current) facts.push(qsTr("backing up here now"))
        else if (d.hasMine) facts.push(qsTr("has this computer’s backup"))
        else if (d.backups.length === 1) facts.push(qsTr("has a backup from %1").arg(d.backups[0].name))
        else if (d.backups.length > 1) facts.push(qsTr("has %1 backups").arg(d.backups.length))
        return facts.join(" · ")
    }

    // ---- the state ---------------------------------------------------------------------------
    // new (not set up), running, trip (travelling: its password waits at home, src/travel), away (the
    // drive isn't plugged in), failed, stopped, pending (none yet), ok
    readonly property string mode: {
        if (!Backup.setUp) return "new"
        if (running) return "running"
        if (Travel.away) return "trip"
        if (!plugged) return "away"
        if (st.lastErrorAt > 0 && st.lastErrorAt >= st.lastSuccess && st.lastErrorKind !== "drive-missing")
            return st.lastErrorKind === "stopped" ? "stopped" : "failed"
        return st.lastSuccess > 0 ? "ok" : "pending"
    }
    readonly property string nextWords: {
        if (!Backup.enabled) return qsTr("Backups run when you click Back up now.")
        if (st.waitingPower) return qsTr("The next one waits until you plug in.")
        if (!(st.nextRun > 0)) return ""
        return server ? qsTr("Next %1.").arg(ahead(st.nextRun)) : qsTr("Next %1, while the drive is plugged in.").arg(ahead(st.nextRun))
    }
    readonly property string title: {
        switch (mode) {
        case "running":
            if (st.starting) return qsTr("Starting the backup…")
            if (st.phase === "prune" || st.phase === "thin") return qsTr("Tidying up old backups…")
            if (st.phase === "room") return qsTr("Making room on the drive…")
            return qsTr("Backing up…")
        case "trip": return qsTr("Backups wait until you’re home")
        case "away": return qsTr("The drive isn’t plugged in")
        case "failed": return qsTr("The last backup didn’t work")
        case "stopped": return qsTr("The last backup was stopped")
        case "pending": return qsTr("Not backed up yet")
        default: return qsTr("Backed up %1").arg(ago(st.lastSuccess))
        }
    }
    readonly property string details: {
        switch (mode) {
        case "running": {
            if (st.phase === "prune" || st.phase === "thin") return qsTr("The backup is made. Older ones go by the keeping rule.")
            if (st.phase === "room") return qsTr("The drive is nearly full, so the oldest backups go first.")
            if (!st.hasProgress) return qsTr("Looking at what changed since the last one…")
            const parts = [qsTr("%1%").arg(Math.floor(st.percent * 100))]
            if (st.files > 0) parts.push(qsTr("%1 of %2 files").arg(count(st.filesDone)).arg(count(st.files)))
            if (st.secondsLeft > 0) parts.push(qsTr("about %1 left").arg(duration(st.secondsLeft)))
            return parts.join(" · ")
        }
        case "trip":
            return qsTr("You’re travelling, and the backup’s password waits at home too. After you’ve unpacked, the next backup comes by itself.")
        case "away": {
            const plug = Backup.enabled ? qsTr("Plug in “%1” and Ferrix backs up by itself, if one is due.").arg(where.label)
                                        : qsTr("Plug in “%1”, then click Back up now.").arg(where.label)
            return st.lastSuccess > 0 ? qsTr("Last backed up %1. %2").arg(ago(st.lastSuccess)).arg(plug) : plug
        }
        case "failed": {
            const last = st.lastSuccess > 0 ? " " + qsTr("The last good one was %1.").arg(ago(st.lastSuccess)) : ""
            return st.lastError + " " + qsTr("Tried %1.").arg(when(st.lastErrorAt)) + last
        }
        case "stopped":
            return qsTr("Stopped %1, before it finished.").arg(when(st.lastErrorAt)) + " " + nextWords
        case "pending":
            return Backup.enabled && st.nextRun > 0 ? qsTr("The first one starts %1. Or click Back up now.").arg(ahead(st.nextRun))
                                                    : qsTr("Click Back up now to make the first one.")
        default: {
            const at = whenStart(st.lastSuccess)
            const added = Backup.bytes(Math.max(0, st.lastAdded))
            const what = st.lastFiles === 1 ? qsTr("%1: 1 changed file, %2 added.").arg(at).arg(added)
                       : st.lastFiles > 1 ? qsTr("%1: %2 changed files, %3 added.").arg(at).arg(count(st.lastFiles)).arg(added)
                       : st.lastFiles === 0 ? qsTr("%1: nothing had changed.").arg(at) : at + "."
            return what + " " + nextWords
        }
        }
    }
    // What's worth knowing besides
    readonly property string notes: {
        const out = []
        if (mode === "ok" && st.unreadable > 0) {
            const example = st.unreadableExample ? " " + qsTr("(For example “%1”.)").arg(st.unreadableExample.split("/").pop()) : ""
            out.push((st.unreadable === 1 ? qsTr("1 file couldn’t be read, so it isn’t in the backup.")
                                          : qsTr("%1 files couldn’t be read, so they aren’t in the backup.").arg(count(st.unreadable))) + example)
        }
        if (st.thinnedCount > 0 && now - st.thinnedAt < 7 * 86400000)
            out.push(st.thinnedCount === 1 ? qsTr("To make room on the drive, the oldest backup went.")
                                           : qsTr("To make room on the drive, the %1 oldest backups went.").arg(st.thinnedCount))
        return out.join(" ")
    }
    readonly property string badgeKind: mode === "ok" ? "ok" : mode === "failed" ? "bad" : mode === "stopped" ? "warn" : mode === "running" ? "busy" : "idle"

    // ---- the drive's room --------------------------------------------------------------------
    readonly property real total: where.total || 0
    readonly property real repoBytes: st.repoBytes >= 0 ? st.repoBytes : -1
    readonly property real usedShare: total > 0 && repoBytes > 0 ? Math.min(1, repoBytes / total) : 0
    readonly property real otherShare: total > 0 ? Math.max(0, Math.min(1 - usedShare, (total - (where.free || 0) - Math.max(0, repoBytes)) / total)) : 0
    readonly property bool showProgress: mode === "running" && st.hasProgress === true && !(st.phase === "prune" || st.phase === "thin" || st.phase === "room")
    readonly property bool showRoom: !server && plugged && total > 0 && !showProgress

    // ---- what you can go back to, by the keeping rule ----------------------------------------
    readonly property var times: Backup.snapshots.length > 0 ? Backup.snapshots.map((s) => s.time) : (st.times || [])
    readonly property var spans: {
        const list = times
        if (!list.length) return []
        const today0 = dayStart(now), month0 = today0 - 30 * 86400000
        let hourly = 0, latest = 0
        const days = {}, weeks = {}
        for (let i = 0; i < list.length; ++i) {
            const t = list[i]
            if (t >= today0) {
                ++hourly
                latest = Math.max(latest, t)
            } else if (t >= month0) {
                const d = new Date(t)
                days[d.getFullYear() * 10000 + d.getMonth() * 100 + d.getDate()] = true
            } else {
                weeks[Math.floor((t / 86400000 + 3) / 7)] = true   // weeks from Monday
            }
        }
        const out = []
        const w = Object.keys(weeks).length, d = Object.keys(days).length
        if (w) out.push({ label: qsTr("Weekly, before"), count: w, countText: String(w), flex: 12, fade: true, latest: false })
        if (d) out.push({ label: qsTr("Daily, for a month"), count: d, countText: String(d), flex: 30, fade: false, latest: false })
        if (hourly) out.push({ label: qsTr("Hourly, today"), count: hourly, countText: qsTr("%1 · latest %2").arg(hourly).arg(clock(latest)), flex: 20, fade: false, latest: true })
        // Nothing today: the newest of the others is the latest
        if (!hourly && out.length) out[out.length - 1].latest = true
        return out
    }

    // ---- actions -----------------------------------------------------------------------------
    function closeDialog() {
        if (dialog === "password") shownPassword = ""
        dialog = ""
        Backup.clearError()
    }
    function openDialog(name) {
        Backup.clearError()
        dialog = name
    }
    function chooseDrive(d) {
        if (!host) return
        host.confirm.ask(qsTr("Back up to “%1”?").arg(d.label),
                         qsTr("Ferrix makes a folder “Ferrix Backup” on it and keeps your backups there, encrypted. Nothing else on the drive changes.")
                         + (Backup.setUp ? " " + qsTr("The backups made so far stay where they are; this starts afresh.") : ""),
                         qsTr("Back up here"), () => { page.dialog = ""; Backup.setUpDrive(d.uuid) }, { danger: false })
    }
    function openExisting(d) {
        const mine = d.backups.find((b) => b.mine)
        existing = { uuid: d.uuid, label: d.label, backups: d.backups, choice: mine ? mine.folder : d.backups[0].folder, canStartNew: !d.hasMine }
        openDialog("existing")
    }
    function pickDrive(d) {
        if (d.hasMine || d.backups.length > 0) openExisting(d)
        else chooseDrive(d)
    }
    function askReveal() {
        if (!host) return
        host.confirm.ask(qsTr("Show your backup password?"),
                         qsTr("Make sure nobody else can see your screen. Your keyring may ask you first."),
                         qsTr("Show it"), () => Backup.revealPassword(), { danger: false })
    }
    function openWhen(item) {
        if (!host) return
        const m = host.menu
        const p = item.mapToItem(m, Math.max(0, item.width - 274), 34)
        m.menuWidth = 260
        awaitingWhen = true
        m.openAt(p.x, p.y, [{ id: "every:60", label: qsTr("Every hour"), checked: Backup.enabled && Backup.every === 60 },
                            { id: "every:1440", label: qsTr("Once a day"), checked: Backup.enabled && Backup.every === 1440 },
                            { separator: true },
                            { id: "every:0", label: qsTr("Only when I click Back up now"), checked: !Backup.enabled }], false)
    }

    // ---- pieces ------------------------------------------------------------------------------
    component LinkText: Text {
        id: lt
        signal clicked()
        color: page.link
        opacity: enabled ? 1 : 0.5
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: lt.clicked()
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    // The drive (or the other computer), drawn in the theme's colours
    component DriveArt: Item {
        id: art
        property bool lit: true
        property bool server: false
        property string label: ""
        readonly property bool mono: page.c.mono
        readonly property bool classic: page.t.style === "unix" || page.t.style === "gray"
        readonly property color body: mono ? "#FFFFFF" : classic ? "#5E6373" : "#334155"
        readonly property color topColor: mono ? "#FFFFFF" : classic ? "#7A7F8E" : "#475569"
        readonly property color line: mono ? "#000000" : classic ? "#2A2D38" : "#1E293B"
        readonly property color led: lit ? (mono ? "#000000" : "#4ADE80") : (mono ? "#FFFFFF" : "#94A3B8")
        readonly property real r: page.c.square ? 0 : 10
        width: 104; height: 84
        // Not plugged in: faded (Mono has only black and white: its light goes out instead)
        opacity: lit || mono ? 1 : 0.6
        Accessible.role: Accessible.Graphic
        Accessible.name: server ? qsTr("%1, over SSH").arg(label) : lit ? qsTr("The drive “%1”, plugged in").arg(label) : qsTr("The drive “%1”, not plugged in").arg(label)
        // A rectangle with round corners, as an SVG path
        function box(x, y, w, h, r) {
            if (r <= 0) return `M${x} ${y}h${w}v${h}h${-w}z`
            return `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}z`
        }
        // Round only at the top
        function band(x, y, w, h, r) {
            if (r <= 0) return `M${x} ${y}h${w}v${h}h${-w}z`
            return `M${x} ${y + h}v${-(h - r)}a${r} ${r} 0 0 1 ${r} ${-r}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - r}z`
        }
        Shape {
            anchors.fill: parent
            visible: !art.server
            preferredRendererType: Shape.CurveRenderer
            ShapePath { fillColor: art.body; strokeColor: art.line; strokeWidth: 2; joinStyle: ShapePath.RoundJoin; PathSvg { path: art.box(8, 10, 88, 64, art.r) } }
            ShapePath { fillColor: art.topColor; strokeColor: "transparent"; strokeWidth: 0; PathSvg { path: art.band(9, 11, 86, 16, Math.max(0, art.r - 1)) } }
            ShapePath { fillColor: "#FFFFFF"; strokeColor: art.line; strokeWidth: 1; PathSvg { path: art.box(20, 38, 64, 22, page.c.square ? 0 : 3) } }
            ShapePath { fillColor: art.led; strokeColor: art.mono || !art.lit ? art.line : "transparent"; strokeWidth: 1; PathSvg { path: "M80.5 19a3.5 3.5 0 1 0 7 0a3.5 3.5 0 1 0 -7 0z" } }
        }
        Text {
            visible: !art.server
            x: 20; y: 38; width: 64; height: 22
            leftPadding: 4; rightPadding: 4
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: art.label
            color: art.mono ? "#000000" : "#0F172A"
            font.family: page.t.font; font.pixelSize: 12; font.weight: Font.DemiBold
        }
        // The other computer: a small server, its bays and its light
        Shape {
            anchors.fill: parent
            visible: art.server
            preferredRendererType: Shape.CurveRenderer
            ShapePath { fillColor: art.body; strokeColor: art.line; strokeWidth: 2; joinStyle: ShapePath.RoundJoin; PathSvg { path: art.box(24, 4, 56, 76, page.c.square ? 0 : 8) } }
            ShapePath { fillColor: art.topColor; strokeColor: art.line; strokeWidth: 1; PathSvg { path: art.box(32, 14, 40, 12, page.c.square ? 0 : 2) + art.box(32, 32, 40, 12, page.c.square ? 0 : 2) } }
            ShapePath { fillColor: art.led; strokeColor: art.mono ? art.line : "transparent"; strokeWidth: 1; PathSvg { path: "M48.5 64a3.5 3.5 0 1 0 7 0a3.5 3.5 0 1 0 -7 0z" } }
        }
    }
    // The tick (or what else) by the title
    component Badge: Rectangle {
        id: badge
        property string kind: "ok"        // ok | bad | warn | busy | idle
        width: 22; height: 22
        radius: page.c.square ? 0 : 11
        color: page.c.mono ? (kind === "idle" ? page.c.bg : page.c.text)
             : kind === "ok" ? page.c.ok : kind === "bad" ? page.c.bad : kind === "warn" ? page.c.warn
             : kind === "busy" ? page.hue.mid : Paint.alpha(page.c.text, 0.3)
        border.width: page.c.mono && kind === "idle" ? 1.5 : 0
        border.color: page.c.text
        PathIcon {
            anchors.centerIn: parent
            size: 13; lineWidth: 3.4
            color: page.c.mono && badge.kind === "idle" ? page.c.text : "#FFFFFF"
            path: badge.kind === "ok" ? "M5 12.5l4.5 4.5L19 7.5"
                : badge.kind === "bad" || badge.kind === "warn" ? "M12 6v7 M12 17.5v.01"
                : badge.kind === "busy" ? "M12 5v11 M7 11l5 5 5-5"
                : "M7 12h10"
        }
    }
    // WHERE / WHAT / WHEN / KEEPS
    component InfoTile: Rectangle {
        id: tile
        property string key
        property string value
        property string sub
        property string action: ""
        property string icon
        signal acted()
        readonly property real need: Math.max(64, tileText.implicitHeight + 24)
        radius: page.c.radius
        color: page.c.card
        border.width: 1
        border.color: page.c.cardBorder
        Rectangle {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            radius: page.c.square ? 0 : 8
            color: page.c.mono ? page.c.bg : page.hue.soft
            border.width: page.c.mono ? 1 : 0
            border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 19; lineWidth: 2; path: tile.icon; color: page.hue.ink }
        }
        Column {
            id: tileText
            x: 62
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (tileLink.visible ? tileLink.implicitWidth + 14 : 0) - 14
            spacing: 1
            Text { text: tile.key; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Text { width: parent.width; wrapMode: Text.Wrap; text: tile.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: tile.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        }
        LinkText {
            id: tileLink
            visible: tile.action !== ""
            enabled: Backup.busy === ""
            anchors.right: parent.right; anchors.rightMargin: 14
            y: 12
            text: tile.action
            font.pixelSize: Theme.fs(12)
            Accessible.name: tile.action + " " + tile.key.toLowerCase()
            onClicked: tile.acted()
        }
    }
    // A choice of one, in a dialog
    component Choice: Item {
        id: ch
        property string label
        property string hint: ""
        property bool checked: false
        signal picked()
        width: parent ? parent.width : 0
        height: chCol.implicitHeight + 4
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: checked
        Accessible.onPressAction: ch.picked()
        Rectangle {
            y: 2
            width: 16; height: 16
            radius: page.c.square ? 0 : 8
            color: "transparent"
            border.width: 1.5
            border.color: ch.checked ? page.t.accent : page.t.muted
            Rectangle { anchors.centerIn: parent; visible: ch.checked; width: 8; height: 8; radius: page.c.square ? 0 : 4; color: page.t.accent }
        }
        Column {
            id: chCol
            x: 26
            width: parent.width - 26
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: ch.label; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: ch.checked ? Font.DemiBold : Font.Normal }
            Text { visible: ch.hint !== ""; width: parent.width; wrapMode: Text.Wrap; text: ch.hint; color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ch.picked() }
    }
    // A dialog over the window, in the theme's pop-up colours. It sits in the
    // window's frame below the menus and confirmations, which it uses.
    component DialogCard: Item {
        id: dlg
        property string name
        property string title
        property int cardWidth: 480
        default property alias content: dCol.data
        parent: page.host ? page.host.picker.parent : null
        anchors.fill: parent
        z: 80
        visible: page.dialog === name
        onVisibleChanged: if (visible) dCard.forceActiveFocus()
        Rectangle { anchors.fill: parent; color: page.t.ovBg }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal
        Glass {
            id: dCard
            kind: "menu"
            anchors.centerIn: parent
            width: Math.min(dlg.cardWidth, dlg.width - 40)
            height: dCol.implicitHeight + 44
            focus: true
            Keys.onEscapePressed: if (Backup.busy !== "setup") page.closeDialog()
            Accessible.role: Accessible.Dialog
            Accessible.name: dlg.title
            Column {
                id: dCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 14
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: dlg.title
                    color: page.t.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
            }
        }
    }
    // A colour in the bar's legend
    component Swatch: Rectangle {
        width: 9; height: 9
        radius: page.c.square ? 0 : 2
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        border.width: page.c.mono ? 1 : 0
        border.color: page.c.text
    }
    component DialogText: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: page.t.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        lineHeight: 1.1
    }
    component DialogError: Text {
        visible: Backup.error !== ""
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        text: Backup.error
        color: page.c.bad
        font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    // ================= what went wrong (outside a dialog) =================
    Text {
        visible: Backup.error !== "" && page.dialog === ""
        width: parent.width; wrapMode: Text.Wrap
        text: Backup.error
        color: page.c.bad
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ================= not set up yet: a first-run card =================
    PageHero {
        visible: !Backup.setUp
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 14
            Row {
                width: parent.width
                spacing: 18
                DriveArt { lit: false; label: qsTr("Backup") }
                Column {
                    width: parent.width - 104 - 18
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Keep copies of your files on a drive")
                        color: page.c.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Plug in a USB drive or a disk, and choose it below. Ferrix copies your home folder to it every hour while it’s plugged in, and keeps older versions too: hourly ones for a day, daily ones for a month, then weekly ones.")
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: page.hue.line }
            Repeater {
                model: [
                    { icon: "M5 11h14v10H5z M8 11V7a4 4 0 0 1 8 0v4 M12 15v2",
                      text: qsTr("Encrypted. Ferrix makes a strong password and shows it to you once, to write down; your keyring keeps it, so backups run by themselves.") },
                    { icon: "M3 7h7l2 2h9v10H3z",
                      text: qsTr("Your home folder, without Downloads, the Trash and apps’ caches. You can change what’s left out.") },
                    { icon: "M3 12a9 9 0 1 0 3-6.7 M3 4v5h5",
                      text: qsTr("Get a file back as it was on any of those days: it comes back beside today’s, never over it.") }]
                delegate: Item {
                    required property var modelData
                    width: parent.width
                    height: Math.max(20, pointText.implicitHeight)
                    PathIcon { y: 1; size: 18; lineWidth: 2; path: parent.modelData.icon; color: page.hue.ink }
                    Text {
                        id: pointText
                        x: 30; width: parent.width - 30
                        wrapMode: Text.Wrap
                        text: parent.modelData.text
                        color: page.c.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
        }
    }
    Text {
        visible: !Backup.setUp
        text: qsTr("DRIVES PLUGGED IN NOW")
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5
    }
    Card {
        visible: !Backup.setUp
        width: parent.width
        Repeater {
            model: Backup.drives
            delegate: Item {
                id: driveRow
                required property var modelData
                required property int index
                readonly property var d: modelData
                readonly property bool usable: d.uuid !== "" && !d.readOnly
                width: parent.width
                height: 64
                Rectangle { visible: driveRow.index > 0; width: parent.width; height: 1; color: page.c.divider }
                Item {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: 44; height: 36
                    FileIcon { kind: "drive"; width: 68; height: 56; scale: 44 / 68; transformOrigin: Item.TopLeft }
                }
                Column {
                    x: 70
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - driveActs.width - 28
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: driveRow.d.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: page.driveFacts(driveRow.d); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Row {
                    id: driveActs
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton {
                        visible: driveRow.d.backups.length > 0
                        fontSize: 12
                        primary: driveRow.d.hasMine
                        enabled: driveRow.usable && Backup.busy === ""
                        text: driveRow.d.hasMine ? qsTr("Use its backup…") : qsTr("Use a backup on it…")
                        onClicked: page.openExisting(driveRow.d)
                    }
                    PushButton {
                        visible: !driveRow.d.hasMine
                        fontSize: 12
                        primary: true
                        enabled: driveRow.usable && Backup.busy === ""
                        text: qsTr("Back up here")
                        onClicked: page.chooseDrive(driveRow.d)
                    }
                }
            }
        }
        Item {
            visible: Backup.drives.length === 0
            width: parent.width
            height: 64
            Rectangle {
                anchors.fill: parent; anchors.margins: 10
                radius: page.c.itemRadius
                color: "transparent"
                border.width: 1.5
                border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.22)
                Text {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Plug in a USB drive or a disk: it shows here when it’s ready.")
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
    Row {
        visible: !Backup.setUp
        spacing: 16
        LinkText { text: qsTr("Or back up to another computer, over SSH…"); onClicked: page.openDialog("server") }
        Text {
            visible: Backup.busy === "setup"
            text: qsTr("Setting up the backup…")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ================= how it's going =================
    PageHero {
        id: hero
        visible: Backup.setUp
        width: parent.width
        hue: page.hueColor
        padding: 16
        Accessible.role: Accessible.Grouping
        Accessible.name: page.title
        Column {
            width: parent.width
            spacing: 14
            Item {
                width: parent.width
                height: Math.max(84, words.implicitHeight, heroButtons.implicitHeight)
                DriveArt {
                    id: heroArt
                    anchors.verticalCenter: parent.verticalCenter
                    lit: page.plugged
                    server: page.server
                    label: page.where.label || ""
                }
                Column {
                    id: words
                    x: heroArt.width + 18
                    width: parent.width - x - heroButtons.width - 18
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Item {
                        width: parent.width
                        height: Math.max(22, titleText.implicitHeight)
                        Badge { kind: page.badgeKind; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            id: titleText
                            x: 30
                            width: parent.width - x
                            anchors.verticalCenter: parent.verticalCenter
                            wrapMode: Text.Wrap
                            text: page.title
                            color: page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.details
                        color: page.mode === "failed" ? page.c.text : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        visible: page.notes !== ""
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.notes
                        color: page.warnInk
                        font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        visible: page.mode === "failed" && ["locked", "password", "password-missing"].indexOf(page.st.lastErrorKind) >= 0
                        spacing: 16
                        LinkText {
                            visible: page.st.lastErrorKind === "locked"
                            enabled: Backup.busy === ""
                            text: Backup.busy === "unlock" ? qsTr("Unlocking…") : qsTr("Unlock it")
                            onClicked: Backup.unlock()
                        }
                        LinkText {
                            visible: page.st.lastErrorKind === "password" || page.st.lastErrorKind === "password-missing"
                            text: qsTr("Type the password…")
                            onClicked: page.openDialog("retype")
                        }
                    }
                    // Progress, or the drive's room
                    Item {
                        visible: page.showProgress || page.showRoom
                        width: parent.width
                        height: 14
                        Rectangle {
                            y: 4
                            width: parent.width; height: 10
                            radius: page.c.square ? 0 : 2
                            clip: true
                            color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)
                            border.width: page.c.mono ? 1 : 0
                            border.color: page.c.text
                            Accessible.role: Accessible.ProgressBar
                            Accessible.name: page.showProgress ? qsTr("Backed up %1%").arg(Math.floor(page.st.percent * 100))
                                                               : qsTr("On the drive: backups %1, free %2").arg(Backup.bytes(Math.max(0, page.repoBytes))).arg(Backup.bytes(page.where.free || 0))
                            Rectangle {
                                width: parent.width * (page.showProgress ? Math.min(1, page.st.percent) : page.usedShare)
                                height: parent.height
                                color: page.fill
                                Behavior on width { enabled: page.showProgress; NumberAnimation { duration: Theme.durSlow } }
                            }
                            // Everything else on the drive
                            Item {
                                visible: page.showRoom && page.otherShare > 0.005
                                x: parent.width * page.usedShare
                                width: parent.width * page.otherShare
                                height: parent.height
                                clip: true
                                Rectangle { anchors.fill: parent; visible: !page.c.mono; color: Paint.alpha(page.c.text, 0.25) }
                                Row {   // hatched, in black and white
                                    visible: page.c.mono
                                    spacing: 2
                                    Repeater { model: page.c.mono ? Math.ceil(parent.parent.width / 3) : 0; delegate: Rectangle { width: 1; height: 10; color: page.c.text } }
                                }
                            }
                        }
                    }
                    Item {
                        visible: page.showRoom
                        width: parent.width
                        height: legend.implicitHeight
                        Row {
                            id: legend
                            spacing: 14
                            Row {
                                visible: page.repoBytes >= 0
                                spacing: 5
                                Swatch { color: page.fill }
                                Text { text: qsTr("Backups %1").arg(Backup.bytes(Math.max(0, page.repoBytes))); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            Row {
                                visible: page.otherShare >= 0.02
                                spacing: 5
                                Swatch { color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.25) }
                                Text { text: qsTr("Other files %1").arg(Backup.bytes(page.otherShare * page.total)); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            Row {
                                spacing: 5
                                Swatch { color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1) }
                                Text { text: qsTr("Free %1").arg(Backup.bytes(page.where.free || 0)); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                        Text {
                            anchors.right: parent.right
                            width: Math.max(0, Math.min(implicitWidth, parent.width - legend.implicitWidth - 14))
                            elide: Text.ElideLeft
                            text: qsTr("%1 · %2").arg(page.where.place || "").arg(Backup.bytes(page.total))
                            color: page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Text {
                        visible: page.server && page.repoBytes > 0 && !page.showProgress
                        text: qsTr("The backups take %1 on %2.").arg(Backup.bytes(page.repoBytes)).arg(page.where.host || "")
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Column {
                    id: heroButtons
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    readonly property real w: Math.max(nowButton.implicitWidth, restoreButton.implicitWidth)
                    PushButton {
                        id: nowButton
                        width: heroButtons.w
                        height: 32
                        primary: !page.running
                        text: page.running ? qsTr("Stop") : page.mode === "failed" ? qsTr("Try again") : qsTr("Back up now")
                        // A backup that hasn't said it's running yet can't be stopped yet
                        enabled: page.running ? page.st.running === true : page.plugged && Backup.busy === ""
                        onClicked: page.running ? Backup.stop() : Backup.backUpNow()
                    }
                    PushButton {
                        id: restoreButton
                        width: heroButtons.w
                        text: qsTr("Restore a file…")
                        enabled: page.plugged && (page.times.length > 0 || Backup.loadingSnapshots)
                        onClicked: restore.open()
                    }
                }
            }

            // What you can go back to: the keeping rule, drawn
            Column {
                visible: page.spans.length > 0
                width: parent.width
                spacing: 8
                Rectangle { width: parent.width; height: 1; color: page.hue.line }
                Item { width: 1; height: 3 }
                Item {
                    width: parent.width
                    height: backTitle.implicitHeight
                    Text {
                        id: backTitle
                        text: qsTr("What you can go back to")
                        color: page.c.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        x: backTitle.implicitWidth + 8
                        width: parent.width - x
                        anchors.baseline: backTitle.baseline
                        elide: Text.ElideRight
                        text: (page.times.length === 1 ? qsTr("1 backup.") : qsTr("%1 backups.").arg(page.times.length))
                              + (page.server ? "" : " " + qsTr("The oldest go first when the drive fills up."))
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Row {
                    id: spanRow
                    width: parent.width
                    spacing: 22
                    readonly property real flexTotal: page.spans.reduce((a, s) => a + s.flex, 0)
                    Repeater {
                        model: page.spans
                        delegate: Column {
                            id: span
                            required property var modelData
                            width: (spanRow.width - spanRow.spacing * (page.spans.length - 1)) * modelData.flex / spanRow.flexTotal
                            spacing: 6
                            Accessible.role: Accessible.StaticText
                            Accessible.name: modelData.label + ": " + modelData.countText
                            Item {
                                id: dots
                                width: parent.width
                                height: 14
                                // As many as fit; the newest last
                                readonly property int shown: Math.max(1, Math.min(span.modelData.count, Math.floor(width / 9)))
                                readonly property real lastSize: span.modelData.latest ? 13 : 7
                                Repeater {
                                    model: dots.shown
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property bool latest: span.modelData.latest && index === dots.shown - 1
                                        readonly property real dot: latest ? 13 : 7
                                        x: dots.shown === 1 ? dots.width - dot : (index === dots.shown - 1 ? dots.width - dot : index * (dots.width - dots.lastSize) / (dots.shown - 1))
                                        y: (dots.height - dot) / 2
                                        width: dot; height: dot
                                        radius: page.c.square ? 0 : dot / 2
                                        color: latest ? (page.dark ? page.c.bg : "#FFFFFF") : page.fill
                                        border.width: latest ? 3 : 0
                                        border.color: page.fill
                                        opacity: span.modelData.fade && dots.shown > 1 ? 0.35 + 0.65 * index / (dots.shown - 1) : 1
                                    }
                                }
                            }
                            Rectangle { width: parent.width; height: 2; color: page.hue.line }
                            Item {
                                width: parent.width
                                height: spanLabel.implicitHeight
                                Text {
                                    id: spanLabel
                                    width: parent.width - spanCount.implicitWidth - 6
                                    elide: Text.ElideRight
                                    text: span.modelData.label
                                    color: page.c.mono ? page.c.text : page.hue.ink
                                    font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                }
                                Text {
                                    id: spanCount
                                    anchors.right: parent.right
                                    text: span.modelData.countText
                                    color: page.c.muted
                                    font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                        }
                    }
                }
            }
            Text {
                visible: page.spans.length === 0 && Backup.loadingSnapshots
                text: qsTr("Looking at the backups on the drive…")
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ================= where, what, when, keeps =================
    Grid {
        id: tiles
        visible: Backup.setUp
        width: parent.width
        columns: 2
        columnSpacing: 10
        rowSpacing: 10
        readonly property real tileWidth: (width - columnSpacing) / 2
        InfoTile {
            id: whereTile
            width: tiles.tileWidth
            height: Math.max(need, whatTile.need)
            key: qsTr("WHERE")
            icon: page.server ? "M4 4h16v6H4z M4 14h16v6H4z M8 7h.01 M8 17h.01" : "M3 8h18v9H3z M7 12.5h.01 M3 8l2.5-4h13L21 8"
            value: page.server ? qsTr("%1, over SSH").arg(page.where.host || "")
                 : (page.where.size > 0 ? qsTr("%1 · %2").arg(page.where.place || "").arg(Backup.bytes(page.where.size)) : (page.where.place || ""))
            sub: page.server ? qsTr("Or a drive, plugged into this computer")
               : page.plugged ? qsTr("Plugged in now. Or another computer, over SSH") : qsTr("Not plugged in now. Or another computer, over SSH")
            action: qsTr("Change…")
            onActed: page.openDialog("where")
        }
        InfoTile {
            id: whatTile
            width: tiles.tileWidth
            height: Math.max(need, whereTile.need)
            key: qsTr("WHAT")
            icon: "M3 7h7l2 2h9v10H3z"
            value: page.st.homeBytes > 0 ? qsTr("Your home folder · %1").arg(Backup.bytes(page.st.homeBytes)) : qsTr("Your home folder")
            sub: {
                const names = Backup.leaveOut.map((p) => p.split("/").pop())
                const all = names.concat([qsTr("the Trash"), qsTr("apps’ caches")])
                return qsTr("Except %1").arg(all.slice(0, -1).join(", ") + " " + qsTr("and") + " " + all[all.length - 1])
            }
            action: qsTr("Choose…")
            onActed: page.openDialog("what")
        }
        InfoTile {
            id: whenTile
            width: tiles.tileWidth
            height: Math.max(need, keepTile.need)
            key: qsTr("WHEN")
            icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2"
            value: !Backup.enabled ? qsTr("Only when you click Back up now")
                 : Backup.every >= 1440 ? (page.server ? qsTr("Once a day") : qsTr("Once a day, while it’s plugged in"))
                 : (page.server ? qsTr("Every hour") : qsTr("Every hour while it’s plugged in"))
            sub: !Backup.enabled ? qsTr("Backups don’t run by themselves")
               : page.server ? qsTr("While this computer is on and can reach it") : qsTr("And when you plug it in, if one is due")
            action: qsTr("Change…")
            onActed: page.openWhen(whenTile)
        }
        InfoTile {
            id: keepTile
            width: tiles.tileWidth
            height: Math.max(need, whenTile.need)
            key: qsTr("KEEPS")
            icon: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5"
            value: qsTr("Hourly for a day, daily for a month, then weekly")
            sub: page.server ? qsTr("Weekly ones for ten years") : qsTr("For as long as the drive has room")
        }
    }

    // ================= the password =================
    Rectangle {
        visible: Backup.setUp
        width: parent.width
        height: Math.max(36, lockText.implicitHeight) + 26
        radius: page.c.radius
        color: page.c.mono ? page.c.bg : Paint.alpha("#F59E0B", page.dark ? 0.12 : 0.13)
        border.width: 1
        border.color: page.c.mono ? page.c.text : Paint.alpha("#D97706", 0.4)
        Rectangle {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            radius: page.c.square ? 0 : 18
            color: page.c.mono ? page.c.bg : Paint.alpha("#F59E0B", 0.18)
            border.width: page.c.mono ? 1 : 0
            border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.1; path: "M5 11h14v10H5z M8 11V7a4 4 0 0 1 8 0v4 M12 15v2"; color: page.warnInk }
        }
        Column {
            id: lockText
            x: 66
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - showLink.implicitWidth - 32
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Encrypted with your backup password"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                lineHeight: 1.1
                text: qsTr("It’s kept in your keyring, so backups run by themselves. Write it down somewhere safe: on a new computer nobody can read this backup without it, not even you.")
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        LinkText {
            id: showLink
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            enabled: Backup.busy === ""
            text: Backup.busy === "password" ? qsTr("Asking the keyring…") : qsTr("Show the password…")
            onClicked: page.askReveal()
        }
    }

    // ================= older versions, on this computer =================
    VersionsCard { width: parent.width; host: page.host }

    // ================= Restore a file =================
    RestoreDialog { id: restore; host: page.host }

    // ================= Where to back up =================
    DialogCard {
        name: "where"
        title: qsTr("Where to back up")
        cardWidth: 540
        DialogText { text: qsTr("Drives plugged in now. The backups made so far stay where they are; another place starts afresh.") }
        Column {
            width: parent.width
            Repeater {
                model: Backup.drives
                delegate: Item {
                    id: choiceRow
                    required property var modelData
                    required property int index
                    readonly property var d: modelData
                    width: parent.width
                    height: 54
                    Rectangle { visible: choiceRow.index > 0; width: parent.width; height: 1; color: page.t.divider }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - pickButton.width - 12
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: choiceRow.d.label; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: page.driveFacts(choiceRow.d); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    DialogButton {
                        id: pickButton
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !choiceRow.d.current
                        enabled: choiceRow.d.uuid !== "" && !choiceRow.d.readOnly && Backup.busy === ""
                        text: choiceRow.d.hasMine ? qsTr("Use its backup…") : choiceRow.d.backups.length > 0 ? qsTr("Choose…") : qsTr("Back up here")
                        onClicked: page.pickDrive(choiceRow.d)
                    }
                }
            }
            DialogText {
                visible: Backup.drives.length === 0
                text: qsTr("No drive is plugged in. Plug one in: it shows here when it’s ready.")
            }
        }
        DialogError {}
        Item {
            width: parent.width
            height: whereClose.height
            DialogButton { text: qsTr("Another computer, over SSH…"); onClicked: page.openDialog("server") }
            DialogButton { id: whereClose; anchors.right: parent.right; text: qsTr("Close"); onClicked: page.closeDialog() }
        }
    }

    // ================= Use the backup that's on a drive =================
    DialogCard {
        id: existingDialog
        name: "existing"
        title: qsTr("Use the backup on “%1”").arg(page.existing.label || "")
        cardWidth: 480
        readonly property var backups: page.existing.backups || []
        readonly property bool fresh: page.existing.choice === ""
        onVisibleChanged: if (visible) {
            existingPassword.text = ""
            Qt.callLater(() => existingPassword.input.forceActiveFocus())
        }
        function go() {
            if (Backup.busy !== "") return
            if (existingDialog.fresh) {
                page.dialog = ""
                page.chooseDrive({ uuid: page.existing.uuid, label: page.existing.label })
            } else if (existingPassword.text !== "") {
                Backup.useDrive(page.existing.uuid, page.existing.choice, existingPassword.text)
            }
        }
        DialogText {
            text: existingDialog.fresh ? qsTr("A backup of its own for this computer, beside the others on the drive; theirs stay as they are.")
                                       : qsTr("Type its backup password: the one Ferrix showed when the backup was made. Your keyring keeps it from now on, and new backups go there too.")
        }
        Column {
            visible: existingDialog.backups.length > 1 || page.existing.canStartNew === true
            width: parent.width
            spacing: 8
            Repeater {
                model: existingDialog.backups
                delegate: Choice {
                    required property var modelData
                    label: modelData.mine ? qsTr("This computer’s backup (%1)").arg(modelData.name) : qsTr("The backup from %1").arg(modelData.name)
                    checked: page.existing.choice === modelData.folder
                    onPicked: page.existing = Object.assign({}, page.existing, { choice: modelData.folder })
                }
            }
            Choice {
                visible: page.existing.canStartNew === true
                label: qsTr("A new backup, for this computer")
                checked: existingDialog.fresh
                onPicked: page.existing = Object.assign({}, page.existing, { choice: "" })
            }
        }
        DialogField {
            id: existingPassword
            visible: !existingDialog.fresh
            width: parent.width
            secret: true
            placeholder: qsTr("Backup password")
            name: qsTr("Backup password")
            onAccepted: existingDialog.go()
        }
        DialogError {}
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Cancel"); enabled: Backup.busy !== "setup"; onClicked: page.closeDialog() }
            DialogButton {
                primary: true
                enabled: Backup.busy === "" && (existingDialog.fresh || existingPassword.text !== "")
                text: Backup.busy === "setup" ? qsTr("Checking…") : existingDialog.fresh ? qsTr("Back up here…") : qsTr("Use this backup")
                onClicked: existingDialog.go()
            }
        }
    }

    // ================= Another computer, over SSH =================
    DialogCard {
        id: serverDialog
        name: "server"
        title: qsTr("Back up to another computer")
        cardWidth: 500
        property bool there: false     // a backup that's there already
        readonly property string target: Backup.serverTarget(serverLogin.text, serverFolder.text)
        onVisibleChanged: if (visible) {
            serverLogin.text = ""
            serverFolder.text = ""
            serverPassword.text = ""
            serverDialog.there = false
            Qt.callLater(() => serverLogin.input.forceActiveFocus())
        }
        function go() {
            if (Backup.busy !== "" || serverDialog.target === "") return
            if (serverDialog.there) {
                if (serverPassword.text !== "") Backup.useServer(serverDialog.target, serverPassword.text)
            } else {
                Backup.setUpServer(serverDialog.target)
            }
        }
        DialogText {
            text: qsTr("Over SSH, with SFTP. Backups run by themselves, so the other computer must accept this one’s SSH key without a password (ssh-copy-id sets that up), and know it already.")
        }
        Column {
            width: parent.width
            spacing: 5
            Text { text: qsTr("Computer"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            DialogField { id: serverLogin; width: parent.width; placeholder: qsTr("you@nas.local"); name: qsTr("Computer"); onAccepted: serverFolder.input.forceActiveFocus() }
        }
        Column {
            width: parent.width
            spacing: 5
            Text { text: qsTr("Folder there"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            DialogField { id: serverFolder; width: parent.width; mono: true; placeholder: "/srv/backup/" + Backup.hostName; name: qsTr("Folder there"); onAccepted: serverDialog.go() }
        }
        Column {
            width: parent.width
            spacing: 8
            Choice { label: qsTr("A new backup"); hint: qsTr("Ferrix makes its password and shows it to you once."); checked: !serverDialog.there; onPicked: serverDialog.there = false }
            Choice { label: qsTr("One that’s there already"); hint: qsTr("Type its password."); checked: serverDialog.there; onPicked: serverDialog.there = true }
        }
        DialogField {
            id: serverPassword
            visible: serverDialog.there
            width: parent.width
            secret: true
            placeholder: qsTr("Backup password")
            name: qsTr("Backup password")
            onAccepted: serverDialog.go()
        }
        DialogError {}
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Cancel"); enabled: Backup.busy !== "setup"; onClicked: page.closeDialog() }
            DialogButton {
                primary: true
                enabled: Backup.busy === "" && serverDialog.target !== "" && (!serverDialog.there || serverPassword.text !== "")
                text: Backup.busy === "setup" ? qsTr("Connecting…") : serverDialog.there ? qsTr("Use this backup") : qsTr("Back up there")
                onClicked: serverDialog.go()
            }
        }
    }

    // ================= What to back up =================
    DialogCard {
        id: whatDialog
        name: "what"
        title: qsTr("What to back up")
        cardWidth: 460
        property var folders: []
        onVisibleChanged: if (visible) whatDialog.folders = Backup.homeFolders()
        function toggle(i) {
            const list = whatDialog.folders.slice()
            list[i] = Object.assign({}, list[i], { leftOut: !list[i].leftOut })
            whatDialog.folders = list
        }
        DialogText {
            text: qsTr("Your home folder, except the folders you untick here. Apps’ settings (the hidden folders) are always in; the Trash and apps’ caches are always out.")
        }
        Flickable {
            visible: whatDialog.folders.length > 0
            width: parent.width
            height: Math.min(300, whatList.implicitHeight)
            contentHeight: whatList.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: whatList
                width: parent.width
                Repeater {
                    model: whatDialog.folders
                    delegate: Item {
                        id: folderRow
                        required property var modelData
                        required property int index
                        readonly property bool on: !modelData.leftOut
                        width: whatList.width
                        height: 32
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: modelData.name
                        Accessible.checked: on
                        Accessible.onToggleAction: whatDialog.toggle(folderRow.index)
                        Rectangle {
                            x: 2
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16
                            radius: page.c.square ? 0 : 4
                            color: folderRow.on ? (page.c.mono ? "#000000" : page.t.accent) : "transparent"
                            border.width: folderRow.on ? 0 : 1.5
                            border.color: page.t.muted
                            PathIcon { anchors.centerIn: parent; visible: folderRow.on; size: 10; lineWidth: 3.6; path: "M5 12.5l4.5 4.5L19 7.5"; color: page.c.mono ? "#FFFFFF" : page.t.onAccent }
                        }
                        Item {
                            x: 28
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22; height: 18
                            FileIcon { kind: "folder"; width: 68; height: 56; scale: 22 / 68; transformOrigin: Item.TopLeft }
                        }
                        Text {
                            x: 58
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x
                            elide: Text.ElideRight
                            text: folderRow.modelData.name
                            color: page.t.text
                            opacity: folderRow.on ? 1 : 0.6
                            font.family: page.t.font; font.pixelSize: Theme.fs(13)
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: whatDialog.toggle(folderRow.index) }
                    }
                }
            }
        }
        DialogText {
            visible: whatDialog.folders.length === 0
            text: qsTr("Your home folder has no folders of its own yet: all of it is backed up.")
        }
        DialogError {}
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Cancel"); onClicked: page.closeDialog() }
            DialogButton {
                primary: true
                text: qsTr("Save")
                onClicked: {
                    Backup.setLeaveOut(whatDialog.folders.filter((f) => f.leftOut).map((f) => f.rel))
                    if (Backup.error === "") page.closeDialog()
                }
            }
        }
    }

    // ================= The password, shown =================
    DialogCard {
        name: "password"
        title: page.passwordFresh ? qsTr("Write down your backup password") : qsTr("Your backup password")
        cardWidth: 500
        DialogText {
            text: page.passwordFresh
                  ? qsTr("Ferrix shows it this once. Keep it somewhere safe, away from this computer: on another computer, or if this one’s keyring is ever lost, nobody can read your backups without it, not even you.")
                  : qsTr("Keep it somewhere safe, away from this computer: on another computer nobody can read your backups without it, not even you.")
        }
        Rectangle {
            width: parent.width
            height: passwordText.implicitHeight + 28
            radius: page.c.square ? 0 : 8
            color: page.t.fieldBg
            border.width: 1
            border.color: page.t.fieldBorder
            Text {
                id: passwordText
                anchors.centerIn: parent
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                // On one line, smaller if need be (it wrapped one letter onto a second line)
                wrapMode: Text.NoWrap
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.fs(12)
                text: page.shownPassword
                color: page.t.fieldText
                font.family: page.t.monoFont; font.pixelSize: Theme.fs(19); font.letterSpacing: 1
                // Read out a character at a time
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Backup password: %1").arg(page.shownPassword.split("").join(" "))
            }
        }
        DialogText {
            visible: page.passwordFresh
            text: qsTr("The first backup has started. Your keyring keeps the password, so backups run by themselves; “Show the password…” shows it again, after asking.")
        }
        Row {
            anchors.right: parent.right
            DialogButton {
                primary: true
                text: page.passwordFresh ? qsTr("I’ve written it down") : qsTr("Done")
                onClicked: page.closeDialog()
            }
        }
    }

    // ================= The password, typed again =================
    DialogCard {
        id: retypeDialog
        name: "retype"
        title: qsTr("Type the backup password")
        cardWidth: 460
        onVisibleChanged: if (visible) {
            retypePassword.text = ""
            Qt.callLater(() => retypePassword.input.forceActiveFocus())
        }
        function go() { if (retypePassword.text !== "" && Backup.busy === "") Backup.retypePassword(retypePassword.text) }
        DialogText {
            text: qsTr("Your keyring hasn’t got it, or it doesn’t open the backup. Type the password Ferrix showed when the backup was made: your keyring keeps it again.")
        }
        DialogField {
            id: retypePassword
            width: parent.width
            secret: true
            placeholder: qsTr("Backup password")
            name: qsTr("Backup password")
            onAccepted: retypeDialog.go()
        }
        DialogError {}
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Cancel"); enabled: Backup.busy !== "setup"; onClicked: page.closeDialog() }
            DialogButton {
                primary: true
                enabled: Backup.busy === "" && retypePassword.text !== ""
                text: Backup.busy === "setup" ? qsTr("Checking…") : qsTr("Use it")
                onClicked: retypeDialog.go()
            }
        }
    }
}
