import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Updates & Recovery (the canvas board "Updates: downloaded
// quietly, switched to when you restart"). Zirah keeps two copies of
// itself: an update is downloaded into the copy not in use, and a restart
// switches over; a version that doesn't start three times sends the computer
// back to the other copy by itself. One page whose top card follows where
// that stands (up to date, downloading, ready, updated, went back by itself),
// the two copies drawn below it, and the ways to recover; "All history…"
// opens every version this computer ran. It all comes from Zirah's update
// service (UpdatesInfo, src/updated). A build without it (not sealed) gets a
// calm page saying updates come with the sealed Zirah; recovery mode works
// either way. The ways to recover: recovery mode, "Save a report…" (what an
// update or a start looked like, names left out, saved where the person picks:
// ReportDialog), "Reset this computer…" (Zirah installed on a disk: every
// account and file erased, Welcome again: ResetDialog) and "Recovery key…".
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool dark: Paint.isDark(c)
    readonly property bool mono: c.mono
    readonly property var hue: Paint.hue("#10B981", t, c)
    readonly property var about: ControlPanel.about

    // ---- colours ---------------------------------------------------------------------------
    // The deep top cards: green, or amber when an update didn't start
    readonly property color greenHue: t.style === "unix" ? "#2F7D32" : t.style === "gray" ? "#1E7B1E" : "#0E9F6E"
    readonly property color amberHue: t.style === "unix" ? "#A0620E" : "#C2610C"
    readonly property color greenInk: Paint.mix(greenHue, "#0F172A", 0.5)
    readonly property color amberInk: Paint.mix("#C2610C", "#0F172A", 0.5)
    readonly property var greenDeep: Paint.deep(greenHue, t, c)
    readonly property color acc: mono ? c.text : dark ? "#60A5FA" : c.accent
    readonly property color link: mono ? c.text : c.accent
    readonly property color tileColor: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.06) : t.style === "unix" ? "#D3D6DE" : "#FFFFFF"
    readonly property color ringOff: mono ? c.text : dark ? Qt.rgba(1, 1, 1, 0.14) : t.style === "unix" ? "#5E6373" : t.style === "gray" ? "#888888" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
    readonly property color track: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.12) : t.style === "unix" ? "#9EA3B2" : t.style === "gray" ? "#CCCCCC" : Qt.rgba(0.06, 0.09, 0.16, 0.08)
    readonly property color faintLine: mono ? c.text : dark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0.06, 0.09, 0.16, 0.15)
    readonly property color dimDot: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.35) : "#CBD5E1"
    // A status's colours: ok, warn, bad, info, none
    function toneInk(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#4ADE80" : t.style === "unix" ? "#2F7D32" : t.style === "gray" ? "#1E7B1E" : "#15803D"
        if (kind === "warn") return dark ? "#FBBF24" : "#B45309"
        if (kind === "bad") return dark ? "#F87171" : c.bad
        if (kind === "info") return acc
        return c.muted
    }
    function toneFill(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#22C55E" : t.style === "unix" ? "#2F7D32" : "#16A34A"
        if (kind === "warn") return "#F59E0B"
        if (kind === "bad") return dark ? "#EF4444" : c.bad
        if (kind === "info") return dark ? "#3B82F6" : c.accent
        return dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8"
    }
    function toneSoft(kind) {
        if (mono) return c.bg
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", dark ? 0.14 : 0.12)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#F59E0B", 0.14)
        if (kind === "bad") return Paint.alpha(dark ? "#F87171" : c.bad, dark ? 0.12 : 0.08)
        if (kind === "info") return Paint.alpha(acc, dark ? 0.16 : 0.1)
        return dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.06, 0.09, 0.16, 0.06)
    }
    function toneLine(kind) {
        if (mono) return c.text
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", 0.4)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#D97706", 0.45)
        if (kind === "info") return Paint.alpha(acc, 0.45)
        return dark ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(0.06, 0.09, 0.16, 0.25)
    }

    // ---- drawings ----------------------------------------------------------------------------
    readonly property string shieldD: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"
    readonly property string checkD: "M5 12.5l4.5 4.5L19 7.5"
    readonly property string sparkD: "M12 3l1.9 5.1L19 10l-5.1 1.9L12 17l-1.9-5.1L5 10l5.1-1.9z M18.5 15.5l.7 1.8 1.8.7-1.8.7-.7 1.8-.7-1.8-1.8-.7 1.8-.7z"
    readonly property string undoD: "M9 14l-5-5 5-5 M4 9h10a6 6 0 0 1 0 12h-3"
    readonly property string againD: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5"
    readonly property string pauseD: "M8 5v14 M16 5v14"
    readonly property string powerD: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0"
    readonly property string clockD: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18 M12 7v5l3 2"
    // A rectangle with round corners, as an SVG path
    function box(x, y, w, h, r) {
        if (r <= 0) return `M${x} ${y}h${w}v${h}h${-w}z`
        r = Math.min(r, w / 2, h / 2)
        return `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}z`
    }

    // ---- where updates stand (the service's Status()) ----------------------------------------
    readonly property var s: UpdatesInfo.status
    readonly property string current: s.Current || page.about.version || ""
    // The running version as os-release names it ("0.9 Beta" for 0.9.0 in a
    // beta, scripts/release.conf); other versions by their number
    readonly property string currentShown: page.about.os && page.about.os.startsWith("Zirah ") && current === page.about.version
                                           ? page.about.os.slice("Zirah ".length) : current
    readonly property string previous: s.Previous || ""
    readonly property string available: s.Available || ""
    readonly property string ready: s.Ready || ""
    readonly property string uState: s.State || "idle"          // idle | checking | downloading | ready | error
    readonly property string wentBack: s.WentBack || ""
    readonly property string userWentBack: s.UserWentBack || ""
    readonly property int progress: Math.max(0, Math.min(100, Math.round(s.Progress || 0)))
    readonly property real size: s.Size || 0
    // What the ready update really took to download (pieces it didn't have),
    // from the last downloads; 0 when not known (the banner then says the size)
    readonly property real readyFetched: {
        const e = (s.Downloads || []).find(d => d.version === page.ready)
        return e && typeof e.bytes === "number" && e.bytes > 0 ? e.bytes : 0
    }
    readonly property var notes: s.Notes || []
    readonly property var hist: s.History || []
    readonly property var skipped: s.Skipped || []
    readonly property var tryList: s.WentBackTries || []
    readonly property var trial: s.Trial || null
    // An update downloaded but waiting for its system add-ons (e.g. the NVIDIA
    // driver for that version): { version, addons: [names], since, security, size }
    readonly property var held: s.Held || ({})
    readonly property var heldTitles: {
        Addons.list
        return (held.addons || []).map(n => (Addons.get(n).title || n))
    }
    readonly property bool heldMany: heldTitles.length > 1
    readonly property string heldWhat: heldTitles.length === 1 ? qsTr("the %1 add-on").arg(heldTitles[0]) : qsTr("%1 add-ons").arg(heldTitles.length)
    readonly property int heldDays: held.since ? Math.max(0, Math.floor((now / 1000 - held.since) / 86400)) : 0
    // A copy's add-on line: "NVIDIA driver add-on for 0.6.1: in use"
    function addonLine(sl, isMine) {
        const known = Addons.list   // (read again once the add-ons' titles are in)
        const list = sl.addons || []
        if (!list.length || !sl.version) return null
        const a = list[0], title = Addons.get(a.name).short || a.name   // "NVIDIA" (addontexts.h: shortTitle)
        // (the copy's version is on the line above)
        if (!a.here) return { text: qsTr("%1 add-on: not yet").arg(title), ok: false }
        return { text: qsTr("%1 add-on: %2").arg(title).arg(isMine ? qsTr("in use") : qsTr("here")), ok: true }
    }
    readonly property bool checking: uState === "checking" || UpdatesInfo.pending === "check"
    readonly property bool failed: uState === "error" && (s.Error || "") !== ""
    // ---- smaller updates: only the pieces this computer doesn't have --------------------------
    // How the download goes ({ mode: pieces | whole, step, fetched, toDownload, thisCopy,
    // secondCopy, map, reason, ... }) and what the update coming costs ({ download, whole, addons })
    readonly property var dl: s.Download || null
    readonly property var est: s.Estimate || ({})
    readonly property bool pieced: !!dl && dl.mode === "pieces"
    // (pieces still coming: the second copy is written only at the end)
    readonly property bool piecesFirst: pieced && dl.step !== "writing"
    // The pieces didn't match (or the server sent none): the whole update, this time
    readonly property bool wholeNow: !!dl && dl.mode === "whole" && (dl.reason === "mismatch" || dl.reason === "noRanges")
    readonly property real wholeSize: (dl && dl.whole) || est.whole || size
    // What it downloads: counted once compared, the channel's word before that; -1 when not known
    readonly property real toGet: pieced && typeof dl.toDownload === "number" ? dl.toDownload
                                 : pieced && typeof dl.estimate === "number" ? dl.estimate
                                 : !dl && typeof est.download === "number" ? est.download : -1
    readonly property bool saving: toGet >= 0 && wholeSize > 0 && toGet < wholeSize * 0.9
    // Waiting for a connection that doesn't count data
    readonly property bool meteredWait: available !== "" && uState !== "downloading" && how === "auto" && s.WaitOnMetered === true && s.Metered === "yes"
    // On battery an automatic download waits for the charger, 3 days at most; a security fix doesn't (src/updated)
    readonly property bool powerWait: available !== "" && uState !== "downloading" && how === "auto" && s.WaitsForPower === true
    // How updates come (0.9.6): auto | ask | manual (older services: their switch)
    readonly property string how: s.Mode || (s.AutoDownload === false ? "ask" : "auto")
    // Versions the person skipped (not ones that didn't start): "Take it after all"
    readonly property var userSkipped: (s.UserSkipped || []).filter((v) => v !== current)
    readonly property string netName: s.NetworkName || ""
    readonly property var lastDownloads: (s.Downloads || []).slice(0, 4)
    readonly property var addonSizes: (est.addons || []).filter((a) => typeof a.whole === "number")
    // (without a closing "add-on": the lines that use it say "%1 add-on")
    function addonTitle(name) { const known = Addons.list; return (Addons.get(name).title || name).replace(/ add-on$/i, "") }

    property double now: Date.now()
    Timer { interval: 30000; running: true; repeat: true; onTriggered: page.now = Date.now() }
    // "All history…": every version, with the ways to recover (Control Panel opened at "updates/history" goes there too)
    property bool showHistory: false
    onHostChanged: {
        if (host && host.subPage === "history") showHistory = true
        // updates/firmware: the firmware card at the top (a notification's "Show history", pictures)
        if (host && host.subPage === "firmware") firmwareScroll.start()
        // updates/skip: a card's "Skip this version" for a security fix asks here, once more
        if (host && host.subPage === "skip") skipAsk.start()
    }
    Connections {
        target: page.host
        ignoreUnknownSignals: true
        function onSubPageChanged() { if (page.host.subPage === "skip") skipAsk.start() }
    }
    // (once the update service has answered, and only for the version it offers)
    Timer {
        id: skipAsk
        property int tries: 0
        interval: 300; repeat: true
        onTriggered: {
            if (UpdatesInfo.loaded && (page.available !== "" || page.ready !== "")) { stop(); tries = 0; page.askSkip(page.ready || page.available); return }
            if (++tries > 40) { stop(); tries = 0 }
        }
    }
    // (tried for a while: the card shows once the update service has answered)
    Timer {
        id: firmwareScroll
        property int tries: 0
        interval: 400; repeat: true
        onTriggered: {
            if (firmwareCard.visible && firmwareCard.item && page.host) { page.host.scrollToItem(firmwareCard); stop() }
            else if (++tries > 60) stop()
        }
    }
    property bool askingBack: false        // "Go back to …?" is open

    // none (no update service), loading, uptodate, downloading, ready, wentback, updated
    readonly property string mode: {
        if (!UpdatesInfo.service) return UpdatesInfo.loaded ? "none" : "loading"
        if (uState === "downloading") return "downloading"
        if (uState === "ready" || ready !== "") return "ready"
        // Downloaded, but waiting for its system add-ons (Drivers)
        if (held.version) return "held"
        if (wentBack !== "" && UpdatesInfo.dismissedWentBack !== wentBack) return "wentback"
        if ((s.UpdatedAt || 0) > 0 && now / 1000 - s.UpdatedAt < 3 * 86400 && available === "" && userWentBack === "" && uState !== "error")
            return "updated"
        return "uptodate"
    }
    readonly property string view: showHistory && UpdatesInfo.service ? "history" : mode
    onModeChanged: {
        if (mode !== "updated" && mode !== "uptodate") askingBack = false
        if (mode !== "downloading") dlFrom = 0
        else if (dlFrom === 0) { dlFrom = Date.now(); dlFromPct = progress }
    }

    Connections {
        target: UpdatesInfo
        function onRecoveryReady() {
            if (!page.host) return
            page.host.confirm.ask(qsTr("Restart in recovery mode?"),
                                  qsTr("Zirah starts a repair console as the administrator, this once. Type “exit” there to start Zirah as usual. Save your work first."),
                                  qsTr("Restart now"), () => UpdatesInfo.restart(), { danger: false })
        }
    }

    // ---- words -------------------------------------------------------------------------------
    // The running Zirah's stage ("Beta" from os-release's "Zirah 0.9.1 Beta"):
    // versions from its channel carry it too, so a ready 0.9.2 reads "Zirah
    // 0.9.2 Beta" like the release (17 Dec 2026). Names already given are kept.
    readonly property string stage: { const m = (page.about.os || "").match(/ (Beta|RC)$/); return m ? m[1] : "" }
    function fx(v) { return qsTr("Zirah %1").arg(page.stage !== "" && /^[0-9][0-9.]*$/.test(v) ? v + " " + page.stage : v) }
    function clock(sec) { return new Date(sec * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") }
    function dayStart(ms) { const d = new Date(ms); d.setHours(0, 0, 0, 0); return d.getTime() }
    function shortDate(sec) { return new Date(sec * 1000).toLocaleDateString(Qt.locale(), "d MMM") }        // 24 Nov
    function longDate(sec) { return new Date(sec * 1000).toLocaleDateString(Qt.locale(), "ddd d MMM") }    // Tue 24 Nov
    // 08:12 today, 24 Nov before
    function clockOrDate(sec) { return sec * 1000 >= dayStart(now) ? clock(sec) : shortDate(sec) }
    // "2 hours ago"
    function ago(sec) {
        const x = Math.max(0, now / 1000 - sec)
        if (x < 90) return qsTr("just now")
        const m = Math.round(x / 60)
        if (m < 60) return qsTr("%1 minutes ago").arg(m)
        const h = Math.round(m / 60)
        if (h < 24) return h === 1 ? qsTr("an hour ago") : qsTr("%1 hours ago").arg(h)
        const d = Math.round(h / 24)
        return d === 1 ? qsTr("yesterday") : qsTr("%1 days ago").arg(d)
    }
    // "this morning", "yesterday", "on Monday"
    function dayWord(sec) {
        const ms = sec * 1000, today0 = dayStart(now)
        if (ms >= today0) {
            const h = new Date(ms).getHours()
            return h < 12 ? qsTr("this morning") : h < 18 ? qsTr("this afternoon") : qsTr("this evening")
        }
        if (ms >= today0 - 86400000) return qsTr("yesterday")
        if (ms >= today0 - 6 * 86400000) return qsTr("on %1").arg(new Date(ms).toLocaleDateString(Qt.locale(), "dddd"))
        return qsTr("on %1").arg(shortDate(sec))
    }
    // "at 08:12", "on Monday at 08:12"
    function atWords(sec) {
        if (sec * 1000 >= dayStart(now)) return qsTr("at %1").arg(clock(sec))
        return qsTr("%1 at %2").arg(dayWord(sec)).arg(clock(sec))
    }
    function capital(text) { return text ? text.charAt(0).toUpperCase() + text.slice(1) : text }

    // ---- the top card's words ----------------------------------------------------------------
    readonly property var up: {
        const size = page.size > 0 ? UpdatesInfo.bytes(page.size) : ""
        if (available !== "") {
            // How much it downloads: only the missing pieces when the channel says so
            const getting = page.toGet >= 0 ? UpdatesInfo.bytes(page.toGet) : size
            const sizeLine = page.saving ? qsTr("%1 to download · the rest is already on this computer").arg(getting)
                           : getting ? qsTr("%1 to download").arg(getting) : ""
            const wholeLine = page.saving ? qsTr("A whole download would be %1").arg(UpdatesInfo.bytes(page.wholeSize)) : ""
            if (page.meteredWait && !failed)
                return { kicker: qsTr("WAITING · METERED CONNECTION"),
                         title: getting ? qsTr("Zirah %1 · %2").arg(available).arg(getting) : qsTr("Zirah %1 is available").arg(available),
                         sub: page.netName ? qsTr("You’re on %1, which counts data, so the update waits for a connection that doesn’t.").arg(page.netName)
                                           : qsTr("This connection counts data, so the update waits for one that doesn’t."),
                         size: qsTr("Download now if you’d rather not wait."), whole: wholeLine,
                         button: qsTr("Download now"), act: "download", tick: false, metered: true }
            if (page.powerWait && !failed)
                return { kicker: qsTr("WAITING · ON BATTERY"),
                         title: getting ? qsTr("Zirah %1 · %2").arg(available).arg(getting) : qsTr("Zirah %1 is available").arg(available),
                         sub: qsTr("This computer is on battery, so the update waits until it’s plugged in, for 3 days at most."),
                         size: qsTr("Download now if you’d rather not wait."), whole: wholeLine,
                         button: qsTr("Download now"), act: "download", tick: false, metered: true }
            let sub
            if (failed) sub = s.Error
            else if (page.how === "auto") sub = qsTr("It downloads by itself, quietly, while you work.")
            else sub = qsTr("It goes into the second copy of Zirah, so nothing changes until you restart.")
            return { kicker: s.Security === true ? qsTr("UPDATE AVAILABLE · SECURITY FIX") : qsTr("UPDATE AVAILABLE"),
                     title: qsTr("Zirah %1 is available").arg(available), sub: sub, size: sizeLine, whole: wholeLine,
                     button: failed ? qsTr("Try again") : qsTr("Download"), act: "download", tick: false }
        }
        if (failed)
            return { kicker: qsTr("COULDN’T CHECK"), title: qsTr("Zirah %1 is running").arg(currentShown), sub: s.Error,
                     button: qsTr("Try again"), act: "check", tick: false }
        const looked = checking ? qsTr("Looking for updates…")
                     : page.how === "manual" ? ((s.LastCheck || 0) > 0 ? qsTr("Checked %1. Zirah doesn’t look by itself: you check when you want.").arg(ago(s.LastCheck))
                                                                       : qsTr("Not checked yet. Zirah doesn’t look by itself: you check when you want."))
                     : (s.LastCheck || 0) > 0 ? qsTr("Checked %1. Zirah looks again tonight; updates come about once a week.").arg(ago(s.LastCheck))
                     : qsTr("Not checked yet. Zirah looks by itself tonight; updates come about once a week.")
        if (userWentBack !== "")
            return { kicker: qsTr("WENT BACK"), title: qsTr("Zirah %1 is running").arg(currentShown),
                     sub: qsTr("You went back from %1. It stays in the second copy until the next update, so you can come back to it.").arg(userWentBack),
                     button: checking ? qsTr("Checking…") : qsTr("Check now"), act: "check", tick: false }
        return { kicker: qsTr("UP TO DATE"), title: qsTr("Zirah %1 is up to date").arg(currentShown), sub: looked,
                 button: checking ? qsTr("Checking…") : qsTr("Check now"), act: "check", tick: true }
    }

    // Downloading: how much, and about how long (from how fast it went since this page saw it start)
    property double dlFrom: 0
    property int dlFromPct: 0
    onProgressChanged: if (mode === "downloading" && dlFrom === 0) { dlFrom = Date.now(); dlFromPct = progress }
    Component.onCompleted: {
        if (mode === "downloading") { dlFrom = Date.now(); dlFromPct = progress }
        // Tests only: a dialog open from the start, for its picture
        if (DiskKey.testDialog === "report") Qt.callLater(() => reportDialog.show())
        else if (DiskKey.testDialog === "reset") Qt.callLater(() => resetDialog.show())
    }
    readonly property string leftWords: {
        if (mode !== "downloading" || dlFrom === 0) return ""
        const done = progress - dlFromPct, secs = (Date.now() - dlFrom) / 1000
        if (done < 2 || secs < 15) return ""
        const m = Math.round(secs * (100 - progress) / done / 60)
        if (m <= 1) return qsTr("about a minute left")
        if (m < 60) return qsTr("about %1 minutes left").arg(m)
        return qsTr("about %1 h %2 min left").arg(Math.floor(m / 60)).arg(m % 60)
    }
    // The ring: how far the comparing has come, then the download
    readonly property bool comparing: pieced && (dl.step === "comparing" || dl.step === "lists")
    readonly property int ringPct: comparing ? (dl.comparePct || 0) : progress
    readonly property string dlWords: {
        if (pieced && dl.step === "lists") return qsTr("Getting the list of pieces…")
        if (pieced && dl.step === "comparing") return qsTr("Comparing it with what’s already on this computer")
        if (pieced && dl.step === "writing") return qsTr("Writing it into the second copy · %1%").arg(dl.writePct || 0)
        const total = pieced && toGet >= 0 ? toGet : size
        const got = pieced ? (dl.fetched || 0) : total * progress / 100
        const parts = [total > 0 ? qsTr("%1 of %2").arg(UpdatesInfo.bytes(got)).arg(UpdatesInfo.bytes(total)) : qsTr("%1% done").arg(progress)]
        if (leftWords) parts.push(leftWords)
        return parts.join(" · ")
    }
    // The pieces strip's colours: already here, from the second copy, downloaded
    readonly property var pc: mono ? ({ a: c.text, b: c.text, d: c.text })
                            : dark ? ({ a: Qt.rgba(1, 1, 1, 0.2), b: Qt.rgba(1, 1, 1, 0.45), d: "#60A5FA" })
                            : t.style === "unix" ? ({ a: "#9EA3B2", b: "#6E7486", d: "#2F4A86" })
                            : t.style === "gray" ? ({ a: "#C4C4C4", b: "#969696", d: "#3A3AB4" })
                            : t.style === "gel" ? ({ a: "#C5D3E8", b: "#8FA6CC", d: "#1E6FE0" })
                            : ({ a: "#CBD5E1", b: "#94A3B8", d: "#2563EB" })

    // ---- the two copies ----------------------------------------------------------------------
    readonly property var slotList: s.Slots || []
    readonly property var mine: {
        for (let i = 0; i < slotList.length; ++i) if (slotList[i].state === "in-use") return slotList[i]
        return { letter: "A", version: current, state: "in-use" }
    }
    readonly property var other: {
        for (let i = 0; i < slotList.length; ++i) if (slotList[i].letter !== mine.letter) return slotList[i]
        return { letter: mine.letter === "B" ? "A" : "B", version: "", state: "empty" }
    }
    // When the running version started: since the update, or since it was installed
    readonly property double sinceCurrent: {
        if ((s.UpdatedAt || 0) > 0) return s.UpdatedAt
        for (let i = 0; i < hist.length; ++i) if (hist[i].version === current && hist[i].time > 0) return hist[i].time
        return 0
    }
    readonly property double backAt: {
        for (let i = tryList.length - 1; i >= 0; --i) if (tryList[i].result === "back") return tryList[i].time
        return 0
    }
    // { letter, where, name, sub, pill, kind: use | kept | next | fill | bad | empty, pct }
    function slotInfo(sl, isMine) {
        const v = sl.version || ""
        const out = { letter: sl.letter || (isMine ? "A" : "B"), where: isMine ? qsTr("This copy") : qsTr("Second copy"), name: v ? fx(v === current ? currentShown : v) : qsTr("Empty"), pct: 0 }
        const inPlaceOf = previous !== "" && previous !== v ? previous : ""
        switch (sl.state) {
        case "in-use":
            out.pill = qsTr("In use"); out.kind = "use"
            if (mode === "downloading" || mode === "ready") out.sub = qsTr("Running now · not touched")
            else if (mode === "wentback" && backAt > 0) out.sub = qsTr("Running again · since %1").arg(clockOrDate(backAt))
            else if (sinceCurrent > 0) out.sub = qsTr("Running now · since %1").arg(clockOrDate(sinceCurrent))
            else out.sub = qsTr("Running now")
            break
        case "kept":
            out.sub = qsTr("Kept, to go back to"); out.pill = qsTr("Kept"); out.kind = "kept"
            break
        case "writing":
            out.name = v ? qsTr("Zirah %1 going in").arg(v) : qsTr("The update going in")
            if (piecesFirst) {   // (in pieces, nothing goes into the copy until every piece is here)
                out.sub = qsTr("Goes in once the pieces are here"); out.pill = qsTr("Waiting"); out.kind = "fill"; out.pct = 0
                break
            }
            const pct = pieced ? (dl.writePct || 0) : progress   // (in pieces: how far into the copy)
            out.sub = inPlaceOf ? qsTr("In place of %1 · %2%").arg(inPlaceOf).arg(pct) : qsTr("%1% written").arg(pct)
            out.pill = qsTr("Writing"); out.kind = "fill"; out.pct = pct
            break
        case "ready":
            out.sub = inPlaceOf ? qsTr("Ready, in place of %1").arg(inPlaceOf) : qsTr("Ready")
            out.pill = qsTr("At restart"); out.kind = "next"
            break
        case "skipped":
            out.sub = qsTr("Didn’t start · skipped"); out.pill = qsTr("Skipped"); out.kind = "bad"
            break
        case "waiting":
            out.sub = qsTr("Downloaded · goes in when its add-on is ready"); out.pill = qsTr("Waiting"); out.kind = "next"
            break
        case "failed":
            out.sub = qsTr("Didn’t start"); out.pill = qsTr("Didn’t start"); out.kind = "bad"
            break
        default:
            out.name = qsTr("Empty"); out.sub = qsTr("The next update goes here"); out.pill = qsTr("Empty"); out.kind = "empty"
        }
        out.addon = addonLine(sl, isMine)
        return out
    }
    function slotTone(kind) { return kind === "use" ? "ok" : kind === "bad" ? "warn" : kind === "next" || kind === "fill" ? "info" : "none" }
    readonly property var mineInfo: mode === "none" || mode === "loading"
                                    ? { letter: "A", where: qsTr("This copy"), name: page.about.os || "Zirah", sub: qsTr("Running now"), pill: qsTr("In use"), kind: "use", pct: 0 }
                                    : slotInfo(mine, true)
    readonly property var otherInfo: mode === "none" || mode === "loading"
                                     ? { letter: "B", where: qsTr("Second copy"), name: qsTr("The next version"), sub: qsTr("Comes with the sealed Zirah"), pill: qsTr("Later"), kind: "empty", pct: 0 }
                                     : slotInfo(other, false)
    readonly property int failedTries: tryList.filter((x) => x.result !== "back").length
    readonly property var arrowWords: {
        switch (view) {
        case "downloading": return [piecesFirst ? qsTr("Then into the spare copy") : qsTr("Writing the spare copy"), qsTr("Yours isn’t touched")]
        case "ready": return [qsTr("Restart switches"), qsTr("Back by itself if it fails")]
        case "held": return [heldMany ? qsTr("Waits for its add-ons") : qsTr("Waits for its add-on"), qsTr("Then a restart switches")]
        case "updated": return [qsTr("Switched %1").arg(dayWord(s.UpdatedAt || 0)), qsTr("Go back any time")]
        case "wentback": return [failedTries > 0 ? qsTr("%1 tried %2 times").arg(wentBack).arg(failedTries) : qsTr("%1 didn’t start").arg(wentBack), qsTr("Went back by itself")]
        case "none": case "loading": return [qsTr("A restart switches"), qsTr("Back by itself if it fails")]
        default: return [qsTr("The next update goes here"), qsTr("Restart switches over")]
        }
    }

    // ---- went back by itself: the tries --------------------------------------------------------
    readonly property int triesOf: tryList.length > 0 && tryList[0].of > 0 ? tryList[0].of : 3
    readonly property var tries: {
        const out = []
        let n = 0
        for (let i = 0; i < tryList.length; ++i) {
            const x = tryList[i]
            if (x.result === "back") {
                out.push({ time: x.time, name: qsTr("Back on %1").arg(current), sub: qsTr("by itself, as it was"), ok: true })
            } else {
                ++n
                const k = x.try || n, of = x.of || triesOf
                out.push({ time: x.time, name: k === 1 ? qsTr("Tried %1").arg(wentBack) : k >= of ? qsTr("Last try") : qsTr("Tried again"),
                           sub: qsTr("didn’t start · %1 of %2").arg(k).arg(of), ok: false })
            }
        }
        return out
    }

    // ---- what's new --------------------------------------------------------------------------
    function noteGlyph(kind) { return kind === "security" ? shieldD : kind === "fixes" ? checkD : sparkD }
    function noteHue(kind) { return kind === "security" ? "#DC2626" : kind === "fixes" ? "#10B981" : "#3B82F6" }
    readonly property string newsVersion: ready || incoming || current
    // The version being downloaded (the service says Available; the copy being written, failing that)
    readonly property string incoming: available || (other.state === "writing" ? other.version || "" : "")

    // ---- history -----------------------------------------------------------------------------
    // { name, date, what, kind (the dot), pill, pillKind }
    function histInfo(h) {
        const v = h.version || ""
        let kind = "none", pill = qsTr("Replaced"), pillKind = "none"
        if (h.event === "went-back") { kind = "warn"; pill = qsTr("Went back"); pillKind = "warn" }
        else if (v === current) { kind = "ok"; pill = qsTr("In use"); pillKind = "ok" }
        else if (h.event === "skipped" || skipped.indexOf(v) >= 0) { kind = "warn"; pill = qsTr("Skipped"); pillKind = "warn" }
        else if (other.version === v && other.state === "kept") pill = qsTr("Kept")
        else if (other.version === v && other.state === "ready") { pill = qsTr("At restart"); pillKind = "info" }
        return { name: fx(v), date: h.time > 0 ? longDate(h.time) : "", what: h.text || eventText(h.event), kind: kind, pill: pill, pillKind: pillKind }
    }
    function eventText(e) {
        if (e === "installed") return qsTr("Installed.")
        if (e === "updated") return qsTr("Installed by an update.")
        if (e === "went-back") return qsTr("Didn’t start on this computer, so it went back by itself.")
        if (e === "gone-back") return qsTr("You went back to the version before.")
        if (e === "skipped") return qsTr("Skipped.")
        if (e === "tried-again") return qsTr("Tried again.")
        if (e === "unskipped") return qsTr("Taken after all.")
        return ""
    }
    function eventShort(e) {
        if (e === "installed") return qsTr("Installed")
        if (e === "updated") return qsTr("Updated")
        if (e === "went-back") return qsTr("Went back by itself")
        if (e === "gone-back") return qsTr("You went back")
        if (e === "skipped") return qsTr("Skipped")
        if (e === "tried-again") return qsTr("Tried again")
        if (e === "unskipped") return qsTr("Taken after all")
        return ""
    }

    // ---- recovery ----------------------------------------------------------------------------
    readonly property var recoveryItems: [
        { id: "recovery", name: qsTr("Start in recovery…"),
          sub: UpdatesInfo.busy ? qsTr("Waiting for the administrator’s password…") : qsTr("Restarts once into a repair console"),
          d: "M4 5h16v14H4z M7 10l3 2-3 2 M12 15h5", tone: "link", on: !UpdatesInfo.busy },
        { id: "report", name: qsTr("Save a report…"),
          sub: UpdatesInfo.reportBusy ? qsTr("Making it…") : qsTr("For whoever helps with a problem"),
          d: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6", tone: "link", on: !UpdatesInfo.reportBusy },
        { id: "reset", name: qsTr("Reset this computer…"),
          sub: page.keyEncrypted ? qsTr("Erases everything; Zirah starts as new")
                                 : qsTr("Zirah installed on a disk can be reset; this one isn’t"),
          d: "M3 12a9 9 0 1 0 3-6.7 M3 4v5h5", tone: page.keyEncrypted ? "bad" : "text", on: page.keyEncrypted },
        { id: "key", name: qsTr("Recovery key…"),
          sub: !page.keyEncrypted ? qsTr("None: this disk isn’t encrypted")
             : DiskKey.status.hasRecoveryKey === true ? qsTr("A new one; the one you have stops working")
             : qsTr("None made yet: make one"),
          d: "M15 3a6 6 0 1 1-5.2 9L3 18.8V21h3v-2h2v-2h2l1.3-1.3 M16 7h.01", tone: page.keyEncrypted ? "link" : "text", on: page.keyEncrypted }]
    // The disk is encrypted (zirah-disk-helper's status, else what / is mounted from)
    readonly property bool keyEncrypted: DiskKey.status.known === true ? DiskKey.status.encrypted === true : UpdatesInfo.encrypted
    // The recovery rows that do something when clicked
    function recoveryAct(id) {
        if (id === "recovery") UpdatesInfo.prepareRecovery()
        else if (id === "key" && keyEncrypted) keyDialog.show()
        else if (id === "report") reportDialog.show()
        else if (id === "reset" && keyEncrypted) resetDialog.show()
    }
    function recoveryActs(item) { return item.id === "recovery" || item.id === "report" || ((item.id === "key" || item.id === "reset") && item.on) }

    // ---- actions -----------------------------------------------------------------------------
    function heroAct(what) {
        if (what === "download") UpdatesInfo.download()
        else UpdatesInfo.check()
    }
    // Skip this version: once more only when it closes security holes (its
    // notes of kind "security" say which), otherwise straight away; "Take it
    // after all" undoes it
    function askSkip(v) {
        if (!v) return
        const info = v === page.available || v === page.ready ? page.notes : []
        const holes = info.filter((n) => n.kind === "security")
        const security = s.Security === true && (v === page.available || v === page.ready)
        if (!security || !host) { UpdatesInfo.skip(v); return }
        const lines = holes.map((n) => ({ bold: n.title || "", text: n.text || "" }))
        host.confirm.ask(holes.length > 0 ? (holes.length === 1 ? qsTr("Zirah %1 closes a security hole").arg(v) : qsTr("Zirah %1 closes %2 security holes").arg(v).arg(holes.length))
                                          : qsTr("Zirah %1 is a security fix").arg(v),
                         qsTr("If you skip it, they stay open on this computer until the next version."),
                         qsTr("Skip anyway"), () => UpdatesInfo.skip(v), { danger: true, cancel: qsTr("Keep %1").arg(v), lines: lines, warn: true })
    }
    function askRestart() {
        if (!host) { UpdatesInfo.restartToUpdate(); return }
        host.confirm.ask(qsTr("Restart now?"),
                         qsTr("This computer restarts into Zirah %1. Save your work in other apps first.").arg(ready),
                         qsTr("Restart now"), () => UpdatesInfo.restartToUpdate(), { danger: false })
    }
    function askWithoutAddons() {
        const v = held.version || ""
        if (!host) { Addons.updateWithout(v); return }
        host.confirm.ask(qsTr("Update now, with simple graphics?"),
                         (heldMany ? qsTr("This computer restarts into Zirah %1 for its security fix. Until %2 for %1 are ready, the free driver runs the screen: games and 3D are slow. They come by themselves once they’re ready. Save your work first.")
                                   : qsTr("This computer restarts into Zirah %1 for its security fix. Until %2 for %1 is ready, the free driver runs the screen: games and 3D are slow. It comes by itself once it’s ready. Save your work first.")).arg(v).arg(heldWhat),
                         qsTr("Update now"), () => Addons.updateWithout(v), { danger: false })
    }
    function askTryAgain(v) {
        if (!host) return
        host.confirm.ask(qsTr("Try Zirah %1 again?").arg(v),
                         qsTr("This computer restarts into %1 once more. If it doesn’t start properly, it comes back to %2 by itself. Save your work first.").arg(v).arg(current),
                         qsTr("Restart into %1").arg(v), () => UpdatesInfo.tryAgain(v), { danger: false })
    }
    function openHistory(on) {
        showHistory = on
        if (host) Qt.callLater(() => { if (page.host) page.host.scrollToItem(page) })
    }

    // ---- pieces ------------------------------------------------------------------------------
    component LinkText: Text {
        id: lt
        signal clicked()
        color: page.link
        opacity: enabled ? 1 : 0.5
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: lt.clicked()
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    // A title, and a word about it beside it
    component CardTitle: Item {
        id: ct
        property string title
        property string sub: ""
        width: parent ? parent.width : 0
        height: Math.max(ctTitle.implicitHeight, ctSub.y + ctSub.implicitHeight)
        Text {
            id: ctTitle
            text: ct.title
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            id: ctSub
            x: ctTitle.implicitWidth + 10
            width: Math.max(0, parent.width - x)
            anchors.baseline: ctTitle.baseline
            wrapMode: Text.Wrap
            text: ct.sub
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    component SmallCaps: Text {
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5
    }
    component Pill: Rectangle {
        id: pl
        property string text
        property string kind: "none"      // ok | warn | info | none
        width: plText.implicitWidth + 16
        height: 20
        radius: page.c.square ? 0 : 10
        color: page.toneSoft(kind)
        border.width: page.mono ? 1 : 0
        border.color: page.c.text
        Text {
            id: plText
            anchors.centerIn: parent
            text: pl.text
            color: page.toneInk(pl.kind)
            font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
    }
    // A dashed outline (the copies that aren't in use)
    component DashedBox: Shape {
        id: db
        property color stroke: "black"
        property real r: 0
        property real lw: 1.5
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: db.stroke
            strokeWidth: db.lw
            fillColor: "transparent"
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 2.5]
            PathSvg { path: page.box(db.lw / 2, db.lw / 2, Math.max(0, db.width - db.lw), Math.max(0, db.height - db.lw), db.r) }
        }
    }
    // A small turning ring, while something's on its way
    component Spinner: Item {
        id: sp
        property color ink: "black"
        width: 14; height: 14
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: sp.ink; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                PathAngleArc { centerX: 7; centerY: 7; radiusX: 5.5; radiusY: 5.5; startAngle: 0; sweepAngle: 270 }
            }
            RotationAnimator on rotation { from: 0; to: 360; duration: Theme.durBreath; loops: Animation.Infinite; running: sp.visible && !Theme.reduceMotion }
        }
    }

    // -- on the deep top cards --
    // The faint rings behind, for depth
    component Rings: Item {
        id: rg
        property var deep: page.greenDeep
        property real pad: 20
        property bool two: true
        anchors.fill: parent
        Rectangle {
            x: parent.width + rg.pad + 60 - 260; y: -rg.pad - 90
            width: 260; height: 260; radius: 130
            color: "transparent"; border.width: 26; border.color: rg.deep.soft
        }
        Rectangle {
            visible: rg.two
            x: parent.width + rg.pad - 130 - 200; y: parent.height + rg.pad + 130 - 200
            width: 200; height: 200; radius: 100
            color: "transparent"; border.width: 18; border.color: rg.deep.soft
        }
    }
    // The picture on its tile (or a line drawing), with a tick when all is well
    component HeroTile: Rectangle {
        id: ht
        property var deep: page.greenDeep
        property bool tick: false
        property string glyph: ""
        width: 70; height: 70
        radius: page.c.square ? 0 : 10
        color: deep.chip
        border.width: 1
        border.color: deep.chipBorder
        FxIcon { id: htPicture; visible: ht.glyph === ""; anchors.centerIn: parent; size: 50; iconId: "updates" }
        PathIcon {
            visible: ht.glyph !== "" || !htPicture.available
            anchors.centerIn: parent
            size: 38; lineWidth: 2
            color: ht.deep.text
            path: ht.glyph !== "" ? ht.glyph : page.againD
        }
        Rectangle {
            visible: ht.tick
            x: parent.width - 20; y: parent.height - 20
            width: 26; height: 26
            radius: page.c.square ? 0 : 13
            color: page.mono ? page.c.bg : "#FFFFFF"
            border.width: page.mono ? 2 : 0
            border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 3.2; color: page.mono ? page.c.text : "#047857"; path: page.checkD }
        }
    }
    component Kicker: Text {
        font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
        wrapMode: Text.Wrap
    }
    // The white button
    component GoButton: Rectangle {
        id: gb
        property string text
        property color ink: page.greenInk
        property bool spinning: false
        signal clicked()
        implicitWidth: gbRow.implicitWidth + 36
        implicitHeight: 34
        radius: page.t.pRadius
        color: page.mono ? page.c.bg : "#FFFFFF"
        border.width: page.mono ? 2 : 0
        border.color: page.c.bg
        opacity: enabled ? 1 : 0.65
        activeFocusOnTab: enabled
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: if (gb.enabled) gb.clicked()
        Keys.onSpacePressed: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: gbMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : gbMouse.containsMouse ? Qt.rgba(0, 0, 0, 0.05) : "transparent"
        }
        Rectangle {   // keyboard focus
            visible: gb.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: page.mono ? page.c.bg : "#FFFFFF"
        }
        Row {
            id: gbRow
            anchors.centerIn: parent
            spacing: 7
            Spinner { visible: gb.spinning; anchors.verticalCenter: parent.verticalCenter; ink: gbLabel.color }
            Text {
                id: gbLabel
                anchors.verticalCenter: parent.verticalCenter
                text: gb.text
                color: page.mono ? page.c.text : gb.ink
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
        }
        MouseArea { id: gbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gb.clicked() }
    }
    // The quiet button beside it
    component GhostButton: Rectangle {
        id: gh
        property string text
        property var deep: page.greenDeep
        property string glyph: ""
        property bool filled: false
        signal clicked()
        implicitWidth: ghRow.implicitWidth + 32
        implicitHeight: 32
        radius: page.t.pRadius
        color: filled ? deep.chip : "transparent"
        border.width: 1
        border.color: deep.chipBorder
        opacity: enabled ? 1 : 0.55
        activeFocusOnTab: enabled
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: if (gh.enabled) gh.clicked()
        Keys.onSpacePressed: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: ghMouse.containsMouse ? gh.deep.soft : "transparent"
        }
        Rectangle {
            visible: gh.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: gh.deep.text
        }
        Row {
            id: ghRow
            anchors.centerIn: parent
            spacing: 7
            PathIcon { visible: gh.glyph !== ""; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.6; color: gh.deep.text; path: gh.glyph }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: gh.text
                color: gh.deep.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: gh.filled ? Font.DemiBold : Font.Normal
            }
        }
        MouseArea { id: ghMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gh.clicked() }
    }
    // What's new, as small chips on the card
    component NewsChips: Flow {
        id: nc
        property var deep: page.greenDeep
        property string label
        spacing: 6
        Text {
            height: 22
            verticalAlignment: Text.AlignVCenter
            text: nc.label
            color: nc.deep.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Repeater {
            model: page.notes
            delegate: Rectangle {
                required property var modelData
                width: ncRow.implicitWidth + 18
                height: 22
                radius: page.c.square ? 0 : 11
                color: nc.deep.chip
                border.width: 1
                border.color: nc.deep.chipBorder
                Row {
                    id: ncRow
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; color: nc.deep.text; path: page.noteGlyph(modelData.kind) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.title || ""; color: nc.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }


    // ---- smaller updates ------------------------------------------------------------------------
    // The new /usr in squares (64 a row): already here (this copy), from the
    // second copy, downloaded, or still to come (an outline). Mono draws the
    // first two as a dot and as stripes.
    component PieceStrip: Canvas {
        id: ps
        property string map
        property int cols: 64
        readonly property int rows: Math.max(1, Math.ceil(map.length / cols))
        readonly property real gap: page.c.square ? 1 : 2
        readonly property real cell: Math.max(2, (width - (cols - 1) * gap) / cols)
        height: rows * cell + (rows - 1) * gap
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("The pieces of the new version")
        onMapChanged: requestPaint()
        onWidthChanged: requestPaint()
        onCellChanged: requestPaint()
        readonly property var colours: [page.pc.a, page.pc.b, page.pc.d, page.c.bg, page.c.text]
        onColoursChanged: requestPaint()
        onPaint: {
            const g = getContext("2d")
            g.reset()
            const r = page.c.square ? 0 : Math.min(2, cell / 4)
            for (let i = 0; i < map.length; ++i) {
                const x = (i % cols) * (cell + gap), y = Math.floor(i / cols) * (cell + gap), k = map[i]
                if (page.mono) {
                    g.fillStyle = page.c.bg
                    g.fillRect(x, y, cell, cell)
                    g.fillStyle = page.c.text
                    if (k === "d") g.fillRect(x, y, cell, cell)
                    else if (k === "a") {
                        const dot = Math.max(2, Math.round(cell / 4))
                        g.fillRect(x + Math.round((cell - dot) / 2), y + Math.round((cell - dot) / 2), dot, dot)
                    } else if (k === "b") {
                        g.save(); g.beginPath(); g.rect(x, y, cell, cell); g.clip()
                        g.strokeStyle = page.c.text; g.lineWidth = 1.2
                        for (let d = -cell; d < cell; d += 3) { g.beginPath(); g.moveTo(x + d, y + cell); g.lineTo(x + d + cell, y); g.stroke() }
                        g.restore()
                    }
                    if (k !== "d") { g.strokeStyle = page.c.text; g.lineWidth = 1; g.strokeRect(x + 0.5, y + 0.5, cell - 1, cell - 1) }
                    continue
                }
                if (k === "n") {
                    g.strokeStyle = page.pc.d; g.globalAlpha = 0.55; g.lineWidth = 1.2
                    g.strokeRect(x + 0.8, y + 0.8, cell - 1.6, cell - 1.6)
                    g.globalAlpha = 1
                    continue
                }
                g.fillStyle = k === "d" ? page.pc.d : k === "b" ? page.pc.b : page.pc.a
                if (r > 0) { g.beginPath(); g.roundedRect(x, y, cell, cell, r, r); g.fill() }
                else g.fillRect(x, y, cell, cell)
            }
        }
    }
    // A swatch of the strip's colours, for its key
    component PieceSwatch: Canvas {
        id: sw
        property string kind: "a"
        width: 12; height: 12
        onKindChanged: requestPaint()
        onPaint: {
            const g = getContext("2d")
            g.reset()
            if (page.mono) {
                g.fillStyle = page.c.bg; g.fillRect(0, 0, 12, 12)
                g.fillStyle = page.c.text
                if (kind === "d") g.fillRect(0, 0, 12, 12)
                else if (kind === "a") g.fillRect(4, 4, 4, 4)
                else if (kind === "b") { g.strokeStyle = page.c.text; for (let d = -12; d < 12; d += 3) { g.beginPath(); g.moveTo(d, 12); g.lineTo(d + 12, 0); g.stroke() } }
                g.strokeStyle = page.c.text; g.strokeRect(0.5, 0.5, 11, 11)
                return
            }
            if (kind === "n") { g.strokeStyle = page.pc.d; g.lineWidth = 1.2; g.strokeRect(1, 1, 10, 10); return }
            g.fillStyle = kind === "d" ? page.pc.d : kind === "b" ? page.pc.b : page.pc.a
            g.fillRect(0, 0, 12, 12)
        }
    }
    // One line of what an update downloads: a name, the words, and a bar of how much of the whole
    component SizeLine: Column {
        id: sl
        property string name
        property string value
        property real part: 0          // 0..1 of the bar
        property bool quiet: false     // nothing (or nearly) to download
        width: parent ? parent.width : 0
        spacing: 5
        Item {
            width: parent.width
            height: Math.max(slName.implicitHeight, slValue.implicitHeight)
            Text {
                id: slName
                width: parent.width - slValue.implicitWidth - 12
                elide: Text.ElideRight
                text: sl.name
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                id: slValue
                anchors.right: parent.right
                text: sl.value
                color: sl.quiet ? page.toneInk("ok") : page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
                font.features: { "tnum": 1 }
            }
        }
        Rectangle {
            width: parent.width
            height: 8
            radius: page.c.square ? 0 : 4
            color: page.track
            border.width: page.mono ? 1 : 0; border.color: page.c.text
            Rectangle {
                width: Math.max(sl.part > 0 ? 3 : 0, parent.width * Math.min(1, sl.part))
                height: parent.height
                radius: parent.radius
                color: page.mono ? page.c.text : page.pc.d
            }
        }
    }
    // -- on the page --
    // A copy of Zirah: its letter, its version, what it's for
    component SlotTile: Rectangle {
        id: st
        property var info: ({})
        property bool compact: false
        readonly property string kind: info.kind || "empty"
        readonly property bool dashed: kind !== "use" && kind !== "kept"
        readonly property color edge: kind === "use" ? page.toneLine("ok") : kind === "bad" ? page.toneLine("warn")
                                    : kind === "kept" ? (page.mono ? page.c.text : page.c.cardBorder) : kind === "empty" ? page.toneLine("none") : page.toneLine("info")
        height: compact ? 48 : Math.max(70, stText.implicitHeight + 22) + (stBar.visible ? 14 : 0)
        radius: page.c.square ? 0 : 10
        color: page.tileColor
        border.width: dashed ? 0 : kind === "use" ? (page.mono ? 2 : 1.5) : 1
        border.color: edge
        Accessible.role: Accessible.StaticText
        Accessible.name: [info.where, info.name, info.sub, info.pill].join(", ")
        DashedBox { visible: st.dashed; anchors.fill: parent; stroke: st.edge; r: parent.radius; lw: page.mono ? 1 : 1.5 }
        Item {
            id: stTop
            width: parent.width
            height: parent.height - (stBar.visible ? 14 : 0)
            Rectangle {
                id: stLetter
                x: st.compact ? 10 : 13
                anchors.verticalCenter: parent.verticalCenter
                width: st.compact ? 26 : 34; height: st.compact ? 30 : 40
                radius: page.c.square ? 0 : 6
                color: st.kind === "use" ? (page.mono ? page.c.text : page.toneSoft("ok")) : "transparent"
                DashedBox {
                    visible: st.kind !== "use"
                    anchors.fill: parent
                    r: parent.radius; lw: page.mono ? 1 : 1.5
                    stroke: st.kind === "bad" ? page.toneLine("warn") : st.kind === "kept" || st.kind === "empty" ? page.toneLine("none") : page.toneLine("info")
                }
                Text {
                    anchors.centerIn: parent
                    text: st.info.letter || ""
                    color: st.kind === "use" ? (page.mono ? page.c.bg : page.toneInk("ok")) : st.kind === "bad" ? page.toneInk("warn")
                         : st.kind === "kept" || st.kind === "empty" ? page.c.muted : page.toneInk("info")
                    font.family: page.t.font; font.pixelSize: Theme.fs(st.compact ? 12 : 15); font.weight: Font.Bold
                }
            }
            Column {
                id: stText
                x: stLetter.x + stLetter.width + 11
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - stPill.width - 20
                spacing: 1
                Text {
                    visible: !st.compact
                    width: parent.width; elide: Text.ElideRight
                    text: st.info.where || ""
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.letterSpacing: 0.3
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: st.info.name || ""
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(st.compact ? 12.5 : 13.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: (st.compact ? st.info.where : st.info.sub) || ""
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
                // The system add-on this copy has (or still needs)
                Row {
                    visible: !st.compact && !!st.info.addon
                    width: parent.width
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; color: st.info.addon && st.info.addon.ok ? page.toneInk("ok") : page.toneInk("warn"); path: st.info.addon && st.info.addon.ok ? page.checkD : page.clockD }
                    Text {
                        width: parent.width - 17; elide: Text.ElideRight
                        text: st.info.addon ? st.info.addon.text : ""
                        color: st.info.addon && st.info.addon.ok ? page.toneInk("ok") : page.toneInk("warn")
                        font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
            }
            Pill {
                id: stPill
                anchors.right: parent.right; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: st.info.pill || ""
                kind: page.slotTone(st.kind)
            }
        }
        // Writing: the copy filling up
        Rectangle {
            id: stBar
            visible: st.kind === "fill" && !st.compact
            x: 13; y: parent.height - 18
            width: parent.width - 26; height: 6
            radius: page.c.square ? 0 : 3
            clip: true
            color: page.track
            border.width: page.mono ? 1 : 0
            border.color: page.c.text
            Rectangle {
                width: parent.width * Math.min(1, (st.info.pct || 0) / 100)
                height: parent.height
                color: page.mono ? page.c.text : page.toneFill("info")
                Behavior on width { NumberAnimation { duration: Theme.durSlow } }
            }
        }
    }
    // Between the two copies: forward on a restart, back by itself
    component Handover: Item {
        id: ho
        property string upper
        property string lower
        width: 170; height: 88
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: page.mono ? page.c.text : page.hue.mid; strokeWidth: 2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M12 24 C 52 4, 118 4, 156 22 M147 13l10 9-12 4" }
            }
            ShapePath {
                strokeColor: page.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8"; strokeWidth: 2; fillColor: "transparent"
                strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                PathSvg { path: "M158 64 C 118 84, 52 84, 14 66" }
            }
            ShapePath {
                strokeColor: page.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8"; strokeWidth: 2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M23 75l-10-9 12-4" }
            }
        }
        Text {
            y: 27; width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: ho.upper
            color: page.mono ? page.c.text : page.hue.ink
            font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        }
        Text {
            y: 45; width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: ho.lower
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
    // A line icon on a small tile
    component IconBox: Rectangle {
        id: ib
        property string glyph
        property color ink: page.c.text
        property color tint: page.toneSoft("none")
        property int px: 32
        width: px; height: px
        radius: page.c.square ? 0 : 6
        color: page.mono ? page.c.bg : tint
        border.width: page.mono ? 1 : 0
        border.color: page.c.text
        PathIcon { anchors.centerIn: parent; size: Math.round(ib.px / 2); lineWidth: 2; color: page.mono ? page.c.text : ib.ink; path: ib.glyph }
    }
    // What happens next, after going back
    component NextCard: Rectangle {
        id: nx
        property string title
        property string sub
        property string glyph
        property string kind: "none"
        readonly property real need: nxText.implicitHeight + 26
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        IconBox { x: 16; y: 12; glyph: nx.glyph; ink: page.toneInk(nx.kind); tint: page.toneSoft(nx.kind) }
        Column {
            id: nxText
            x: 60; y: 12
            width: parent.width - x - 16
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: nx.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: nx.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
        }
    }
    // One thing that's new
    component NewsItem: Item {
        id: ni
        property var note: ({})
        readonly property var tone: Paint.hue(page.noteHue(note.kind), page.t, page.c)
        height: Math.max(32, niText.implicitHeight)
        IconBox {
            anchors.verticalCenter: parent.verticalCenter
            glyph: page.noteGlyph(ni.note.kind)
            ink: ni.tone.ink
            tint: page.dark ? Paint.alpha(page.noteHue(ni.note.kind), 0.2) : ni.tone.soft
        }
        Column {
            id: niText
            x: 42
            width: parent.width - x
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: ni.note.title || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: ni.note.text || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    // A switch with its words, in a card of them
    component SwitchRow: Item {
        id: sr
        property string title
        property string sub
        property string note: ""
        property bool checked: false
        property bool first: false
        property bool busy: false
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: srText.implicitHeight + 24
        Rectangle { visible: !sr.first; width: parent.width; height: 1; color: page.c.divider }
        Column {
            id: srText
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - srToggle.width - 12
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: sr.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: sr.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            Text { visible: sr.note !== ""; width: parent.width; wrapMode: Text.Wrap; text: sr.note; color: page.c.muted; opacity: 0.85; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.italic: true }
        }
        Toggle {
            id: srToggle
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            name: sr.title
            checked: sr.checked
            enabled: !sr.busy
            onToggled: (on) => sr.toggled(on)
        }
    }
    // How updates come (0.9.6, the board "UpdatesChoice"): by themselves, ask
    // me first, only when I check; each with its small picture
    component HowCard: Rectangle {
        id: hc
        property string how
        property string name
        property string sub
        property bool recommended: false
        readonly property bool on: page.how === how
        readonly property bool busy: UpdatesInfo.pending === "mode:" + how
        readonly property real need: hcText.implicitHeight + 24
        radius: page.c.square ? 0 : 10
        color: on ? page.toneSoft("info") : page.tileColor
        border.width: on ? (page.mono ? 3 : 2) : 1
        border.color: on ? page.acc : page.ringOff
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.description: sub
        Accessible.checked: on
        Accessible.onPressAction: if (!hc.on) UpdatesInfo.setMode(hc.how)
        Column {
            id: hcText
            x: 13; y: 12
            width: parent.width - 26
            spacing: 6
            Item {
                width: parent.width
                height: 44
                // The picture: an arrow into a box with a tick; a bell asking; a turn you make
                Item {
                    width: 52; height: 44
                    PathIcon {
                        visible: hc.how === "auto"
                        x: 4; y: 0; size: 40; lineWidth: 1.6; color: page.mono ? page.c.text : page.c.muted
                        path: "M3 13h13v7H3z"
                    }
                    PathIcon {
                        visible: hc.how === "auto"
                        x: 4; y: 0; size: 40; lineWidth: 1.8; color: page.acc
                        path: "M9.5 2v10 M6.5 9l3 3 3-3"
                    }
                    PathIcon {
                        visible: hc.how === "ask"
                        x: 2; y: 2; size: 40; lineWidth: 1.6; color: page.mono ? page.c.text : page.c.muted
                        path: "M5 17h12l-1.5-2.5v-5a4.5 4.5 0 0 0-9 0v5z M9 19.5a2 2 0 0 0 4 0"
                    }
                    PathIcon {
                        visible: hc.how === "manual"
                        x: 4; y: 2; size: 40; lineWidth: 1.8; color: page.acc
                        path: "M18 9a7.5 7.5 0 1 0 1.3 5.5 M18.6 4v5.4h-5.4"
                    }
                    Rectangle {   // the tick, the question, the hand's dot
                        x: hc.how === "auto" ? 26 : hc.how === "ask" ? 27 : 18
                        y: hc.how === "auto" ? 25 : hc.how === "ask" ? 0 : 19
                        width: hc.how === "manual" ? 7 : 16; height: width
                        radius: page.c.square && page.mono ? 0 : width / 2
                        color: hc.how === "auto" ? (page.mono ? page.c.text : page.greenHue) : hc.how === "ask" ? page.acc : (page.mono ? page.c.text : page.c.muted)
                        Text {
                            visible: hc.how !== "manual"
                            anchors.centerIn: parent
                            text: hc.how === "auto" ? "✓" : "?"
                            color: page.mono ? page.c.bg : "#FFFFFF"
                            font.family: page.t.font; font.pixelSize: 11; font.weight: Font.Bold
                        }
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    y: 2
                    width: 16; height: 16
                    radius: page.c.square ? 0 : 8
                    color: hc.on ? (page.mono ? page.c.bg : "#FFFFFF") : "transparent"
                    border.width: hc.on ? 5 : 1.5
                    border.color: hc.on ? page.acc : page.ringOff
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                Text { text: hc.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Rectangle {
                    visible: hc.recommended
                    width: recText.implicitWidth + 12; height: recText.implicitHeight + 4
                    radius: page.c.square ? 0 : 5
                    color: page.mono ? page.c.text : page.toneSoft("ok")
                    Text { id: recText; anchors.centerIn: parent; text: qsTr("Recommended"); color: page.mono ? page.c.bg : page.greenInk; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; text: hc.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1 }
        }
        MouseArea {
            anchors.fill: parent
            enabled: !hc.on && UpdatesInfo.pending.indexOf("mode:") !== 0
            cursorShape: Qt.PointingHandCursor
            onClicked: UpdatesInfo.setMode(hc.how)
        }
    }
    component HowUpdates: Column {
        id: hu
        spacing: 9
        Text {
            text: qsTr("HOW UPDATES COME")
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: Qt.locale().textDirection === Qt.RightToLeft ? 0 : 0.5
            Accessible.role: Accessible.Heading
            Accessible.name: qsTr("How updates come")
        }
        Row {
            id: hows
            width: parent.width
            spacing: 10
            readonly property real cardW: (width - 2 * spacing) / 3
            readonly property real cardH: Math.max(howA.need, howB.need, howC.need)
            HowCard { id: howA; width: hows.cardW; height: hows.cardH; how: "auto"; recommended: true; name: qsTr("By themselves")
                      sub: qsTr("Downloaded quietly. A restart puts them in. Security fixes come soonest.") }
            HowCard { id: howB; width: hows.cardW; height: hows.cardH; how: "ask"; name: qsTr("Ask me first")
                      sub: qsTr("Zirah looks once a day and tells you. Nothing downloads until you say so.") }
            HowCard { id: howC; width: hows.cardW; height: hows.cardH; how: "manual"; name: qsTr("Only when I check")
                      sub: qsTr("Zirah never looks by itself. Press Check now when you want one.") }
        }
        // Versions the person skipped: one row each, to take after all
        Repeater {
            model: page.userSkipped
            delegate: Card {
                required property string modelData
                width: hu.width
                padding: 0
                Item {
                    width: parent.width
                    height: Math.max(skipWords.implicitHeight, takeBack.height) + 18
                    Text {
                        id: skipWords
                        x: 14
                        width: parent.width - 28 - takeBack.width - 12
                        anchors.verticalCenter: parent.verticalCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Skipped: %1").arg(page.fx(modelData))
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    // (GhostButton is for the green card: on this white one it couldn't be seen)
                    PushButton {
                        id: takeBack
                        anchors.right: parent.right; anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        height: 32
                        text: qsTr("Take it after all")
                        enabled: UpdatesInfo.pending !== "unskip"
                        onClicked: UpdatesInfo.unskip(modelData)
                    }
                }
            }
        }
    }

    // Stable or Beta
    component ChannelCard: Rectangle {
        id: cc
        property string name
        property string sub
        property string glyph
        property bool on: false
        signal picked()
        readonly property real need: ccText.implicitHeight + 22
        radius: page.c.square ? 0 : 10
        color: on ? page.toneSoft("info") : page.tileColor
        border.width: on ? 2 : 1
        border.color: on ? page.acc : page.ringOff
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
        Accessible.onPressAction: if (!cc.on) cc.picked()
        Column {
            id: ccText
            x: 12; y: 11
            width: parent.width - 24
            spacing: 6
            Item {
                width: parent.width
                height: 20
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16
                    radius: page.c.square ? 0 : 8
                    color: cc.on ? (page.mono ? page.c.bg : "#FFFFFF") : "transparent"
                    border.width: cc.on ? 5 : 1.5
                    border.color: cc.on ? page.acc : page.ringOff
                }
                Text {
                    x: 24
                    anchors.verticalCenter: parent.verticalCenter
                    text: cc.name
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                }
                PathIcon { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: cc.on ? page.acc : page.c.muted; path: cc.glyph }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; text: cc.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1 }
        }
        MouseArea {
            anchors.fill: parent
            enabled: !cc.on && UpdatesInfo.pending !== "channel"
            cursorShape: Qt.PointingHandCursor
            onClicked: cc.picked()
        }
    }

    // Where updates come from and the switches (up to date); what's new beside
    // the switches (downloading)
    component SettingsRow: Row {
        id: settingsRow
        spacing: 12
        readonly property bool news: page.view === "downloading" && page.notes.length > 0
        readonly property bool hasLeft: page.view === "uptodate" || news
        readonly property real leftWidth: !hasLeft ? 0 : !switchCard.visible ? width : news ? (width - spacing) * 1.3 / 2.3 : (width - spacing) / 2
        readonly property real cardHeight: Math.max(channelCard.visible ? channelCard.implicitHeight : 0, newsCard.visible ? newsCard.implicitHeight : 0, switchCard.visible ? switchCard.need : 0)
        Card {
            id: channelCard
            visible: page.view === "uptodate"
            width: settingsRow.leftWidth
            height: settingsRow.cardHeight
            padding: 15
            spacing: 10
            Text {
                text: qsTr("Updates come from")
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Row {
                id: channels
                width: parent.width
                spacing: 10
                readonly property real cardHeight: Math.max(stableCard.need, betaCard.need)
                ChannelCard {
                    id: stableCard
                    width: (parent.width - parent.spacing) / 2
                    height: channels.cardHeight
                    name: qsTr("Stable")
                    // A beta (or release candidate) follows Beta: Stable has
                    // nothing until the first finished release, which moves
                    // this computer over by itself (scripts/release.conf)
                    readonly property bool closed: !!page.about.stage && page.s.Channel === "beta"
                    sub: closed ? qsTr("Opens with the first finished release; this computer moves over by itself")
                                : qsTr("Tested in Beta first, then sent out in waves")
                    glyph: page.shieldD
                    on: page.s.Channel !== "beta"
                    enabled: !closed
                    opacity: closed ? 0.55 : 1
                    onPicked: UpdatesInfo.setChannel("stable")
                }
                ChannelCard {
                    id: betaCard
                    width: (parent.width - parent.spacing) / 2
                    height: channels.cardHeight
                    name: qsTr("Beta")
                    sub: qsTr("New things first, about weekly. Goes back like any update.")
                    glyph: "M9 3h6 M10 3v6l-5 9a2 2 0 0 0 1.8 3h10.4a2 2 0 0 0 1.8-3l-5-9V3 M7.5 15h9"
                    on: page.s.Channel === "beta"
                    onPicked: UpdatesInfo.setChannel("beta")
                }
            }
            Text {
                visible: UpdatesInfo.pending === "channel"
                text: qsTr("Waiting for the administrator’s password…")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Card {
            id: newsCard
            visible: settingsRow.news
            width: settingsRow.leftWidth
            height: settingsRow.cardHeight
            padding: 15
            spacing: 10
            Text {
                text: qsTr("What’s new in %1").arg(page.newsVersion)
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Grid {
                width: parent.width
                columns: 2
                columnSpacing: 14
                rowSpacing: 10
                Repeater {
                    model: page.notes
                    delegate: NewsItem { required property var modelData; width: (newsCard.width - 30 - 14) / 2; note: modelData }
                }
            }
        }
        Card {
            id: switchCard
            // (the switches' own height; the card may be taller, beside a taller one)
            readonly property real need: meteredSwitch.height + 8
            // (downloads by themselves only: the others download when asked)
            visible: page.how === "auto"
            width: settingsRow.hasLeft ? parent.width - settingsRow.leftWidth - parent.spacing : parent.width
            height: settingsRow.cardHeight
            implicitHeight: need
            padding: 0
            Item {
                width: parent.width
                height: switchCard.height
                Column {
                    x: 16
                    width: parent.width - 32
                    anchors.verticalCenter: parent.verticalCenter
                    SwitchRow {
                        id: meteredSwitch
                        first: true
                        title: qsTr("Wait while on a metered connection")
                        sub: qsTr("Phone hotspots and paid Wi-Fi")
                        note: page.s.Metered === "yes" || page.s.Metered === "no" ? "" : qsTr("Zirah can’t tell metered networks apart yet.")
                        checked: page.s.WaitOnMetered === true
                        busy: UpdatesInfo.pending === "metered"
                        onToggled: (on) => UpdatesInfo.setWaitOnMetered(on)
                    }
                }
            }
        }
    }


    // ================= what went wrong =================
    Text {
        visible: UpdatesInfo.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: UpdatesInfo.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Text {
        visible: page.mode === "loading"
        text: qsTr("Asking Zirah’s update service…")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ================= no update service: this version, and what's to come =================
    PageHero {
        id: noneHero
        visible: page.mode === "none"
        width: parent.width
        hue: "#10B981"
        deep: true
        padding: 20
        Item {
            width: parent.width
            height: noneRow.implicitHeight
            Rings { deep: noneHero.d; pad: 20 }
            Row {
                id: noneRow
                width: parent.width
                spacing: 18
                Rectangle {
                    width: 68; height: 68
                    radius: page.c.square ? 0 : 14
                    color: noneHero.d.chip; border.width: 1; border.color: noneHero.d.chipBorder
                    FxIcon { anchors.centerIn: parent; size: 50; iconId: "updates" }
                }
                Column {
                    width: parent.width - 68 - 18
                    spacing: 4
                    Kicker { width: parent.width; text: qsTr("THIS VERSION"); color: noneHero.muted }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.about.os || "Zirah"; color: noneHero.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: [page.about.version ? qsTr("Version %1").arg(page.about.version) : "", UpdatesInfo.built ? qsTr("built %1").arg(UpdatesInfo.built) : "", qsTr("from Debian 13")].filter((x) => x).join(" · ")
                        color: noneHero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; topPadding: 4
                        text: qsTr("Updates come with the sealed Zirah. It keeps two copies of Zirah, so any update can be undone. This build isn’t sealed, so it doesn’t update itself.")
                        color: noneHero.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Flow {
                        width: parent.width; topPadding: 6
                        spacing: 6
                        Text { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("With it:"); color: noneHero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Repeater {
                            model: [qsTr("Updates while you work"), qsTr("Signed by Zirah"), qsTr("Going back in one click"), qsTr("Back by itself if one fails")]
                            delegate: Rectangle {
                                required property string modelData
                                width: chipText.implicitWidth + 18; height: 22; radius: page.c.square ? 0 : 11
                                color: noneHero.d.chip; border.width: 1; border.color: noneHero.d.chipBorder
                                Text { id: chipText; anchors.centerIn: parent; text: modelData; color: noneHero.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                }
            }
        }
    }

    // ================= up to date (or one is available, or it couldn't look) =================
    PageHero {
        id: upHero
        visible: page.view === "uptodate"
        width: parent.width
        // (amber while it waits on a metered connection)
        hue: page.up.metered ? page.amberHue : page.greenHue
        deep: true
        padding: 20
        Accessible.role: Accessible.Grouping
        Accessible.name: page.up.title
        Item {
            width: parent.width
            height: Math.max(70, upWords.implicitHeight, upActs.implicitHeight)
            Rings { deep: upHero.d; pad: 20 }
            HeroTile { id: upTile; anchors.verticalCenter: parent.verticalCenter; deep: upHero.d; tick: page.up.tick }
            Column {
                id: upWords
                x: upTile.width + 20
                width: parent.width - x - upActs.width - 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Kicker { width: parent.width; text: page.up.kicker; color: upHero.muted }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.up.title
                    color: upHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.up.sub
                    color: page.failed ? upHero.text : upHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                // Smaller updates: what it downloads, and what a whole download would be
                Text {
                    visible: !!page.up.size
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.up.size || ""
                    color: upHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    font.features: { "tnum": 1 }
                }
                Text {
                    visible: !!page.up.whole
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.up.whole || ""
                    color: upHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    font.features: { "tnum": 1 }
                }
            }
            Column {
                id: upActs
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                GoButton {
                    text: page.up.button
                    spinning: page.checking && page.up.act === "check"
                    enabled: !(page.checking && page.up.act === "check") && UpdatesInfo.pending !== "download"
                    onClicked: page.heroAct(page.up.act)
                }
                // A new version: say no to it, or look again (Check now is always on the page)
                GhostButton {
                    visible: page.available !== "" && !page.up.metered
                    deep: upHero.d
                    text: qsTr("Skip this version")
                    enabled: UpdatesInfo.pending !== "skip"
                    onClicked: page.askSkip(page.available)
                }
                GhostButton {
                    visible: page.up.act !== "check"
                    deep: upHero.d
                    text: page.checking ? qsTr("Checking…") : qsTr("Check now")
                    enabled: !page.checking
                    onClicked: UpdatesInfo.check()
                }
                GhostButton {
                    visible: page.userWentBack !== "" && page.available === ""
                    deep: upHero.d
                    text: qsTr("Back to %1…").arg(page.userWentBack)
                    enabled: UpdatesInfo.pending !== "tryagain"
                    onClicked: page.askTryAgain(page.userWentBack)
                }
            }
        }
    }

    // ================= downloading =================
    PageHero {
        id: dlHero
        visible: page.view === "downloading"
        width: parent.width
        hue: page.greenHue
        deep: true
        padding: 20
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Downloading Zirah %1: %2%").arg(page.incoming).arg(page.progress)
        Item {
            width: parent.width
            height: Math.max(100, dlWords.implicitHeight, pauseButton.height)
            Rings { deep: dlHero.d; pad: 20; two: false }
            Item {
                id: dlRing
                width: 100; height: 100
                anchors.verticalCenter: parent.verticalCenter
                Accessible.role: Accessible.ProgressBar
                Accessible.name: page.comparing ? qsTr("%1% compared").arg(page.ringPct) : qsTr("%1% downloaded").arg(page.progress)
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: dlHero.d.track; strokeWidth: 10; fillColor: "transparent"
                        PathAngleArc { centerX: 50; centerY: 50; radiusX: 40; radiusY: 40; startAngle: 0; sweepAngle: 360 }
                    }
                    ShapePath {
                        strokeColor: page.mono ? page.c.bg : "#FFFFFF"; strokeWidth: 10; fillColor: "transparent"
                        capStyle: page.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                        PathAngleArc { centerX: 50; centerY: 50; radiusX: 40; radiusY: 40; startAngle: -90; sweepAngle: 3.6 * Math.max(0.5, page.ringPct) }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    text: qsTr("%1%").arg(page.ringPct)
                    color: dlHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                    font.features: { "tnum": 1 }
                }
            }
            Column {
                id: dlWords
                x: dlRing.width + 22
                width: parent.width - x - pauseButton.width - 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Kicker {
                    width: parent.width
                    text: page.pieced && page.dl.step === "comparing" ? qsTr("COMPARING · WHAT’S ALREADY HERE")
                        : page.pieced && page.dl.step === "writing" ? qsTr("PUTTING IT IN PLACE")
                        : page.pieced ? qsTr("DOWNLOADING · ONLY THE MISSING PIECES")
                        : page.wholeNow ? qsTr("DOWNLOADING · THE WHOLE UPDATE")
                        : qsTr("DOWNLOADING · IN THE BACKGROUND")
                    color: dlHero.muted
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.incoming ? page.fx(page.incoming) : qsTr("An update for Zirah")
                    color: dlHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    visible: page.wholeNow
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.dl && page.dl.reason === "noRanges"
                          ? qsTr("The update server didn’t send pieces, so Zirah is downloading the whole update (%1).").arg(UpdatesInfo.bytes(page.wholeSize))
                          : qsTr("The pieces didn’t match, so Zirah is downloading the whole update (%1).").arg(UpdatesInfo.bytes(page.wholeSize))
                    color: dlHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.dlWords
                    color: dlHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    font.features: { "tnum": 1 }
                }
                Item { width: 1; height: 2 }
                Rectangle {
                    width: Math.min(parent.width, calmRow.implicitWidth + 20)
                    height: 24
                    radius: page.c.square ? 0 : 12
                    color: dlHero.d.chip
                    border.width: 1; border.color: dlHero.d.chipBorder
                    Row {
                        id: calmRow
                        anchors.centerIn: parent
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; color: dlHero.text; path: page.shieldD }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.pieced ? qsTr("If it breaks off, it carries on where it stopped.") : qsTr("Nothing changes until you restart.")
                            color: dlHero.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                }
            }
            GhostButton {
                id: pauseButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                deep: dlHero.d
                filled: true
                glyph: page.pauseD
                text: UpdatesInfo.pending === "pause" ? qsTr("Pausing…") : qsTr("Pause")
                enabled: UpdatesInfo.pending !== "pause"
                onClicked: UpdatesInfo.pause()
            }
        }
    }

    // ================= ready to install =================
    PageHero {
        id: readyHero
        visible: page.view === "ready"
        width: parent.width
        hue: page.greenHue
        deep: true
        padding: 18
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Zirah %1 is ready to install").arg(page.ready)
        Item {
            width: parent.width
            height: Math.max(66, readyWords.implicitHeight, readyActs.implicitHeight)
            Rings { deep: readyHero.d; pad: 18 }
            HeroTile { id: readyTile; width: 66; height: 66; anchors.verticalCenter: parent.verticalCenter; deep: readyHero.d }
            Column {
                id: readyWords
                x: readyTile.width + 18
                width: parent.width - x - readyActs.width - 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Kicker { width: parent.width; text: qsTr("READY TO INSTALL"); color: readyHero.muted }
                Row {
                    width: parent.width
                    spacing: 10
                    Text {
                        id: readyTitle
                        width: Math.min(implicitWidth, parent.width - (secChip.visible ? secChip.width + 10 : 0))
                        elide: Text.ElideRight
                        text: page.fx(page.ready)
                        color: readyHero.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    // A security fix: said so, in amber
                    Rectangle {
                        id: secChip
                        visible: page.s.Security === true
                        anchors.verticalCenter: readyTitle.verticalCenter
                        width: secRow.implicitWidth + 18; height: 22
                        radius: page.c.square ? 0 : 11
                        color: page.mono ? page.c.bg : "#FDE68A"
                        Row {
                            id: secRow
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: page.mono ? page.c.text : "#78350F"; path: page.shieldD }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Security fix"); color: page.mono ? page.c.text : "#78350F"; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    // (what was fetched, not the whole copy: 0.9.1 said 1.5 GB for 0.3 GB, 17 Dec 2026)
                    text: (page.readyFetched > 0 || page.size > 0 ? qsTr("%1, downloaded while you worked.").arg(UpdatesInfo.bytes(page.readyFetched > 0 ? page.readyFetched : page.size)) : qsTr("Downloaded while you worked."))
                          + " " + qsTr("It went into the second copy of Zirah, so nothing changes until you restart.")
                    color: readyHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    lineHeight: 1.1
                }
                Item { visible: page.notes.length > 0; width: 1; height: 2 }
                NewsChips { visible: page.notes.length > 0; width: parent.width; deep: readyHero.d; label: qsTr("New:") }
            }
            Column {
                id: readyActs
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                readonly property real w: Math.max(restartNow.implicitWidth, laterButton.implicitWidth, skipReady.implicitWidth)
                GoButton {
                    id: restartNow
                    width: readyActs.w
                    text: UpdatesInfo.pending === "restart" ? qsTr("Restarting…") : qsTr("Restart now")
                    enabled: UpdatesInfo.pending !== "restart"
                    onClicked: page.askRestart()
                }
                GhostButton {
                    id: laterButton
                    width: readyActs.w
                    deep: readyHero.d
                    text: qsTr("Later")
                    onClicked: if (page.host) page.host.toast(qsTr("Zirah %1 goes in the next time this computer restarts.").arg(page.ready))
                }
                GhostButton {
                    id: skipReady
                    width: readyActs.w
                    deep: readyHero.d
                    text: qsTr("Skip this version")
                    enabled: UpdatesInfo.pending !== "skip"
                    onClicked: page.askSkip(page.ready)
                }
            }
        }
    }

    // ================= downloaded, waiting for its add-ons =================
    PageHero {
        id: heldHero
        visible: page.view === "held"
        width: parent.width
        hue: page.greenHue
        deep: true
        padding: 18
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Zirah %1 waits for %2").arg(page.held.version || "").arg(page.heldWhat)
        Item {
            width: parent.width
            height: Math.max(66, heldWords.implicitHeight, heldActs.implicitHeight)
            Rings { deep: heldHero.d; pad: 18 }
            HeroTile { id: heldTile; width: 66; height: 66; anchors.verticalCenter: parent.verticalCenter; deep: heldHero.d }
            Column {
                id: heldWords
                x: heldTile.width + 18
                width: parent.width - x - heldActs.width - 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Kicker {
                    width: parent.width; color: heldHero.muted
                    text: page.heldTitles.length > 1 ? qsTr("DOWNLOADED · WAITING FOR %1 ADD-ONS").arg(page.heldTitles.length) : qsTr("DOWNLOADED · WAITING FOR ONE ADD-ON")
                }
                Row {
                    width: parent.width
                    spacing: 10
                    Text {
                        id: heldTitle
                        text: page.fx(page.held.version || "")
                        color: heldHero.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Rectangle {
                        visible: page.held.security === true
                        anchors.verticalCenter: heldTitle.verticalCenter
                        width: heldSecRow.implicitWidth + 18; height: 22
                        radius: page.c.square ? 0 : 11
                        color: page.mono ? page.c.bg : "#FDE68A"
                        Row {
                            id: heldSecRow
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: page.mono ? page.c.text : "#78350F"; path: page.shieldD }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Security fix"); color: page.mono ? page.c.text : "#78350F"; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (page.held.size > 0 ? qsTr("%1, downloaded while you worked.").arg(UpdatesInfo.bytes(page.held.size)) : qsTr("Downloaded while you worked."))
                          + " " + (page.held.security === true
                                   ? (page.heldMany ? qsTr("It goes into the second copy of Zirah once %1 for %2 are ready. It’s a security fix, so you can take it now, with simple graphics until the driver is ready.")
                                                    : qsTr("It goes into the second copy of Zirah once %1 for %2 is ready. It’s a security fix, so you can take it now, with simple graphics until the driver is ready.")).arg(page.heldWhat).arg(page.held.version)
                                   : (page.heldMany ? qsTr("It goes into the second copy of Zirah once %1 for %2 are ready, so your graphics keep working.")
                                                    : qsTr("It goes into the second copy of Zirah once %1 for %2 is ready, so your graphics keep working.")).arg(page.heldWhat).arg(page.held.version))
                    color: heldHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    lineHeight: 1.1
                }
            }
            Column {
                id: heldActs
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                readonly property real w: Math.max(heldGo.implicitWidth, heldDetails.implicitWidth)
                GoButton {
                    id: heldGo
                    width: heldActs.w
                    // Only a security fix may go in without its add-ons
                    text: page.held.security === true ? (Addons.pending !== "" ? qsTr("Restarting…") : qsTr("Update now")) : qsTr("Restart to update")
                    enabled: page.held.security === true && Addons.pending === ""
                    onClicked: page.askWithoutAddons()
                }
                GhostButton {
                    id: heldDetails
                    width: heldActs.w
                    deep: heldHero.d
                    text: qsTr("Drivers…")
                    onClicked: if (page.host) page.host.open("drivers")
                }
            }
        }
    }
    // The line this page gains: which add-on it waits for, and how long
    Rectangle {
        visible: page.view === "held"
        width: parent.width
        height: Math.max(60, heldLine.implicitHeight + 24)
        radius: page.c.square ? 0 : 12
        color: page.toneSoft("warn")
        border.width: 1; border.color: page.toneLine("warn")
        FxIcon { id: heldIcon; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 36; iconId: "drivers" }
        Column {
            id: heldLine
            anchors.left: heldIcon.right; anchors.leftMargin: 12
            anchors.right: heldPill.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Waiting for %1 for %2").arg(page.heldWhat).arg(page.held.version || "")
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: page.heldMany ? qsTr("Zirah builds each add-on for each version. These aren’t published yet; Zirah checks every day and tells you when they’re ready.")
                                    : qsTr("Zirah builds each add-on for each version. This one isn’t published yet; Zirah checks every day and tells you when it’s ready.")
                color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Rectangle {
            id: heldPill
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: heldPillText.implicitWidth + 18; height: 22
            radius: page.c.square ? 0 : 11
            color: page.mono ? page.c.text : page.toneFill("warn")
            Text {
                id: heldPillText
                anchors.centerIn: parent
                text: page.heldDays === 0 ? qsTr("Waiting · since today") : page.heldDays === 1 ? qsTr("Waiting · 1 day") : qsTr("Waiting · %1 days").arg(page.heldDays)
                color: page.mono ? page.c.bg : "#111827"
                font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
            }
        }
    }

    // ================= updated: the new version, and a way back =================
    PageHero {
        id: updHero
        visible: page.view === "updated"
        width: parent.width
        hue: page.greenHue
        deep: true
        padding: 20
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Zirah %1 is running").arg(page.current)
        Item {
            width: parent.width
            height: Math.max(70, updWords.implicitHeight)
            Rings { deep: updHero.d; pad: 20 }
            HeroTile { id: updTile; anchors.verticalCenter: parent.verticalCenter; deep: updHero.d; tick: true }
            Column {
                id: updWords
                x: updTile.width + 20
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Kicker { width: parent.width; text: qsTr("UPDATED %1").arg(page.dayWord(page.s.UpdatedAt || 0)).toUpperCase(); color: updHero.muted }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah %1 is running").arg(page.current)
                    color: updHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Switched over when you restarted %1. Your files and settings came along.").arg(page.atWords(page.s.UpdatedAt || 0))
                          + (page.trial && page.previous !== ""
                             ? " " + qsTr("Until it has started properly, this computer goes back to %1 by itself if it doesn’t.").arg(page.previous) : "")
                    color: updHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Item { visible: page.notes.length > 0; width: 1; height: 3 }
                NewsChips { visible: page.notes.length > 0; width: parent.width; deep: updHero.d; label: qsTr("What’s new:") }
            }
        }
    }
    Card {
        id: goBackCard
        // The first days after an update (updated), and on until the next one
        // takes the second copy (uptodate): the version before is still there
        visible: (page.view === "updated" || page.view === "uptodate") && page.previous !== ""
        width: parent.width
        padding: 14
        spacing: 12
        Item {
            width: parent.width
            height: Math.max(36, gbText.implicitHeight, goBackButton.height)
            IconBox { anchors.verticalCenter: parent.verticalCenter; px: 36; glyph: page.undoD }
            Column {
                id: gbText
                x: 48
                width: parent.width - x - goBackButton.width - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Something not right? Go back to %1").arg(page.previous); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Zirah %1 is still on this computer, in the second copy, until the next update.").arg(page.previous); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            PushButton {
                id: goBackButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 32
                text: qsTr("Go back…")
                enabled: !page.askingBack && UpdatesInfo.pending !== "goback"
                onClicked: page.askingBack = true
            }
        }
        // "Go back to …?", asked right here
        Rectangle {
            visible: page.askingBack
            x: 48
            width: parent.width - 48
            height: Math.max(askBackText.implicitHeight, askBackButtons.height) + 28
            radius: page.c.square ? 0 : 8
            color: page.mono ? page.c.bg : page.dark ? "#2C2C30" : page.t.style === "unix" || page.t.style === "gray" ? page.t.popSolid : "#FFFFFF"
            border.width: 1
            border.color: page.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.16) : page.t.style === "unix" ? "#2A2D38" : page.t.style === "gray" ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Go back to Zirah %1?").arg(page.previous)
            Column {
                id: askBackText
                x: 16
                width: parent.width - 32 - askBackButtons.width - 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Go back to Zirah %1?").arg(page.previous); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("This computer restarts into %1. Zirah %2 stays until the next update, so you can come back to it.").arg(page.previous).arg(page.current)
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1
                }
            }
            Row {
                id: askBackButtons
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { text: qsTr("Cancel"); fontSize: 12.5; onClicked: page.askingBack = false }
                PushButton {
                    primary: true
                    fontSize: 12.5
                    text: UpdatesInfo.pending === "goback" ? qsTr("Waiting…") : qsTr("Restart into %1").arg(page.previous)
                    enabled: UpdatesInfo.pending !== "goback"
                    onClicked: UpdatesInfo.goBack()
                }
            }
        }
    }

    // ================= went back by itself =================
    PageHero {
        id: backHero
        visible: page.view === "wentback"
        width: parent.width
        hue: page.amberHue
        deep: true
        padding: 20
        Accessible.role: Accessible.Grouping
        Accessible.name: backTitle.text
        Item {
            width: parent.width
            height: Math.max(70, backWords.implicitHeight)
            Rings { deep: backHero.d; pad: 20; two: false }
            HeroTile { id: backTile; anchors.verticalCenter: parent.verticalCenter; deep: backHero.d; glyph: page.undoD }
            Column {
                id: backWords
                x: backTile.width + 20
                width: parent.width - x - 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                Kicker { width: parent.width; text: qsTr("WENT BACK BY ITSELF"); color: backHero.muted }
                Text {
                    id: backTitle
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah %1 didn’t start properly, so this computer went back to %2").arg(page.wentBack).arg(page.current)
                    color: backHero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                    lineHeight: 1.1
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Nothing of yours was changed. Zirah won’t offer %1 again; it waits for a fixed version.").arg(page.wentBack)
                    color: backHero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Item { width: 1; height: 4 }
                Flow {
                    width: parent.width
                    spacing: 8
                    GoButton {
                        height: 32
                        ink: page.amberInk
                        text: qsTr("Try %1 again").arg(page.wentBack)
                        enabled: UpdatesInfo.pending !== "tryagain"
                        onClicked: page.askTryAgain(page.wentBack)
                    }
                    // A report of the tries, for whoever helps
                    GhostButton {
                        deep: backHero.d
                        text: qsTr("Save a report…")
                        enabled: !UpdatesInfo.reportBusy
                        onClicked: reportDialog.show()
                    }
                    Text {
                        width: Math.min(implicitWidth, backWords.width)
                        height: Math.max(32, implicitHeight)
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Nothing is sent: it’s saved where you choose.")
                        color: backHero.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            // Put this card away (it stays in the history)
            Rectangle {
                id: wentBackClose
                anchors.right: parent.right; anchors.rightMargin: -8
                y: -8
                width: 22; height: 22
                radius: page.c.square ? 0 : 5
                color: closeMouse.containsMouse ? backHero.d.soft : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Dismiss")
                Accessible.onPressAction: UpdatesInfo.dismissWentBack(page.wentBack)
                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.2; color: backHero.muted; path: "M6 6l12 12 M18 6L6 18" }
                MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: UpdatesInfo.dismissWentBack(page.wentBack) }
                HoverTip { target: wentBackClose; hovered: closeMouse.containsMouse; text: qsTr("Dismiss") }
            }
        }
    }
    // The tries, drawn
    Card {
        visible: page.view === "wentback" && page.tries.length > 0
        width: parent.width
        padding: 16
        spacing: 14
        CardTitle {
            title: page.capital(page.dayWord(page.tries.length > 0 ? page.tries[0].time : 0))
            sub: page.triesOf === 3 ? qsTr("Each try that didn’t reach the desktop counted; after three, the previous version started.")
                                    : qsTr("Each try that didn’t reach the desktop counted; after %1, the previous version started.").arg(page.triesOf)
        }
        Item {
            id: timeline
            width: parent.width
            height: childrenRect.height
            readonly property int n: Math.max(1, page.tries.length)
            readonly property real cell: width / n
            Accessible.role: Accessible.List
            Accessible.name: qsTr("The tries")
            // The line between the tries
            Repeater {
                model: Math.max(0, page.tries.length - 1)
                delegate: Rectangle {
                    required property int index
                    x: timeline.cell * (index + 0.5) + 18
                    y: 13
                    width: Math.max(0, timeline.cell - 36)
                    height: 2
                    color: page.faintLine
                }
            }
            Repeater {
                model: page.tries
                delegate: Column {
                    id: tryCol
                    required property var modelData
                    required property int index
                    x: timeline.cell * index
                    width: timeline.cell
                    spacing: 4
                    Accessible.role: Accessible.ListItem
                    Accessible.name: [modelData.time > 0 ? page.clock(modelData.time) : "", modelData.name, modelData.sub].join(", ")
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 28; height: 28
                        radius: page.c.square ? 0 : 14
                        color: page.toneFill(tryCol.modelData.ok ? "ok" : "bad")
                        PathIcon {
                            anchors.centerIn: parent
                            size: tryCol.modelData.ok ? 13 : 12; lineWidth: 3.4
                            color: page.mono ? page.c.bg : "#FFFFFF"
                            path: tryCol.modelData.ok ? page.checkD : "M6 6l12 12 M18 6L6 18"
                        }
                    }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: tryCol.modelData.time > 0 ? page.clock(tryCol.modelData.time) : ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.features: { "tnum": 1 } }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: tryCol.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: tryCol.modelData.sub; color: page.toneInk(tryCol.modelData.ok ? "ok" : "bad"); font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }

    // ================= up to date: where updates come from, and how =================
    // ================= smaller updates: what an update downloads =================
    Row {
        id: sizeRow
        visible: page.view === "uptodate" && page.available !== "" && page.wholeSize > 0
        width: parent.width
        spacing: 12
        readonly property bool hasLast: page.lastDownloads.length > 0
        readonly property real cardHeight: Math.max(getCard.implicitHeight, hasLast ? lastCard.implicitHeight : 0)
        Card {
            id: getCard
            width: sizeRow.hasLast ? (parent.width - parent.spacing) * 0.58 : parent.width
            height: sizeRow.cardHeight
            padding: 16
            spacing: 12
            CardTitle { title: qsTr("What this update downloads"); sub: page.saving ? qsTr("Only the pieces this computer doesn’t have") : "" }
            SizeLine {
                name: page.fx(page.available)
                value: page.saving ? qsTr("%1 of %2").arg(UpdatesInfo.bytes(page.toGet)).arg(UpdatesInfo.bytes(page.wholeSize))
                                   : UpdatesInfo.bytes(page.toGet >= 0 ? page.toGet : page.wholeSize)
                part: page.toGet >= 0 ? page.toGet / page.wholeSize : 1
            }
            Repeater {
                model: page.addonSizes
                delegate: SizeLine {
                    required property var modelData
                    readonly property bool same: modelData.download === 0
                    name: qsTr("%1 add-on").arg(page.addonTitle(modelData.name))
                    quiet: same
                    value: same ? qsTr("Unchanged, nothing to download")
                         : typeof modelData.download === "number" && modelData.download < modelData.whole ? qsTr("%1 of %2").arg(UpdatesInfo.bytes(modelData.download)).arg(UpdatesInfo.bytes(modelData.whole))
                         : UpdatesInfo.bytes(modelData.whole)
                    part: typeof modelData.download === "number" ? modelData.download / Math.max(1, modelData.whole) : 1
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: page.saving ? qsTr("The rest comes from both copies of Zirah on this computer. Every piece is checked against Zirah’s signed list, and the whole update again at the end.")
                                  : qsTr("Checked against Zirah’s signed list before it goes in.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
            }
        }
        Card {
            id: lastCard
            visible: sizeRow.hasLast
            width: parent.width - getCard.width - parent.spacing
            height: sizeRow.cardHeight
            padding: 16
            spacing: 12
            CardTitle { title: qsTr("The last updates"); sub: qsTr("What each one downloaded") }
            Repeater {
                model: page.lastDownloads
                delegate: SizeLine {
                    required property var modelData
                    name: page.fx(modelData.version)
                    value: modelData.mode === "pieces" && modelData.whole > 0 ? qsTr("%1 of %2").arg(UpdatesInfo.bytes(modelData.bytes)).arg(UpdatesInfo.bytes(modelData.whole))
                                                                             : qsTr("%1, the whole update").arg(UpdatesInfo.bytes(modelData.bytes))
                    part: modelData.whole > 0 ? modelData.bytes / modelData.whole : 1
                }
            }
        }
    }

    // ================= smaller updates: putting it together =================
    Card {
        id: puzzleCard
        visible: page.view === "downloading" && page.pieced
        width: parent.width
        padding: 16
        spacing: 12
        readonly property string step: page.dl ? page.dl.step || "" : ""
        CardTitle {
            title: qsTr("Putting %1 together").arg(page.fx(page.incoming || (page.dl ? page.dl.version : "")))
            sub: puzzleCard.step === "comparing" || puzzleCard.step === "lists" ? qsTr("Looking up every piece in both copies")
               : puzzleCard.step === "writing" ? qsTr("Every piece checked out")
               : qsTr("Each piece is checked as it arrives")
        }
        Row {
            id: sourceRow
            width: parent.width
            spacing: 10
            readonly property real tileW: (width - 2 * spacing) / 3
            Repeater {
                model: [
                    { kind: "a", where: qsTr("This copy · %1").arg(page.current), what: page.dl ? qsTr("%1 of pieces").arg(UpdatesInfo.bytes(page.dl.thisCopy || 0)) : "" },
                    { kind: "b", where: page.other.version ? qsTr("Second copy · %1").arg(page.other.version) : qsTr("Second copy"),
                      what: page.dl ? qsTr("%1 of pieces").arg(UpdatesInfo.bytes(page.dl.secondCopy || 0)) : "" },
                    { kind: "d", where: qsTr("Downloaded"),
                      what: page.comparing && page.toGet >= 0 ? qsTr("About %1 to come").arg(UpdatesInfo.bytes(page.toGet))
                          : page.dl && page.toGet >= 0 ? qsTr("%1 of %2 so far").arg(UpdatesInfo.bytes(page.dl.fetched || 0)).arg(UpdatesInfo.bytes(page.toGet))
                                                       : page.dl ? qsTr("%1 so far").arg(UpdatesInfo.bytes(page.dl.fetched || 0)) : "" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    width: sourceRow.tileW
                    height: 56
                    radius: page.c.radius
                    color: page.tileColor
                    border.width: 1; border.color: page.c.cardBorder
                    PieceSwatch { x: 12; anchors.verticalCenter: parent.verticalCenter; kind: modelData.kind }
                    Column {
                        x: 34
                        width: parent.width - x - 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.where; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.what; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 } }
                    }
                }
            }
        }
        PieceStrip {
            width: parent.width
            map: page.dl && page.dl.map ? page.dl.map : ""
            visible: map.length > 0
        }
        Row {
            visible: page.dl && !!page.dl.map
            spacing: 16
            Repeater {
                model: [{ k: "a", t: qsTr("This copy") }, { k: "b", t: qsTr("Second copy") }, { k: "d", t: qsTr("Downloaded") }, { k: "n", t: qsTr("Still to come") }]
                delegate: Row {
                    required property var modelData
                    spacing: 6
                    PieceSwatch { anchors.verticalCenter: parent.verticalCenter; kind: modelData.k }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.t; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: page.other.version ? qsTr("When every piece checks out, %1 goes into the second copy, in place of %2. This copy is only read, never changed.").arg(page.fx(page.incoming)).arg(page.other.version)
                                     : qsTr("When every piece checks out, %1 goes into the second copy. This copy is only read, never changed.").arg(page.fx(page.incoming))
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
        }
    }

    // ================= smaller updates: the whole update instead =================
    Card {
        visible: page.view === "downloading" && page.wholeNow
        width: parent.width
        padding: 16
        spacing: 12
        CardTitle { title: qsTr("What happened"); sub: qsTr("Zirah tried the pieces first") }
        Row {
            id: whyRow
            width: parent.width
            spacing: 10
            readonly property real tileW: (width - 2 * spacing) / 3
            readonly property real tileH: Math.max(why1.need, why2.need, why3.need)
            NextCard {
                id: why1
                width: whyRow.tileW; height: whyRow.tileH
                kind: "ok"; glyph: page.checkD
                title: qsTr("Pieces compared")
                sub: qsTr("Most of the update was already on this computer.")
            }
            NextCard {
                id: why2
                width: whyRow.tileW; height: whyRow.tileH
                kind: "bad"; glyph: "M6 6l12 12 M18 6L6 18"
                title: page.dl && page.dl.reason === "noRanges" ? qsTr("No pieces from the server") : qsTr("A piece didn’t match")
                sub: page.dl && page.dl.reason === "noRanges" ? qsTr("It sends only whole files.") : qsTr("It arrived damaged, twice.")
            }
            NextCard {
                id: why3
                width: whyRow.tileW; height: whyRow.tileH
                kind: "info"; glyph: "M12 4v11 M7 10l5 5 5-5 M5 20h14"
                title: qsTr("The whole update instead")
                sub: qsTr("%1, checked against Zirah’s signed list.").arg(UpdatesInfo.bytes(page.wholeSize))
            }
        }
    }

    HowUpdates { visible: page.view !== "history" && page.view !== "loading" && page.view !== "none"; width: parent.width }
    SettingsRow { visible: page.view === "uptodate"; width: parent.width }

    // ================= the two copies of Zirah =================
    Card {
        visible: page.view !== "history" && page.view !== "loading"
        width: parent.width
        padding: 16
        spacing: 10
        CardTitle { title: qsTr("Two copies of Zirah"); sub: qsTr("An update never touches the copy you’re using.") }
        Item {
            width: parent.width
            height: Math.max(88, slotA.height, slotB.height)
            SlotTile {
                id: slotA
                anchors.verticalCenter: parent.verticalCenter
                width: (parent.width - handover.width) / 2
                info: page.mineInfo
            }
            Handover {
                id: handover
                x: slotA.width
                anchors.verticalCenter: parent.verticalCenter
                upper: page.arrowWords[0]
                lower: page.arrowWords[1]
            }
            SlotTile {
                id: slotB
                x: slotA.width + handover.width
                anchors.verticalCenter: parent.verticalCenter
                width: slotA.width
                info: page.otherInfo
            }
        }
    }

    // ================= downloading: what's new, and the switches =================
    SettingsRow { visible: page.view === "downloading"; width: parent.width }

    // ================= ready: how Zirah tells you =================
    Card {
        visible: page.view === "ready"
        width: parent.width
        padding: 16
        spacing: 12
        CardTitle { title: qsTr("How Zirah tells you"); sub: qsTr("No countdown, and nothing restarts by itself.") }
        Row {
            id: tells
            width: parent.width
            spacing: 14
            readonly property real unit: (width - 2 * spacing) / 2.9
            readonly property color pop: page.mono ? page.c.bg : page.dark ? "#2C2C30" : page.t.style === "unix" || page.t.style === "gray" ? page.t.popSolid : "#FFFFFF"
            readonly property color popLine: page.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.14) : page.t.style === "unix" || page.t.style === "gray" ? page.t.popBorder : Qt.rgba(0.06, 0.09, 0.16, 0.1)
            readonly property color dot: page.mono ? page.c.text : "#F59E0B"
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("A dot on the power button and Restart to update in its menu; one notification; a security fix asks again after 3 days.")
            // 1 · the power button
            Column {
                width: tells.unit * 0.8
                spacing: 8
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("1 · A dot on the power button"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                Rectangle {
                    id: miniBar
                    width: parent.width; height: 30
                    radius: page.c.square ? 0 : 6
                    readonly property color ink: page.mono ? page.c.text : page.dark ? "#FFFFFF" : page.t.barText
                    color: page.mono ? page.c.bg : page.dark ? "#26262A" : page.t.barSolid
                    border.width: 1
                    border.color: page.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.15) : page.t.style === "unix" || page.t.style === "gray" ? "#888888" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
                    Row {
                        anchors.right: parent.right; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Text { anchors.verticalCenter: parent.verticalCenter; text: new Date(page.now).toLocaleTimeString(Qt.locale(), "HH:mm"); color: miniBar.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Item {
                            width: 24; height: 22
                            anchors.verticalCenter: parent.verticalCenter
                            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.4; color: miniBar.ink; path: page.powerD }
                            Rectangle {
                                x: parent.width - 10; y: 1
                                width: 8; height: 8
                                radius: page.c.square ? 0 : 4
                                color: tells.dot
                                border.width: 1.5
                                border.color: page.mono ? page.c.bg : miniBar.color
                            }
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: miniMenu.height - 4
                    Rectangle {
                        id: miniMenu
                        y: -4
                        anchors.right: parent.right
                        width: Math.min(176, parent.width)
                        height: miniCol.implicitHeight + 10
                        radius: page.c.square ? 0 : 8
                        color: tells.pop
                        border.width: 1; border.color: tells.popLine
                        Column {
                            id: miniCol
                            x: 5; y: 5
                            width: parent.width - 10
                            spacing: 1
                            Repeater {
                                model: [{ label: qsTr("Lock"), on: false }, { label: qsTr("Restart to update"), on: true },
                                        { label: qsTr("Restart"), on: false }, { label: qsTr("Shut down"), on: false }]
                                delegate: Rectangle {
                                    required property var modelData
                                    width: parent.width; height: 22
                                    radius: page.c.square ? 0 : 4
                                    color: modelData.on ? (page.mono ? page.c.text : page.toneSoft("info")) : "transparent"
                                    Text {
                                        id: miniLabel
                                        x: 8; anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.label
                                        color: modelData.on ? (page.mono ? page.c.bg : page.c.text) : page.c.muted
                                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: modelData.on ? Font.DemiBold : Font.Normal
                                    }
                                    Rectangle {
                                        visible: modelData.on
                                        x: miniLabel.x + miniLabel.implicitWidth + 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 7; height: 7
                                        radius: page.c.square ? 0 : 3.5
                                        color: page.mono ? page.c.bg : tells.dot
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // 2 · one notification
            Column {
                width: tells.unit
                spacing: 8
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("2 · One notification"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                Rectangle {
                    width: parent.width
                    height: Math.max(26, noteText.implicitHeight) + 20
                    radius: page.c.square ? 0 : 8
                    color: tells.pop
                    border.width: 1; border.color: tells.popLine
                    FxIcon { id: notePicture; x: 12; y: 10; size: 26; iconId: "updates" }
                    PathIcon { visible: !notePicture.available; x: 12; y: 10; size: 26; lineWidth: 2; color: page.hue.ink; path: page.againD }
                    Column {
                        id: noteText
                        x: 48; y: 10
                        width: parent.width - x - 12
                        spacing: 2
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Zirah %1 is ready").arg(page.ready); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Restart when it suits you."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            // 3 · a security fix, after three days
            Column {
                width: tells.unit * 1.1
                spacing: 8
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("3 · A security fix, after 3 days"); color: page.toneInk("warn"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                Rectangle {
                    width: parent.width
                    height: Math.max(26, warnText.implicitHeight) + 20
                    radius: page.c.square ? 0 : 8
                    color: page.mono ? page.c.bg : page.dark ? Paint.alpha("#FBBF24", 0.12) : "#FFFBEB"
                    border.width: page.mono ? 2 : 1
                    border.color: page.toneLine("warn")
                    IconBox { x: 12; y: 10; px: 26; glyph: page.shieldD + " M12 8v5 M12 16h.01"; ink: page.toneInk("warn"); tint: page.toneSoft("warn") }
                    Column {
                        id: warnText
                        x: 48; y: 10
                        width: parent.width - x - 12
                        spacing: 6
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("A security fix has waited 3 days. Restart today?"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; lineHeight: 1.1 }
                        Row {
                            spacing: 6
                            Rectangle {
                                width: rnText.implicitWidth + 20; height: 22
                                radius: Math.min(page.t.pRadius, 11)
                                color: page.mono ? page.c.text : "#D97706"
                                Text { id: rnText; anchors.centerIn: parent; text: qsTr("Restart now"); color: page.mono ? page.c.bg : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                            Rectangle {
                                width: tnText.implicitWidth + 20; height: 22
                                radius: Math.min(page.t.pRadius, 11)
                                color: page.c.sBg
                                border.width: 1; border.color: page.c.sBorder
                                Text { id: tnText; anchors.centerIn: parent; text: qsTr("Tonight"); color: page.c.sText; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }
            }
        }
    }

    // ================= went back: what happens next =================
    Row {
        visible: page.view === "wentback"
        width: parent.width
        spacing: 12
        NextCard {
            id: fixedCard
            width: (parent.width - parent.spacing) / 2
            height: Math.max(fixedCard.need, anywayCard.need)
            title: qsTr("A fixed version")
            sub: qsTr("Zirah looks every night and offers it like any other update, downloaded quietly.")
            glyph: page.againD
            kind: "info"
        }
        NextCard {
            id: anywayCard
            width: (parent.width - parent.spacing) / 2
            height: Math.max(fixedCard.need, anywayCard.need)
            title: qsTr("Want %1 anyway?").arg(page.wentBack)
            sub: qsTr("Try %1 again starts it once more. If it fails again, this computer comes back to %2 by itself.").arg(page.wentBack).arg(page.current)
            glyph: page.undoD
            kind: "warn"
        }
    }

    // ================= updated: what's new, in full =================
    Card {
        id: updNews
        visible: page.view === "updated" && page.notes.length > 0
        width: parent.width
        padding: 16
        spacing: 10
        Text {
            text: qsTr("What’s new in %1").arg(page.current)
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Grid {
            width: parent.width
            columns: 2
            columnSpacing: 14
            rowSpacing: 10
            Repeater {
                model: page.notes
                delegate: NewsItem { required property var modelData; width: (updNews.width - 32 - 14) / 2; note: modelData }
            }
        }
    }

    // ================= firmware from the makers (fwupd and the LVFS: FirmwareCard.qml) =================
    Loader {
        id: firmwareCard
        active: page.view !== "history" && page.view !== "loading"
        visible: active && status === Loader.Ready
        width: parent.width
        source: "FirmwareCard.qml"
        onLoaded: item.host = Qt.binding(() => page.host)
    }

    // ================= recovery, in a row =================
    Rectangle {
        id: recoveryRow
        visible: page.view !== "history" && page.view !== "loading"
        width: parent.width
        height: Math.max(recRowItems.height, recLabel.implicitHeight) + 24
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        SmallCaps { id: recLabel; x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("RECOVERY") }
        // Four in a row when there's room, else two rows of two
        Grid {
            id: recRowItems
            x: recLabel.x + recLabel.implicitWidth + 18
            width: parent.width - x - 16
            anchors.verticalCenter: parent.verticalCenter
            columns: width > 860 ? page.recoveryItems.length : 2
            columnSpacing: 14
            rowSpacing: 12
            Repeater {
                model: page.recoveryItems
                delegate: Item {
                    id: rr
                    required property var modelData
                    readonly property color tone: modelData.tone === "link" ? page.link : modelData.tone === "bad" ? page.toneInk("bad") : page.c.text
                    width: (recRowItems.width - (recRowItems.columns - 1) * recRowItems.columnSpacing) / recRowItems.columns
                    height: Math.max(30, rrText.implicitHeight)
                    opacity: modelData.on || modelData.id === "key" ? 1 : 0.6
                    Accessible.role: page.recoveryActs(modelData) ? Accessible.Button : Accessible.StaticText
                    Accessible.name: modelData.name + ". " + modelData.sub
                    Accessible.onPressAction: if (rr.modelData.on) page.recoveryAct(rr.modelData.id)
                    IconBox {
                        anchors.verticalCenter: parent.verticalCenter
                        px: 30
                        glyph: rr.modelData.d
                        ink: rr.tone
                        tint: rr.modelData.tone === "link" ? page.toneSoft("info") : rr.modelData.tone === "bad" ? page.toneSoft("bad") : page.toneSoft("none")
                    }
                    Column {
                        id: rrText
                        x: 40
                        width: parent.width - x
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: rr.modelData.name
                            color: rr.tone
                            font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            font.underline: page.recoveryActs(rr.modelData) && (page.mono || rrMouse.containsMouse)
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: rr.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    MouseArea {
                        id: rrMouse
                        anchors.fill: parent
                        visible: page.recoveryActs(rr.modelData)
                        enabled: rr.modelData.on
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.recoveryAct(rr.modelData.id)
                    }
                }
            }
        }
    }

    // ================= recent versions =================
    Rectangle {
        visible: (page.view === "uptodate" || page.view === "updated" || page.view === "wentback" || page.view === "ready" || page.view === "downloading") && page.hist.length > 0
        width: parent.width
        height: Math.max(recentItems.height, 20) + 24
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        SmallCaps { id: recentLabel; x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("RECENT") }
        Row {
            id: recentItems
            x: recentLabel.x + recentLabel.implicitWidth + 16
            width: allHistory.x - x - 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            readonly property var items: page.hist.slice(0, 3)
            Repeater {
                model: recentItems.items
                delegate: Item {
                    id: rv
                    required property var modelData
                    readonly property string dotKind: modelData.event === "went-back" ? "warn" : modelData.version === page.current ? "ok" : "none"
                    width: (recentItems.width - 2 * recentItems.spacing) / 3
                    height: rvText.implicitHeight
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10; height: 10
                        radius: page.c.square ? 0 : 5
                        color: rv.dotKind === "none" ? page.dimDot : page.toneFill(rv.dotKind)
                        border.width: page.mono && rv.dotKind === "none" ? 1.5 : 0
                        border.color: page.c.text
                    }
                    Column {
                        id: rvText
                        x: 19
                        width: parent.width - x
                        spacing: 1
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            textFormat: Text.StyledText
                            text: "<b>" + page.fx(rv.modelData.version || "") + "</b>"
                                  + (rv.modelData.time > 0 ? " <font color=\"" + page.c.muted + "\">· " + page.shortDate(rv.modelData.time) + "</font>" : "")
                            color: page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: page.eventShort(rv.modelData.event)
                            color: rv.dotKind === "warn" ? page.toneInk("warn") : page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }
        LinkText {
            id: allHistory
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("All history…")
            onClicked: page.openHistory(true)
        }
    }

    // ================= all history =================
    LinkText {
        visible: page.view === "history"
        text: qsTr("‹ Updates")
        onClicked: page.openHistory(false)
    }
    Grid {
        id: historyView
        visible: page.view === "history"
        width: parent.width
        readonly property bool wide: width >= 620
        columns: wide ? 2 : 1
        columnSpacing: 12
        rowSpacing: 12
        readonly property real leftWidth: wide ? (width - columnSpacing) * 1.35 / 2.35 : width
        readonly property real rightWidth: wide ? width - columnSpacing - leftWidth : width
        Card {
            id: historyCard
            width: historyView.leftWidth
            padding: 16
            spacing: 12
            CardTitle { title: qsTr("History"); sub: qsTr("Every version this computer has run") }
            Text {
                visible: page.hist.length === 0
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Nothing yet: versions show here as they come.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Column {
                width: parent.width
                Repeater {
                    model: page.hist
                    delegate: Item {
                        id: hr
                        required property var modelData
                        required property int index
                        readonly property var info: page.histInfo(modelData)
                        width: parent.width
                        height: hrText.implicitHeight + 14
                        Accessible.role: Accessible.ListItem
                        Accessible.name: [info.name, info.date, info.pill, info.what].join(". ")
                        Rectangle {
                            x: 1; y: 3
                            width: 12; height: 12
                            radius: page.c.square ? 0 : 6
                            color: hr.info.kind === "none" ? page.dimDot : page.toneFill(hr.info.kind)
                            border.width: page.mono && hr.info.kind === "none" ? 1.5 : 0
                            border.color: page.c.text
                        }
                        Rectangle {
                            visible: hr.index < page.hist.length - 1
                            x: 6; y: 18
                            width: 2; height: parent.height - 18
                            color: page.faintLine
                        }
                        Column {
                            id: hrText
                            x: 26
                            width: parent.width - x
                            spacing: 3
                            Item {
                                width: parent.width
                                height: Math.max(20, hrName.implicitHeight)
                                Text {
                                    id: hrName
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: hr.info.name
                                    color: page.c.text
                                    font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                }
                                Text {
                                    x: hrName.implicitWidth + 8
                                    width: Math.max(0, hrPill.x - x - 8)
                                    anchors.baseline: hrName.baseline
                                    elide: Text.ElideRight
                                    text: hr.info.date
                                    color: page.c.muted
                                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                                Pill { id: hrPill; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: hr.info.pill; kind: hr.info.pillKind }
                            }
                            Text {
                                visible: text !== ""
                                width: parent.width; wrapMode: Text.Wrap
                                text: hr.info.what
                                color: page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(12)
                                lineHeight: 1.1
                            }
                        }
                    }
                }
            }
        }
        Column {
            width: historyView.rightWidth
            spacing: 12
            Card {
                width: parent.width
                padding: 16
                spacing: 10
                Text {
                    text: qsTr("On this computer now")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                SlotTile { width: parent.width; compact: true; info: page.mineInfo }
                SlotTile { width: parent.width; compact: true; info: page.otherInfo }
            }
            Card {
                width: parent.width
                padding: 16
                spacing: 4
                SmallCaps { text: qsTr("RECOVERY"); bottomPadding: 4 }
                Repeater {
                    model: page.recoveryItems
                    delegate: Item {
                        id: rc
                        required property var modelData
                        readonly property color tone: modelData.tone === "link" ? page.link : modelData.tone === "bad" ? page.toneInk("bad") : page.c.text
                        width: parent.width
                        height: Math.max(32, rcText.implicitHeight) + 12
                        opacity: modelData.on || modelData.id === "key" ? 1 : 0.6
                        Accessible.role: page.recoveryActs(modelData) ? Accessible.Button : Accessible.StaticText
                        Accessible.name: modelData.name + ". " + modelData.sub
                        Accessible.onPressAction: if (rc.modelData.on) page.recoveryAct(rc.modelData.id)
                        IconBox {
                            anchors.verticalCenter: parent.verticalCenter
                            glyph: rc.modelData.d
                            ink: rc.tone
                            tint: rc.modelData.tone === "link" ? page.toneSoft("info") : rc.modelData.tone === "bad" ? page.toneSoft("bad") : page.toneSoft("none")
                        }
                        Column {
                            id: rcText
                            x: 43
                            width: parent.width - x
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: rc.modelData.name
                                color: rc.tone
                                font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                font.underline: page.recoveryActs(rc.modelData) && (page.mono || rcMouse.containsMouse)
                            }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: rc.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        MouseArea {
                            id: rcMouse
                            anchors.fill: parent
                            visible: page.recoveryActs(rc.modelData)
                            enabled: rc.modelData.on
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.recoveryAct(rc.modelData.id)
                        }
                    }
                }
            }
        }
    }

    // "Recovery key…": a new one (Security Center's disk tile opens the same)
    RecoveryKeyDialog { id: keyDialog; host: page.host }
    // "Save a report…" and "Reset this computer…"
    ReportDialog { id: reportDialog; host: page.host }
    ResetDialog { id: resetDialog; host: page.host }
}
