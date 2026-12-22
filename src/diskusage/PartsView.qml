import QtQuick
import Zirah.Ui
import Zirah.DiskUsage
import "parts.js" as PJ

// Disks' Parts tab for one disk: the disk drawn to scale, its parts in a
// list, and a card for the part you pick with what it holds and what you can
// do. A change shows the disk now and after, asks, then runs with its steps.
Item {
    id: pv
    property var disk: ({})
    property string sel: ""
    property string flow: ""                 // shrink | place | grow | smaller | setup | swap
    property var before: []                  // the disk as it was when a change started
    property var afterSegs: []
    property var changedKeys: []
    signal eraseAsked(var disk)
    signal restartAsked(var disk)
    signal commandAsked(string id)           // a button's command: Main.qml's run(id), which comes back to perform(id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var segs: disk.segments || []
    readonly property bool wide: width >= 760
    readonly property var job: Parts.job
    readonly property bool jobHere: job.kind !== undefined && job.disk === disk.path
    // (from disk itself: segs and jobHere may not have caught up yet when this runs).
    // Another disk: what was being planned on the last one closes.
    property string shownPath: ""
    onDiskChanged: {
        const here = Parts.job.kind !== undefined && Parts.job.disk === disk.path
        if ((disk.path || "") !== shownPath) {
            shownPath = disk.path || ""
            sel = defaultKey()
            if (!here) flow = ""
        } else if (!(disk.segments || []).some(s => s.key === sel)) {
            sel = defaultKey()
            if (!here) flow = ""
        }
    }

    function defaultKey() {
        const list = disk.segments || []
        const f = list.find(s => s.role === "files" && s.running)
        if (f) return f.key
        const open = list.find(s => !s.locked && s.kind === "part")
        return open ? open.key : (list.length ? list[0].key : "")
    }
    readonly property var seg: segs.find(s => s.key === sel) || ({})
    readonly property var filesSeg: segs.find(s => s.role === "files" && s.running) || null
    // Zirah's own swap part (0.9.6), the empty space right before it, and the most it may be (whole GB)
    readonly property var swapSeg: segs.find(s => s.role === "zirah-swap") || null
    readonly property var swapGap: {
        const i = segs.findIndex(s => s.role === "zirah-swap")
        return i > 0 && segs[i - 1].kind === "gap" ? segs[i - 1] : null
    }
    readonly property int swapMostGB: swapSeg ? Math.floor((swapSeg.size + (swapGap ? swapGap.size : 0)) / 1e9) : 0
    readonly property var winInfo: disk.windows || ({})
    readonly property var stickDisk: Parts.disks.find(d => d.stick) || null
    function size(b) { return Parts.size(b) }
    // A health tone's colours, as the Space tab draws them
    function toneInk(k) { return c.mono ? c.text : k === "ok" ? c.ok : k === "warn" ? (t.dark ? "#FBBF24" : "#B45309") : k === "bad" ? c.bad : c.muted }
    function toneSoft(k) {
        if (c.mono) return "transparent"
        const base = Qt.color(k === "ok" ? c.ok : k === "warn" ? "#F59E0B" : k === "bad" ? c.bad : c.muted)
        return Qt.rgba(base.r, base.g, base.b, k === "none" || !k ? 0.1 : 0.14)
    }
    // Where a part a change just made is open (the helper names its device)
    function mountOf(dev) {
        for (const d of Parts.disks) for (const s of d.segments) if (s.path === dev && s.mounts.length) return s.mounts[0]
        return dev && (dev.startsWith("/media/") || dev.startsWith("/run/media/")) ? dev : ""
    }
    function gb(b) { return Math.round(b / 1e9) }
    function total(list) { return list.reduce((a, s) => a + s.size, 0) }

    // ---- what each change would make of the disk ----
    property real keepGB: 0                  // Windows keeps
    property string placeName: qsTr("More space")
    property string placeKind: "zirah"
    property int setupCount: 1
    property real splitGB: 0
    property string setupKind: "zirah"
    property string name1: qsTr("Archive")
    property string name2: qsTr("Media")
    property int swapGB: 0

    function start(f) {
        flow = f
        if (f === "shrink") keepGB = Math.ceil(Math.max(winInfo.minKeep, winInfo.used + 10e9) / 1e9)
        if (f === "shrink") keepGB = Math.min(keepGB, Math.floor((winInfo.size - 1e9) / 1e9))
        if (f === "place") { placeName = qsTr("More space"); placeKind = "zirah" }
        if (f === "swap") swapGB = Math.min(swapMostGB, Math.round(swapSeg.size / 1e9))
        if (f === "setup") { setupCount = 1; setupKind = "zirah"; name1 = disk.removable ? (disk.model || qsTr("USB drive")).slice(0, 15) : qsTr("Archive"); name2 = qsTr("Media"); splitGB = Math.round(disk.size / 2e9) }
    }
    readonly property var preview: {
        if (flow === "shrink") {
            const a = PJ.windowsSmaller(segs, keepGB * 1e9, qsTr("Empty"))
            const i = a.findIndex(s => s.role === "windows")
            return { after: a, chg: [a[i].key, (a[i + 1] || {}).key], nowS: qsTr("Windows %1").arg(size(winInfo.size)),
                     aftS: qsTr("Windows %1 · %2 empty").arg(size(keepGB * 1e9)).arg(size(winInfo.size - keepGB * 1e9)),
                     rows: [[qsTr("Windows (C:)"), size(winInfo.size) + " → " + size(keepGB * 1e9)], [qsTr("Empty space, new"), size(winInfo.size - keepGB * 1e9)],
                            [filesSeg ? qsTr("Your files") : qsTr("Everything else"), qsTr("No change")]] }
        }
        if (flow === "place" && seg.kind === "gap") {
            return { after: PJ.withPlace(segs, seg.key, seg.size, placeName.trim() || "…", placeKind), chg: ["new"],
                     nowS: qsTr("%1 empty").arg(size(seg.size)), aftS: "“" + placeName.trim() + "”, " + size(seg.size),
                     rows: [[placeName.trim(), size(seg.size) + " · " + (placeKind === "zirah" ? qsTr("encrypted") : "exFAT")], [qsTr("Everything else"), qsTr("No change")]] }
        }
        if (flow === "grow" && filesSeg) {
            const a = PJ.filesGrown(segs)
            const f = a.find(s => s.role === "files" && s.running)
            const rows = [[qsTr("Your files"), size(filesSeg.size) + " → " + size(f.size)], [qsTr("Empty after it"), qsTr("None")]]
            if (disk.misplaced) rows.push([qsTr("The disk’s spare table"), qsTr("Moved to the end")])
            return { after: a, chg: [f.key], nowS: qsTr("Your files %1").arg(size(filesSeg.size)), aftS: qsTr("Your files %1").arg(size(f.size)), rows: rows }
        }
        if (flow === "smaller" && filesSeg) {
            const ex = Math.min(filesSeg.size - 10e9, Math.ceil(Math.max(filesSeg.used * 1.25, filesSeg.used + 20e9) / 10e9) * 10e9)
            if (ex <= filesSeg.used) return null
            return { after: PJ.filesSmaller(segs, ex), chg: [filesSeg.key, "gap:freed"], nowS: qsTr("Your files %1").arg(size(filesSeg.size)),
                     aftS: qsTr("For example, %1").arg(size(ex)), rows: [[qsTr("Your files"), size(filesSeg.size) + " → " + size(ex)], [qsTr("Empty after it"), size(filesSeg.size - ex)]] }
        }
        if (flow === "swap" && swapSeg) {
            const a = PJ.swapResized(segs, swapGB * 1e9, qsTr("Empty"))
            const now = swapSeg.size, then = swapGB * 1e9
            const rows = [[qsTr("Swap"), size(now) + " → " + (then > 0 ? size(then) : qsTr("None"))]]
            if (then < now) rows.push([qsTr("Empty before it"), filesSeg && (!swapGap || swapGap.afterFiles) ? qsTr("%1, for Your files to grow into").arg(size(now - then + (swapGap ? swapGap.size : 0)))
                                                                                                    : size(now - then + (swapGap ? swapGap.size : 0))])
            return { after: a, chg: [swapSeg.key, swapGap ? swapGap.key : "gap:swap"], nowS: qsTr("Swap %1").arg(size(now)),
                     aftS: then > 0 ? qsTr("Swap %1").arg(size(then)) : qsTr("No swap part"), rows: rows }
        }
        if (flow === "setup") {
            const T = total(segs), names = setupCount === 2 ? [name1.trim() || "…", name2.trim() || "…"] : [name1.trim() || "…"]
            const a = PJ.setUp(T, names, splitGB * 1e9, setupKind)
            return { after: a, chg: a.map(s => s.key), nowS: qsTr("Empty"), aftS: a.map(s => s.name + " " + size(s.size)).join(" · "),
                     rows: a.map(s => [s.name, size(s.size) + " · " + (setupKind === "zirah" ? qsTr("encrypted") : setupKind === "password" ? qsTr("password") : "exFAT")]) }
        }
        return null
    }
    // A change starts: the before and after are kept to show while it runs
    // Erasing starts in EraseDialog: the whole disk becomes one place
    function eraseStarted(kind, name) {
        before = segs
        afterSegs = [{ key: "new", kind: "part", role: "place", cls: kind === "shared" ? "plain" : "new", name: name,
                       size: disk.size, used: -1, locked: false }]
        changedKeys = ["new"]
    }
    function run(fn) {
        before = segs
        afterSegs = preview ? preview.after : segs
        changedKeys = preview ? preview.chg : []
        fn()
    }
    readonly property bool working: jobHere && job.running
    readonly property bool showBA: working || (flow !== "" && preview !== null && !jobHere)

    // ---- the window's Disk menu: what the card beside the parts offers now ----
    // The card that shows: a change running or done, one being planned, or the picked part's
    readonly property string card: jobHere ? "job" : flow !== "" ? flow
                                 : disk.empty ? "empty" : seg.locked ? "locked" : seg.kind === "gap" ? "gap"
                                 : seg.role === "windows" ? "windows" : seg.role === "files" ? "files" : "part"
    function commandEntries(shown) {
        const busy = Parts.job.running
        const done = jobHere && !job.running && !!job.done
        const result = done ? mountOf((job.result || {}).path || "") : ""
        // Why a part's command can't be used now: first the tab, the disk and a change
        const gate = !shown ? qsTr("Switch to Parts first")
                   : !disk.path ? (Parts.lookError !== "" ? qsTr("Couldn’t look at the disks") : qsTr("Looking at the disks…"))
                   : busy ? qsTr("A change is running")
                   : jobHere ? qsTr("Close the finished change first")
                   : flow !== "" ? qsTr("Finish or cancel the change first") : ""
        const one = (id, label, ok, reason, words) => ({ id: id, menu: "disk", label: label, enabled: shown && !!disk.path && ok,
                                                        reason: gate !== "" ? gate : reason, words: words })
        const mounts = seg.mounts || []
        return [
            one("shrinkWindows", qsTr("Make Windows Smaller…"), card === "windows" && winInfo.canShrink === true && !busy,
                card === "windows" ? (winInfo.whyNot || qsTr("Not now")) : qsTr("Pick Windows’ part first"), qsTr("shrink resize partition")),
            one("growFiles", qsTr("Grow Your Files…"),
                ((card === "files" && disk.roomAfterFiles >= 1e9) || (card === "gap" && seg.afterFiles === true)) && !busy,
                card === "files" ? qsTr("No empty space right after it") : qsTr("Pick Your files first"), qsTr("extend resize enlarge partition")),
            one("makeSmaller", qsTr("Make Your Files Smaller…"), card === "files" && disk.rootFs !== "xfs",
                card === "files" ? qsTr("XFS can’t be made smaller") : qsTr("Pick Your files first"), qsTr("shrink resize partition")),
            one("makePlace", qsTr("Make a Place for Files…"),
                (card === "gap" && !disk.removable && !disk.stick && seg.size >= 1e9 && !busy) || (done && job.kind === "shrink-windows"),
                card !== "gap" ? qsTr("Pick empty space first") : disk.removable || disk.stick ? qsTr("Erase the drive to use all of it") : qsTr("Too small: under 1 GB"),
                qsTr("new partition create format")),
            one("setUpDisk", qsTr("Set Up This Disk…"), card === "empty" && !busy, qsTr("Only for an empty disk"), qsTr("format partition new")),
            { separator: true, menu: "disk" },
            one("openPart", qsTr("Open in Files"),
                card === "windows" || card === "files" || (card === "part" && mounts.length > 0) || result !== "",
                card === "part" ? qsTr("It isn’t open now") : qsTr("Pick a part with files first"), qsTr("mount browse show")),
            { separator: true, menu: "disk" },
            // (the steps of Make Your Files Smaller)
            one("partsBackUp", qsTr("Back Up Now"), card === "smaller", qsTr("Choose Make Your Files Smaller first"), qsTr("backup copy save")),
            one("recoveryKey", qsTr("Recovery Key"), card === "smaller", qsTr("Choose Make Your Files Smaller first"), qsTr("encryption security center disk lock")),
            one("restartToStick", qsTr("Restart from the Stick…"), card === "smaller" && stickDisk !== null && !busy,
                card === "smaller" ? qsTr("Plug in the Zirah USB stick first") : qsTr("Choose Make Your Files Smaller first"), qsTr("usb boot reboot")),
            { separator: true, menu: "disk" },
            one("eraseDisk", disk.removable ? qsTr("Erase Drive…") : qsTr("Erase Disk…"), !disk.system && !disk.empty && card !== "job" && flow === "" && !busy,
                disk.system ? qsTr("Zirah runs from this disk") : qsTr("It’s empty: set it up instead"), qsTr("format wipe delete")) ]
    }
    // Runs one (Main.qml's run(id) sends it here): what the card's button does
    function perform(id) {
        switch (id) {
        case "shrinkWindows": start("shrink"); break
        case "growFiles": start("grow"); break
        case "makeSmaller": start("smaller"); break
        case "setUpDisk": start("setup"); break
        case "makePlace":
            if (card === "job") {
                // After Windows got smaller: its freed space
                const i = segs.findIndex(s => s.role === "windows")
                const g = segs[i + 1]
                Parts.clearJob()
                if (g && g.kind === "gap") { sel = g.key; start("place") } else flow = ""
            } else start("place")
            break
        case "openPart": {
            const m = seg.mounts || []
            if (card === "job") { const at = mountOf((job.result || {}).path || ""); if (at !== "") Disk.showInFiles(at) }
            else if (card === "windows") { if (m.length) Disk.showInFiles(m[0]); else Parts.openReadOnly(seg.path) }
            else if (card === "files") Disk.showInFiles(Disk.fullPath([]))
            else if (m.length) Disk.showInFiles(m[0])
            break
        }
        case "partsBackUp": Parts.backUpNow(); break
        case "recoveryKey": Parts.openSecurity(); break
        case "restartToStick": if (stickDisk) restartAsked(stickDisk); break
        case "eraseDisk": eraseAsked(disk); break
        }
    }

    // ---- small pieces ----
    component Heading: Text {
        color: pv.c.text
        font.family: pv.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        Accessible.role: Accessible.Heading
    }
    component Meta: Text {
        color: pv.c.muted
        font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }
    component Body: Text {
        color: pv.c.text
        font.family: pv.t.font; font.pixelSize: Theme.fs(13)
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }
    component Label: Text {
        color: pv.c.muted
        font.family: pv.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        topPadding: 4
    }
    component Tick: Item {
        id: tick
        property string text: ""
        property bool ok: true
        width: parent ? parent.width : 200
        height: Math.max(16, tickText.implicitHeight)
        PathIcon {
            y: 1
            size: 15; lineWidth: 2.4
            color: pv.c.mono ? pv.c.text : (tick.ok ? pv.c.ok : (pv.t.dark ? "#FBBF24" : "#B45309"))
            path: tick.ok ? "M5 12.5l4.5 4.5L19 7.5" : "M12 4l9 16H3z M12 10v4 M12 17h.01"
        }
        Text {
            id: tickText
            x: 23; width: parent.width - 23
            text: tick.text; wrapMode: Text.Wrap
            color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    component Note: Rectangle {
        id: note
        property string text: ""
        property bool warn: false
        width: parent ? parent.width : 200
        height: noteText.implicitHeight + 18
        radius: pv.c.square ? 0 : 8
        color: pv.c.mono ? "transparent" : warn ? Qt.rgba(0.96, 0.62, 0.04, 0.14) : Qt.rgba(Qt.color(pv.c.text).r, Qt.color(pv.c.text).g, Qt.color(pv.c.text).b, 0.06)
        border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
        PathIcon {
            x: 10; y: 10
            size: 15; lineWidth: 2
            color: pv.c.mono ? pv.c.text : warn ? (pv.t.dark ? "#FBBF24" : "#B45309") : pv.c.muted
            path: note.warn ? "M12 4l9 16H3z M12 10v4 M12 17h.01" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 8h.01"
        }
        Text {
            id: noteText
            x: 33; y: 9; width: parent.width - 43
            text: note.text; wrapMode: Text.Wrap
            color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
            lineHeight: 1.1
        }
    }
    component Choice: Rectangle {
        id: ch
        property string title: ""
        property string note: ""
        property bool on: false
        signal chosen()
        height: chCol.implicitHeight + 18
        radius: pv.c.square ? 0 : 8
        readonly property color acc: pv.c.mono ? pv.c.text : pv.t.accent
        color: on && !pv.c.mono ? Qt.rgba(acc.r, acc.g, acc.b, 0.12) : (chMouse.containsMouse ? pv.c.hover : "transparent")
        border.width: on ? 2 : 1
        border.color: on ? acc : pv.c.divider
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: title
        Accessible.checked: on
        Keys.onSpacePressed: chosen()
        Keys.onReturnPressed: chosen()
        Column {
            id: chCol
            x: 12; y: 9; width: parent.width - 24
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: ch.title; color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: ch.note; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12) }
        }
        MouseArea { id: chMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ch.chosen() }
    }
    // An action: its button, and a word under it on why or how
    component Act: Column {
        id: act
        property string command: ""          // its id in the window's list (the Disk menu)
        property string text: ""
        property string hint: ""
        property bool enabled: true
        property bool primary: false
        property bool danger: false
        signal clicked()
        spacing: 3
        PushButton { text: act.text; enabled: act.enabled; primary: act.primary; danger: act.danger; onClicked: act.clicked() }
        Text {
            visible: act.hint !== ""
            width: Math.max(implicitWidth, 1)
            text: act.hint; color: pv.c.muted
            font.family: pv.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    component UsedBar: Rectangle {
        id: ub
        property real frac: 0
        property color fill: pv.t.accent
        width: parent ? parent.width : 100; height: 6
        radius: pv.c.square ? 0 : 3
        color: pv.c.segBg
        border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
        Rectangle { width: Math.max(parent.height, parent.width * Math.min(1, ub.frac)); height: parent.height; radius: parent.radius; color: pv.c.mono ? pv.c.text : ub.fill }
    }
    component CardBox: Rectangle {
        default property alias content: inner.data
        width: parent ? parent.width : 300
        height: inner.implicitHeight + 32
        radius: pv.c.square ? 0 : 10
        color: pv.c.mono ? pv.c.bg : (pv.c.card || pv.c.bg)
        border.width: 1; border.color: pv.c.mono ? pv.c.text : pv.c.divider
        Column { id: inner; x: 16; y: 16; width: parent.width - 32; spacing: 10 }
    }

    // ---- the page ----
    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentHeight: page.height + 48
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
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
            spacing: 16

            // The disk: its name, what it is, its health
            Column {
                width: parent.width - 190
                spacing: 4
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: (pv.disk.title || "") + (pv.disk.sizeText ? " · " + pv.disk.sizeText : "")
                    color: pv.c.text
                    font.family: pv.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    Text {
                        text: pv.disk.line || ""
                        color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(13)
                        height: 20; verticalAlignment: Text.AlignVCenter
                    }
                    Rectangle {
                        visible: (pv.disk.health || "") !== ""
                        width: hp.implicitWidth + 14; height: 20
                        radius: pv.c.square ? 0 : 10
                        color: pv.c.mono ? "transparent" : pv.toneSoft(pv.disk.healthTone)
                        border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
                        Text { id: hp; anchors.centerIn: parent; text: pv.disk.health || ""; color: pv.toneInk(pv.disk.healthTone); font.family: pv.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
            }

            // The disk, to scale
            Column {
                width: parent.width
                spacing: 8
                Ruler {
                    width: parent.width
                    segments: pv.working ? pv.afterSegs : pv.segs
                    selKey: pv.working ? "" : pv.sel
                    changed: pv.working ? pv.changedKeys : (pv.flow !== "" && pv.preview ? pv.preview.chg.filter(k => pv.segs.some(s => s.key === k)) : [])
                    onPicked: (s) => { if (!pv.working) { pv.sel = s.key; if (!pv.jobHere) pv.flow = "" } }
                }
                // Only the kinds this disk has
                Flow {
                    width: parent.width
                    spacing: 16
                    Repeater {
                        model: {
                            // (what the big drawing shows: while a change runs, the disk as it will be)
                            const shown = pv.working ? pv.afterSegs : pv.segs
                            const have = new Set(shown.map(s => s.cls))
                            const zirah = shown.some(s => s.role === "zirah" || s.role === "zirah-boot")
                            const mine = shown.some(s => s.role === "files" && s.running)
                            const words = { files: mine || !zirah ? qsTr("Your files") : pv.disk.stick ? qsTr("The stick’s files") : qsTr("Another Zirah’s files"), win: qsTr("Windows"),
                                            sys: zirah ? qsTr("Zirah, locked") : qsTr("Start-up, locked"), wsys: qsTr("Windows’ own, locked"),
                                            new: qsTr("Place for files, encrypted"), plain: qsTr("Shared place (exFAT)"), swap: qsTr("Swap, encrypted"), other: qsTr("Other"),
                                            free: qsTr("Empty") }
                            return Object.keys(words).filter(k => have.has(k)).map(k => ({ cls: k, text: words[k] }))
                        }
                        delegate: Row {
                            required property var modelData
                            spacing: 6
                            readonly property var col: PJ.colors(modelData.cls, pv.t, pv.c)
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 12; height: 12; radius: pv.c.square ? 0 : 3
                                color: modelData.cls === "free" ? "transparent" : parent.col.bg
                                border.width: modelData.cls === "free" || pv.c.mono ? 1 : 0
                                border.color: pv.c.mono ? pv.c.text : pv.c.muted
                                Hatch { visible: modelData.cls === "swap"; anchors.fill: parent; dots: true; line: pv.c.mono ? pv.c.text : Qt.rgba(Qt.color(parent.parent.col.ink).r, Qt.color(parent.parent.col.ink).g, Qt.color(parent.parent.col.ink).b, 0.5) }
                            }
                            Text { text: modelData.text; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
            }

            // Left: the parts (or now and after); right: the card
            Grid {
                id: body
                width: parent.width
                columns: pv.wide ? 2 : 1
                columnSpacing: 18; rowSpacing: 16
                readonly property real leftW: pv.wide ? (width - 18) * 0.5 : width
                readonly property real rightW: pv.wide ? width - 18 - leftW : width

                Item {
                    width: body.leftW
                    height: pv.showBA ? ba.height : list.height
                    // ---- the parts, in a list ----
                    Rectangle {
                        id: list
                        visible: !pv.showBA
                        width: parent.width
                        height: listCol.height + 2
                        radius: pv.c.square ? 0 : 10
                        color: "transparent"
                        border.width: 1; border.color: pv.c.mono ? pv.c.text : pv.c.divider
                        Column {
                            id: listCol
                            x: 1; y: 1; width: parent.width - 2
                            Repeater {
                                model: pv.segs
                                delegate: Rectangle {
                                    id: row
                                    required property var modelData
                                    required property int index
                                    readonly property bool on: modelData.key === pv.sel
                                    readonly property var col: PJ.colors(modelData.cls, pv.t, pv.c)
                                    width: listCol.width; height: 50
                                    color: on ? (pv.c.mono ? pv.c.text : Qt.rgba(Qt.color(pv.t.accent).r, Qt.color(pv.t.accent).g, Qt.color(pv.t.accent).b, 0.12))
                                              : (rowMouse.containsMouse ? pv.c.hover : "transparent")
                                    topLeftRadius: index === 0 && !pv.c.square ? 9 : 0; topRightRadius: topLeftRadius
                                    bottomLeftRadius: index === pv.segs.length - 1 && !pv.c.square ? 9 : 0; bottomRightRadius: bottomLeftRadius
                                    readonly property color ink: on && pv.c.mono ? pv.c.bg : pv.c.text
                                    activeFocusOnTab: true
                                    Accessible.role: Accessible.ListItem
                                    Accessible.name: modelData.name + ", " + Parts.size(modelData.size)
                                    Accessible.selected: on
                                    Keys.onReturnPressed: { pv.sel = modelData.key; pv.flow = "" }
                                    Keys.onSpacePressed: { pv.sel = modelData.key; pv.flow = "" }
                                    Rectangle {
                                        x: 12; anchors.verticalCenter: parent.verticalCenter
                                        width: 14; height: 14; radius: pv.c.square ? 0 : 4
                                        color: row.modelData.kind === "gap" ? "transparent" : row.col.bg
                                        border.width: row.modelData.kind === "gap" || pv.c.mono ? 1 : 0
                                        border.color: pv.c.mono ? row.ink : pv.c.muted
                                        Hatch { visible: row.modelData.locked; anchors.fill: parent; line: Qt.rgba(1, 1, 1, 0.35) }
                                        Hatch { visible: row.modelData.cls === "swap"; anchors.fill: parent; dots: true; line: pv.c.mono ? row.ink : Qt.rgba(Qt.color(row.col.ink).r, Qt.color(row.col.ink).g, Qt.color(row.col.ink).b, 0.5) }
                                    }
                                    Column {
                                        x: 36; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 36 - 160
                                        spacing: 2
                                        Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.name; color: row.ink; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                        Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.detail || ""; color: row.ink; opacity: 0.72; font.family: pv.t.font; font.pixelSize: Theme.fs(11.5) }
                                    }
                                    Text {
                                        anchors.right: state.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                        text: Parts.size(row.modelData.size)
                                        color: row.ink; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                                    }
                                    // Locked, free, or how full
                                    Item {
                                        id: state
                                        anchors.right: parent.right; anchors.rightMargin: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 70; height: 20
                                        Rectangle {
                                            visible: row.modelData.locked || row.modelData.kind === "gap"
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            width: tagRow.implicitWidth + 12; height: 20
                                            radius: pv.c.square ? 0 : 10
                                            color: pv.c.mono ? "transparent" : row.modelData.locked ? Qt.rgba(Qt.color(pv.c.text).r, Qt.color(pv.c.text).g, Qt.color(pv.c.text).b, 0.08)
                                                                                                  : Qt.rgba(Qt.color(pv.c.ok).r, Qt.color(pv.c.ok).g, Qt.color(pv.c.ok).b, 0.14)
                                            border.width: pv.c.mono ? 1 : 0; border.color: row.ink
                                            Row {
                                                id: tagRow
                                                anchors.centerIn: parent
                                                spacing: 3
                                                PathIcon { visible: row.modelData.locked; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; color: row.ink; path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z" }
                                                Text {
                                                    text: row.modelData.locked ? qsTr("Locked") : qsTr("Free")
                                                    color: pv.c.mono ? row.ink : row.modelData.locked ? pv.c.muted : pv.c.ok
                                                    font.family: pv.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                                }
                                            }
                                        }
                                        Text {
                                            visible: !row.modelData.locked && row.modelData.kind !== "gap" && row.modelData.used >= 0 && row.modelData.size > 0
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                            text: qsTr("%1% used").arg(Math.round(100 * row.modelData.used / row.modelData.size))
                                            color: row.ink; opacity: 0.72; font.family: pv.t.font; font.pixelSize: Theme.fs(11.5)
                                        }
                                    }
                                    Rectangle { visible: row.index < pv.segs.length - 1; anchors.bottom: parent.bottom; x: 12; width: parent.width - 24; height: 1; color: pv.c.divider }
                                    MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { pv.sel = row.modelData.key; if (!pv.jobHere) pv.flow = "" } }
                                }
                            }
                        }
                    }
                    // ---- now and after ----
                    Column {
                        id: ba
                        visible: pv.showBA
                        width: parent.width
                        spacing: 10
                        readonly property var p: pv.working ? null : pv.preview
                        Row {
                            spacing: 8
                            Text { text: qsTr("Now"); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { text: ba.p ? ba.p.nowS : ""; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                        Ruler { width: parent.width; small: true; segments: pv.working ? pv.before : pv.segs }
                        Row {
                            spacing: 8
                            Text { text: qsTr("After"); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { text: ba.p ? ba.p.aftS : ""; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                        Ruler { width: parent.width; small: true; segments: pv.working ? pv.afterSegs : (ba.p ? ba.p.after : []); changed: pv.working ? pv.changedKeys : (ba.p ? ba.p.chg : []) }
                        Column {
                            width: parent.width
                            topPadding: 4
                            Repeater {
                                model: ba.p ? ba.p.rows : []
                                delegate: Item {
                                    required property var modelData
                                    width: parent.width; height: 32
                                    Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.5; elide: Text.ElideRight; text: modelData[0]; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5) }
                                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pv.c.divider }
                                }
                            }
                        }
                    }
                }

                // ---- the card ----
                Loader {
                    width: body.rightW
                    sourceComponent: pv.jobHere ? jobCard
                                   : pv.flow === "shrink" ? shrinkCard
                                   : pv.flow === "place" ? placeCard
                                   : pv.flow === "grow" ? growCard
                                   : pv.flow === "smaller" ? smallerCard
                                   : pv.flow === "setup" ? setupCard
                                   : pv.flow === "swap" ? swapFlowCard
                                   : pv.disk.empty ? emptyCard
                                   : pv.seg.locked ? lockedCard
                                   : pv.seg.kind === "gap" ? gapCard
                                   : pv.seg.role === "windows" ? windowsCard
                                   : pv.seg.role === "files" ? filesCard
                                   : pv.seg.role === "zirah-swap" ? swapCard
                                   : partCard
                }
            }

            // The whole disk: erase it (not the one Zirah runs from)
            Row {
                visible: !pv.disk.system && !pv.disk.empty && !pv.jobHere && pv.flow === ""
                spacing: 12
                PushButton { property string command: "eraseDisk"; danger: true; text: pv.disk.removable ? qsTr("Erase drive…") : qsTr("Erase disk…"); enabled: !Parts.job.running; onClicked: pv.commandAsked(command) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Everything on it goes; you choose what it becomes.")
                    color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: 2; height: parent.height - 4 }

    // ---- cards for parts ----
    Component {
        id: lockedCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: pv.seg.name || "" }
                Meta { width: parent.width; text: Parts.size(pv.seg.size) + (pv.seg.fsText ? " · " + pv.seg.fsText : "") }
            }
            Rectangle {
                width: lkRow.implicitWidth + 14; height: 22
                radius: pv.c.square ? 0 : 11
                color: pv.c.mono ? "transparent" : Qt.rgba(Qt.color(pv.c.text).r, Qt.color(pv.c.text).g, Qt.color(pv.c.text).b, 0.08)
                border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
                Row { id: lkRow; anchors.centerIn: parent; spacing: 4
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: pv.c.text; path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z" }
                    Text { text: qsTr("Locked"); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
            }
            Body { width: parent.width; text: pv.seg.why || "" }
            Note { text: qsTr("Disks shows it so the drawing is true, but has no button that changes it.") }
        }
    }
    Component {
        id: windowsCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: pv.seg.name || "" }
                Meta { width: parent.width; text: qsTr("%1 · %2 used · NTFS").arg(Parts.size(pv.seg.size)).arg(Parts.size(pv.seg.used)) }
            }
            UsedBar { frac: pv.seg.size > 0 ? pv.seg.used / pv.seg.size : 0; fill: PJ.colors("win", pv.t, pv.c).bg }
            Body {
                width: parent.width
                text: (pv.winInfo.version ? pv.winInfo.version + ". " : "")
                      + (pv.winInfo.canShrink || !pv.winInfo.whyNot ? qsTr("Zirah opens it in Files when you ask, read-only, so Windows finds its files as it left them.") : pv.winInfo.whyNot)
            }
            Flow {
                width: parent.width; spacing: 14
                Act {
                    command: "shrinkWindows"
                    text: qsTr("Make Windows smaller…")
                    enabled: pv.winInfo.canShrink === true && !Parts.job.running
                    hint: pv.winInfo.canShrink ? qsTr("Up to %1").arg(Parts.size(pv.winInfo.size - Math.max(pv.winInfo.minKeep, pv.winInfo.used + 10e9))) : qsTr("Not now")
                    onClicked: pv.commandAsked(command)
                }
                Act {
                    command: "openPart"
                    text: qsTr("Open in Files")
                    hint: qsTr("Read-only")
                    onClicked: pv.commandAsked(command)
                }
            }
        }
    }
    Component {
        id: filesCard
        CardBox {
            readonly property bool mine: pv.seg.running === true
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: pv.seg.name || "" }
                Meta { width: parent.width; text: qsTr("%1 · %2 used · %3").arg(Parts.size(pv.seg.size)).arg(Parts.size(pv.seg.used)).arg(pv.seg.fsText || "") }
            }
            UsedBar { frac: pv.seg.size > 0 ? pv.seg.used / pv.seg.size : 0 }
            Body {
                width: parent.width
                text: pv.disk.rootEncrypted ? qsTr("Your home folder, apps and settings. The security chip unlocks it when Zirah starts; your recovery key opens it too.")
                                            : qsTr("Your home folder, apps and settings.")
            }
            Flow {
                width: parent.width; spacing: 14
                Act {
                    command: "growFiles"
                    text: qsTr("Grow…")
                    enabled: pv.disk.roomAfterFiles >= 1e9 && !Parts.job.running
                    hint: pv.disk.roomAfterFiles >= 1e9 ? qsTr("Into the %1 after it").arg(Parts.size(pv.disk.roomAfterFiles)) : qsTr("No empty space right after it")
                    onClicked: pv.commandAsked(command)
                }
                Act {
                    command: "makeSmaller"
                    text: qsTr("Make smaller…")
                    // XFS (Install Zirah's "Choose my own") only grows
                    enabled: pv.disk.rootFs !== "xfs"
                    hint: pv.disk.rootFs === "xfs" ? qsTr("XFS can’t be made smaller") : qsTr("From the Zirah USB stick")
                    onClicked: pv.commandAsked(command)
                }
                Act { command: "openPart"; text: qsTr("Open in Files"); onClicked: pv.commandAsked(command) }
            }
        }
    }
    Component {
        id: partCard
        CardBox {
            id: pc
            readonly property var m: pv.seg.mounts || []
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: pv.seg.name || "" }
                Meta {
                    width: parent.width
                    text: Parts.size(pv.seg.size) + (pv.seg.used >= 0 ? " · " + qsTr("%1 used").arg(Parts.size(pv.seg.used)) : "") + (pv.seg.fsText ? " · " + pv.seg.fsText : "")
                }
            }
            UsedBar { visible: pv.seg.used >= 0; frac: pv.seg.size > 0 ? pv.seg.used / pv.seg.size : 0; fill: PJ.colors(pv.seg.cls, pv.t, pv.c).bg }
            Body {
                width: parent.width
                text: pv.seg.role === "place" ? (pv.seg.placeKind === "zirah" ? qsTr("A place for files Disks made. It’s encrypted, and opens with Your files when Zirah starts.")
                                                                                : qsTr("A place for files Disks made, in exFAT: Windows and Macs can open it too."))
                                              : (pv.seg.detail || "") + "."
            }
            Flow {
                width: parent.width; spacing: 14
                Act {
                    command: "openPart"
                    visible: pc.m.length > 0
                    text: qsTr("Open in Files")
                    readonly property string at: pc.m.length ? pc.m[0].replace(/^\/media\/[^/]+\//, "").replace(/^\/run\/media\/[^/]+\//, "") : ""
                    hint: at !== pv.seg.name ? at : ""
                    onClicked: pv.commandAsked(command)
                }
                Text {
                    visible: pc.m.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: pv.disk.removable ? qsTr("Not open now. Files opens it when you click it there.") : qsTr("Not open now.")
                    color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
    Component {
        id: gapCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Empty space") }
                Meta { width: parent.width; text: Parts.size(pv.seg.size) + " · " + (pv.seg.detail || "") }
            }
            Body {
                width: parent.width
                text: pv.seg.afterFiles ? qsTr("Right after Your files, so Your files can grow into it while you work.")
                    : pv.disk.removable ? qsTr("Room no part uses. Erase the drive to use all of it as one place.")
                    : pv.seg.size < 1e9 ? qsTr("Too small to be useful: under 1 GB.")
                    : qsTr("Room no part uses. It can become a place for files of its own, which shows up in Files.")
            }
            Flow {
                width: parent.width; spacing: 14
                Act {
                    command: "growFiles"
                    visible: pv.seg.afterFiles === true
                    primary: true
                    text: qsTr("Grow Your files…")
                    enabled: !Parts.job.running
                    onClicked: pv.commandAsked(command)
                }
                Act {
                    command: "makePlace"
                    visible: !pv.disk.removable && pv.seg.size >= 1e9 && !pv.disk.stick
                    text: qsTr("Make a place for files…")
                    enabled: !Parts.job.running
                    hint: pv.seg.afterFiles ? qsTr("Then Your files can’t grow") : ""
                    onClicked: pv.commandAsked(command)
                }
            }
        }
    }
    // An empty disk: set it up (nothing is erased)
    Component {
        id: emptyCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Nothing on it yet") }
                Meta { width: parent.width; text: qsTr("No parts and no files") }
            }
            Body { width: parent.width; text: qsTr("Set it up as one place for files or two, encrypted or shared. Nothing is erased: it’s empty.") }
            Act { command: "setUpDisk"; primary: true; text: qsTr("Set up this disk…"); enabled: !Parts.job.running; onClicked: pv.commandAsked(command) }
        }
    }

    // ---- the changes ----
    Component {
        id: shrinkCard
        CardBox {
            id: sc
            readonly property real lo: Math.ceil(Math.max(pv.winInfo.minKeep, pv.winInfo.used + 10e9) / 1e9)
            readonly property real hi: Math.floor((pv.winInfo.size - 1e9) / 1e9)
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Make Windows smaller") }
                Meta { width: parent.width; text: pv.filesSeg ? qsTr("Room for a second place for files") : qsTr("Room for a place for files") }
            }
            Column {
                width: parent.width; spacing: 6
                Tick { text: qsTr("Windows shut down fully: not asleep, Fast Startup off") }
                Tick { text: qsTr("BitLocker is off") }
                Tick { text: qsTr("Checked again just before, for errors") }
            }
            Column {
                width: parent.width; spacing: 4
                Item {
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Windows keeps"); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13) }
                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: Parts.size(pv.keepGB * 1e9); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                }
                ValueSlider {
                    width: parent.width
                    from: sc.lo; to: Math.max(sc.lo, sc.hi); step: 1
                    value: pv.keepGB
                    name: qsTr("Windows keeps")
                    onMoved: (v) => pv.keepGB = Math.round(v)
                }
                Meta { width: parent.width; text: qsTr("At least %1: its %2 of files and 10 GB to breathe").arg(Parts.size(sc.lo * 1e9)).arg(Parts.size(pv.winInfo.used)) }
            }
            Note {
                text: pv.filesSeg && pv.segs.findIndex(s => s.role === "windows") < pv.segs.findIndex(s => s.role === "files")
                      ? qsTr("The freed %1 sits before Zirah’s system. Parts aren’t moved, so it can’t join Your files; it can become a second place for files.").arg(Parts.size(pv.winInfo.size - pv.keepGB * 1e9))
                      : qsTr("The freed %1 becomes empty space after Windows; make it a place for files next.").arg(Parts.size(pv.winInfo.size - pv.keepGB * 1e9))
            }
            Note { visible: Parts.onBattery; warn: true; text: qsTr("Plug the computer in first: this can’t stop halfway.") }
            Row {
                spacing: 10
                PushButton {
                    primary: true; text: qsTr("Make Windows smaller…")
                    enabled: !Parts.onBattery && !Parts.job.running
                    onClicked: pv.run(() => Parts.shrinkWindows(pv.disk.path, pv.winInfo.part, pv.keepGB * 1e9))
                }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta { width: parent.width; text: qsTr("Asks for your password. 5 to 20 minutes: files near the end of Windows’ part are moved inside it. Back up Windows first.") }
        }
    }
    Component {
        id: placeCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Make a place for files") }
                Meta { width: parent.width; text: qsTr("In the %1 of empty space").arg(Parts.size(pv.seg.size)) }
            }
            Label { text: qsTr("Name") }
            Field {
                width: parent.width
                text: pv.placeName
                name: qsTr("Name")
                onEdited: pv.placeName = text
                Component.onCompleted: input.maximumLength = 40
            }
            Label { text: qsTr("Who uses it") }
            Grid {
                width: parent.width; columns: width > 380 ? 2 : 1; spacing: 8
                Choice {
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("Zirah only"); note: qsTr("Encrypted. Opens with Your files when Zirah starts.")
                    on: pv.placeKind === "zirah"; onChosen: pv.placeKind = "zirah"
                }
                Choice {
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("Shared with Windows"); note: qsTr("Windows can open it too. Not encrypted (exFAT).")
                    on: pv.placeKind === "shared"; onChosen: pv.placeKind = "shared"
                }
            }
            Label { text: qsTr("In Files") }
            Rectangle {
                width: parent.width; height: 38
                radius: pv.c.square ? 0 : 8
                color: pv.c.mono ? "transparent" : pv.c.segBg
                border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
                AppIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; appId: "org.zirah.Files"; size: 22 }
                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 130; elide: Text.ElideRight; text: pv.placeName.trim(); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: Parts.size(pv.seg.size); color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5) }
            }
            Row {
                spacing: 10
                PushButton {
                    primary: true; text: qsTr("Make it…")
                    enabled: pv.placeName.trim() !== "" && !Parts.job.running
                    onClicked: pv.run(() => Parts.makePlace(pv.disk.path, pv.seg.start, pv.seg.size, pv.placeKind, pv.placeName))
                }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta { width: parent.width; text: qsTr("Asks for your password. A few seconds.") }
        }
    }
    // Zirah's own swap part (0.9.6): how full, what it is, change its size or remove it
    Component {
        id: swapCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Swap") }
                Meta { width: parent.width; text: Parts.size(pv.seg.size) + (pv.seg.fsText ? " · " + pv.seg.fsText : "") }
            }
            UsedBar { visible: pv.seg.running === true; frac: pv.seg.size > 0 ? Math.max(0, pv.seg.used) / pv.seg.size : 0; fill: PJ.colors("swap", pv.t, pv.c).bg }
            Body {
                width: parent.width
                text: qsTr("Room for memory that overflows. Zirah uses compressed memory first, then this. It gets a new key at every start, so nothing in it lasts after a restart.")
            }
            Note {
                visible: pv.seg.running !== true
                text: pv.seg.why ? qsTr("It stayed off this time: %1").arg(pv.seg.why) : qsTr("It stayed off this time.")
            }
            Flow {
                width: parent.width; spacing: 14
                Act {
                    text: qsTr("Change size…")
                    enabled: !Parts.job.running
                    hint: pv.swapGap ? qsTr("Up to %1, with the empty space before it").arg(Parts.size(pv.swapMostGB * 1e9)) : qsTr("Smaller gives Your files room to grow")
                    onClicked: pv.start("swap")
                }
            }
        }
    }
    Component {
        id: swapFlowCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Change the swap part") }
                Meta { width: parent.width; text: qsTr("Now %1").arg(Parts.size(pv.swapSeg ? pv.swapSeg.size : 0)) }
            }
            Column {
                width: parent.width; spacing: 4
                Item {
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Size"); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13) }
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: pv.swapGB > 0 ? Parts.size(pv.swapGB * 1e9) : qsTr("None")
                        color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                }
                ValueSlider {
                    width: parent.width
                    from: 0; to: Math.max(1, pv.swapMostGB); step: 1
                    value: pv.swapGB
                    name: qsTr("Swap size")
                    onMoved: (v) => pv.swapGB = Math.round(v)
                }
            }
            Note {
                text: pv.swapGB === 0 ? qsTr("None removes it. Zirah then uses only compressed memory, and Your files can grow into the space.")
                                      : qsTr("Its end stays where it is. A smaller swap part leaves empty space before it, which Your files can grow into.")
            }
            Row {
                spacing: 10
                PushButton {
                    primary: true
                    text: pv.swapGB === 0 ? qsTr("Remove…") : qsTr("Change…")
                    enabled: !Parts.job.running && !!pv.swapSeg && Math.abs(pv.swapGB * 1e9 - pv.swapSeg.size) >= 0.5e9
                    onClicked: pv.run(() => Parts.swapSize(pv.swapGB * 1e9))
                }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta { width: parent.width; text: qsTr("Asks for your password. What’s in it goes back into memory first.") }
        }
    }
    Component {
        id: growCard
        CardBox {
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Grow Your files") }
                Meta { width: parent.width; text: qsTr("Into the %1 right after it").arg(Parts.size(pv.disk.roomAfterFiles)) }
            }
            Column {
                width: parent.width; spacing: 6
                Tick { text: qsTr("Grows while you work, in about a minute") }
                Tick { text: qsTr("Nothing is moved; your files stay open") }
                Tick { visible: pv.disk.misplaced === true; text: qsTr("Also fixes the disk’s spare table, left in the middle by the copy") }
            }
            Note { text: qsTr("All of the empty space joins Your files: Zirah would take any left over at its next start anyway.") }
            Row {
                spacing: 10
                PushButton { primary: true; text: qsTr("Grow…"); enabled: !Parts.job.running; onClicked: pv.run(() => Parts.growFiles()) }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta { width: parent.width; text: qsTr("Asks for your password. The part grows first, then its encryption, then its file system.") }
        }
    }
    Component {
        id: smallerCard
        CardBox {
            Item {
                width: parent.width; height: Math.max(52, smHead.implicitHeight)
                // The stick, and the computer it starts
                PathIcon { y: 2; size: 48; lineWidth: 1.3; color: pv.c.mono ? pv.c.text : pv.t.accent; path: "M2 9h8v6H2z M3.5 10.5v3 M5.5 10.5v3 M10 10h9v4h-9z M14 6l3 2l-3 2" }
                Column {
                    id: smHead
                    x: 62; width: parent.width - 62; spacing: 2
                    anchors.verticalCenter: parent.verticalCenter
                    Heading { width: parent.width; text: qsTr("Make Your files smaller") }
                    Meta { width: parent.width; text: qsTr("Only from the Zirah USB stick") }
                }
            }
            Body { width: parent.width; text: qsTr("Not while Zirah runs from it: Your files is open, and ext4 only shrinks while it’s closed.") }
            Column {
                width: parent.width; spacing: 10
                Repeater {
                    model: [
                        { n: "1", b: qsTr("Back up"), s: Parts.backupSetUp() ? qsTr("Zirah Backup is set up. Back up once more just before.") : qsTr("Nothing backs this computer up yet. Set up Zirah Backup first.") },
                        { n: "2", b: qsTr("Find your recovery key"), s: qsTr("Security Center › Disk lock. The stick asks for it.") },
                        { n: "3", b: qsTr("Start from the stick"), s: qsTr("Repair › Make Your files smaller. It shows before and after there too.") }
                    ]
                    delegate: Item {
                        required property var modelData
                        width: parent.width; height: Math.max(26, stCol.implicitHeight)
                        Rectangle {
                            width: 24; height: 24; radius: pv.c.square ? 0 : 12
                            color: "transparent"; border.width: 1.5; border.color: pv.c.mono ? pv.c.text : pv.t.accent
                            Text { anchors.centerIn: parent; text: modelData.n; color: pv.c.mono ? pv.c.text : pv.t.accent; font.family: pv.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                        Column {
                            id: stCol
                            x: 36; width: parent.width - 36; spacing: 1
                            Text { width: parent.width; text: modelData.b; color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                    }
                }
            }
            Flow {
                width: parent.width; spacing: 10
                PushButton {
                    property string command: "restartToStick"
                    primary: true; text: qsTr("Restart from the stick…")
                    enabled: pv.stickDisk !== null && !Parts.job.running
                    onClicked: pv.commandAsked(command)
                }
                PushButton { property string command: "partsBackUp"; text: qsTr("Back up now"); onClicked: pv.commandAsked(command) }
                PushButton { property string command: "recoveryKey"; text: qsTr("Recovery key"); onClicked: pv.commandAsked(command) }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta {
                width: parent.width
                text: pv.stickDisk ? qsTr("The stick is plugged in, so Zirah can restart straight into it.")
                                   : qsTr("Plug in the Zirah USB stick (USB Maker makes one), then restart from it.")
            }
        }
    }
    Component {
        id: setupCard
        CardBox {
            id: su
            readonly property bool usb: pv.disk.removable === true
            Column {
                width: parent.width; spacing: 2
                Heading { width: parent.width; text: qsTr("Set up this disk") }
                Meta { width: parent.width; text: qsTr("It’s empty: nothing will be erased") }
            }
            Label { visible: !su.usb; text: qsTr("How many places") }
            Grid {
                visible: !su.usb
                width: parent.width; columns: width > 380 ? 2 : 1; spacing: 8
                Choice {
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("One place"); note: qsTr("The whole disk, %1").arg(pv.disk.sizeText || "")
                    on: pv.setupCount === 1; onChosen: pv.setupCount = 1
                }
                Choice {
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("Two places"); note: qsTr("Split where you like")
                    on: pv.setupCount === 2; onChosen: pv.setupCount = 2
                }
            }
            Label { text: pv.setupCount === 2 ? qsTr("Names") : qsTr("Name") }
            Row {
                width: parent.width; spacing: 8
                Field { width: pv.setupCount === 2 ? (parent.width - 8) / 2 : parent.width; text: pv.name1; name: qsTr("Name"); onEdited: pv.name1 = text; Component.onCompleted: input.maximumLength = su.usb ? 15 : 40 }
                Field { visible: pv.setupCount === 2; width: (parent.width - 8) / 2; text: pv.name2; name: qsTr("Second name"); onEdited: pv.name2 = text; Component.onCompleted: input.maximumLength = 40 }
            }
            Column {
                visible: pv.setupCount === 2
                width: parent.width; spacing: 4
                Item {
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: pv.name1.trim(); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(13) }
                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: Parts.size(pv.splitGB * 1e9) + " · " + Parts.size(pv.disk.size - pv.splitGB * 1e9); color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                }
                ValueSlider {
                    width: parent.width
                    from: 1; to: Math.max(2, Math.floor(pv.disk.size / 1e9) - 1); step: 1
                    value: pv.splitGB
                    name: qsTr("Size of the first place")
                    onMoved: (v) => pv.splitGB = Math.round(v)
                }
            }
            Label { text: qsTr("Who uses it") }
            Grid {
                width: parent.width; columns: width > 380 ? 2 : 1; spacing: 8
                Choice {
                    visible: !su.usb
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("Zirah only"); note: qsTr("Encrypted, opens at start")
                    on: pv.setupKind === "zirah"; onChosen: pv.setupKind = "zirah"
                }
                Choice {
                    width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                    title: qsTr("Shared"); note: qsTr("Windows and Macs too (exFAT)")
                    on: pv.setupKind === "shared"; onChosen: pv.setupKind = "shared"
                }
            }
            Row {
                spacing: 10
                PushButton {
                    primary: true; text: qsTr("Set up…")
                    enabled: pv.name1.trim() !== "" && (pv.setupCount === 1 || pv.name2.trim() !== "") && !Parts.job.running
                    onClicked: pv.run(() => pv.disk.removable ? Parts.erase(pv.disk.path, "shared", pv.name1, "")
                                                             : Parts.setUp(pv.disk.path, pv.setupKind, pv.name1, pv.splitGB * 1e9, pv.setupCount === 2 ? pv.name2 : ""))
                }
                PushButton { text: qsTr("Cancel"); onClicked: pv.flow = "" }
            }
            Meta { width: parent.width; text: qsTr("Asks for your password. About a minute.") }
            Component.onCompleted: if (usb) pv.setupKind = "shared"
        }
    }

    // ---- a change running, done, or stopped ----
    Component {
        id: jobCard
        CardBox {
            id: jc
            readonly property var steps: pv.job.steps || []
            readonly property int at: Math.max(0, steps.findIndex(s => s.id === pv.job.stage))
            Column {
                width: parent.width; spacing: 2
                Heading {
                    width: parent.width
                    text: pv.job.error ? qsTr("It didn’t work") : pv.job.done ? qsTr("Done") : pv.job.title
                }
                Meta {
                    width: parent.width
                    text: pv.job.running ? qsTr("Started %1").arg(pv.job.started) : pv.job.done ? (pv.job.message || pv.job.title) : pv.job.title
                }
            }
            Rectangle {
                visible: pv.job.running
                width: parent.width; height: 8
                radius: pv.c.square ? 0 : 4
                color: pv.c.segBg
                border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
                Rectangle { width: Math.max(parent.height, parent.width * (pv.job.pct || 0) / 100); height: parent.height; radius: parent.radius; color: pv.c.mono ? pv.c.text : pv.t.accent
                    Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow } } }
            }
            Column {
                visible: !pv.job.error
                width: parent.width; spacing: 8
                Repeater {
                    model: jc.steps
                    delegate: Item {
                        id: st
                        required property var modelData
                        required property int index
                        readonly property int at: jc.at
                        readonly property bool done: pv.job.done || index < at
                        readonly property bool now: !pv.job.done && index === at
                        width: parent.width; height: 24
                        Rectangle {
                            width: 22; height: 22; radius: pv.c.square ? 0 : 11
                            anchors.verticalCenter: parent.verticalCenter
                            color: st.done && !pv.c.mono ? pv.c.ok : "transparent"
                            border.width: st.done && !pv.c.mono ? 0 : 1.5
                            border.color: pv.c.mono ? pv.c.text : st.now ? pv.t.accent : pv.c.divider
                            PathIcon { visible: st.done; anchors.centerIn: parent; size: 13; lineWidth: 3; color: pv.c.mono ? pv.c.text : "#FFFFFF"; path: "M5 12.5l4.5 4.5L19 7.5" }
                            Text { visible: !st.done; anchors.centerIn: parent; text: st.index + 1; color: st.now ? (pv.c.mono ? pv.c.text : pv.t.accent) : pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                        Text {
                            x: 34; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 34; elide: Text.ElideRight
                            text: st.modelData.text + (st.now && pv.job.running ? " · " + (pv.job.pct || 0) + "%" : "")
                            color: st.done || st.now ? pv.c.text : pv.c.muted
                            font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: st.now ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
            Note { visible: pv.job.error !== ""; warn: true; text: pv.job.error || "" }
            Column {
                visible: pv.job.running
                width: parent.width; spacing: 6
                Tick { text: Parts.onBattery ? qsTr("On battery: keep it plugged in until it’s done") : qsTr("On power, and kept awake until it’s done"); ok: !Parts.onBattery }
                Tick { text: pv.job.kind === "shrink-windows" ? qsTr("You can keep working; Windows can’t start until this ends") : qsTr("You can keep working") }
            }
            Row {
                visible: pv.job.running
                spacing: 10
                PushButton { text: qsTr("Stop"); enabled: false }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pv.job.kind === "shrink-windows" ? qsTr("Stopping halfway would harm Windows") : qsTr("It can’t stop halfway")
                    color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Flow {
                visible: !pv.job.running
                width: parent.width; spacing: 10
                PushButton {
                    property string command: "openPart"
                    visible: pv.job.done && pv.mountOf((pv.job.result || {}).path || "") !== ""
                    primary: true
                    text: qsTr("Open in Files")
                    onClicked: pv.commandAsked(command)
                }
                PushButton {
                    property string command: "makePlace"
                    visible: pv.job.done && pv.job.kind === "shrink-windows"
                    primary: true
                    text: qsTr("Make a place for files…")
                    onClicked: pv.commandAsked(command)
                }
                PushButton { text: pv.job.error ? qsTr("Close") : qsTr("Done"); onClicked: { Parts.clearJob(); pv.flow = "" } }
            }
        }
    }
}
