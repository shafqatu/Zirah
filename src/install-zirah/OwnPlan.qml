import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// "Choose my own", Where's third way (the design board "InstallerOwn"):
// what the person chose for each part of the disk, the room Zirah gets, the
// kind and size of Your files and the extra places; the disk now and after,
// and the lines Install Zirah's helper reads (install DISK own 0 CODE,
// src/admin/install-helper.cpp), which checks all of it again.
//
// Each part: Keep, Make smaller (Windows only) or Remove. Windows' reserved
// part and Recovery go with Windows; a start-up part stays while anything
// else stays. Zirah's room is the biggest empty piece once the choices are
// made; in it, from its start: Zirah's start-up (only when none stays or the
// one that stays is too small), its two sealed copies, Your files (made at
// the first start), empty space when Your files has a size of its own, the
// swap part (0.9.6) and the places at its end.
QtObject {
    id: plan
    property var disk: null
    property var choices: ({})            // part number → keep | smaller | remove
    property real windowsTo: 0            // Windows' new size when "smaller"
    property string format: "ext4"        // ext4 | btrfs | xfs
    property bool ownSize: false          // false: all the room left
    property real filesBytes: 0
    property var places: []               // [{ kind: shared|zirah, name, bytes }]
    property real swapAsked: -1           // the swap part's size; -1: Zirah's choice
    property bool ticked: false           // "I have copies of what I need"

    // Zirah's own parts, as the helper makes them: kUsrBytes, kVerityBytes,
    // kSigBytes (each copy), kBootBytes; parts start on whole MiB
    readonly property real mib: 1048576
    readonly property real gib: 1073741824
    readonly property real copyBytes: 4 * gib + 64 * mib + mib
    readonly property real bootBytes: gib
    readonly property real slack: 16 * mib
    readonly property real filesMin: (disk && disk.filesMinBytes) || 30e9
    readonly property real minBytes: (disk && disk.minBytes) || 40e9
    readonly property int maxPlaces: (disk && disk.maxPlaces) || 4

    function reset() {
        choices = ({})
        windowsTo = 0
        format = "ext4"
        ownSize = false
        filesBytes = 0
        places = []
        swapAsked = -1
        ticked = false
    }
    onDiskChanged: reset()

    // ---- the parts, in disk order ----
    readonly property var parts: ((disk && disk.partitions) || []).slice().sort((a, b) => a.start - b.start)
    readonly property var win: disk && disk.windows && disk.windows.found ? disk.windows : null
    readonly property var winPart: {
        if (!win) return null
        for (const p of parts) if (p.path === win.partition) return p
        return null
    }
    function isWin(p) { return !!winPart && !!p && p.path === winPart.path }
    function chosen(p) { return choices[p.number] || "keep" }
    readonly property bool windowsGoes: !!winPart && chosen(winPart) === "remove"
    readonly property bool windowsSmaller: !!winPart && chosen(winPart) === "smaller" && windowsTo > 0 && windowsTo < winPart.size
    function followsWindows(p) { return !!winPart && (p.role === "msr" || p.role === "winre") }
    // Anything but a start-up part stays
    readonly property bool othersStay: {
        for (const p of parts)
            if (p.role !== "esp" && !followsWindows(p) && chosen(p) !== "remove") return true
        for (const p of parts)
            if (followsWindows(p) && !windowsGoes) return true
        return false
    }
    // What happens to a part: keep, smaller or remove
    function stateOf(p) {
        if (followsWindows(p)) return windowsGoes ? "remove" : "keep"
        if (p.role === "esp") return othersStay ? "keep" : "remove"
        const c = chosen(p)
        if (c === "smaller") return isWin(p) && windowsSmaller ? "smaller" : "keep"
        return c
    }
    // A part that can't be chosen for: why, in a few words
    function lockText(p) {
        if (followsWindows(p)) return windowsGoes ? qsTr("Goes with Windows") : qsTr("Stays while Windows stays")
        if (p.role !== "esp") return ""
        if (!othersStay) return p.windowsBoot ? qsTr("Goes with Windows") : qsTr("Goes with the other parts")
        if (p.windowsBoot && !windowsGoes) return qsTr("Stays while Windows stays")
        if (espKept && p.path === espKept.path) return qsTr("Zirah’s start files go here too")
        return qsTr("Stays while other parts stay")
    }
    function choose(p, what) {
        const c = Object.assign({}, choices)
        c[p.number] = what
        choices = c
        if (what === "smaller" && isWin(p) && !(windowsTo > 0)) windowsTo = defaultWindowsTo()
        ticked = false
    }
    // Windows made smaller: at least what it needs, at most 1 GB less than now
    readonly property real windowsMin: win ? Math.max(win.minSize || 0, (win.used || 0) + 10e9) : 0
    readonly property real windowsMax: winPart ? winPart.size - 1e9 : 0
    function defaultWindowsTo() {
        if (!winPart) return 0
        const half = (win.used || 0) + ((winPart.size - (win.used || 0)) / 2)
        return Math.max(windowsMin, Math.min(windowsMax, Math.round(half / 1e9) * 1e9))
    }

    // A part's name and what it is
    function systemsKept() {
        const out = []
        for (const p of parts) if (p.system && stateOf(p) !== "remove") out.push(p.system)
        return out
    }
    function nameOf(p) {
        if (p.role === "esp") {
            if (p.windowsBoot) return qsTr("Windows’ start-up")
            const systems = parts.filter(x => x.system).map(x => x.system)
            return systems.length === 1 ? qsTr("%1’s start-up").arg(systems[0]) : qsTr("Start-up part")
        }
        if (p.role === "msr") return qsTr("Windows’ reserved part")
        if (p.role === "winre") return qsTr("Recovery")
        if (isWin(p)) return qsTr("%1 (C:)").arg(win.version || qsTr("Windows"))
        if (p.system) return p.system
        if (p.label) return p.label
        return qsTr("Part %1").arg(p.number)
    }
    function fsName(fs) {
        return ({ vfat: "FAT32", ntfs: "NTFS", exfat: "exFAT", xfs: "XFS", swap: "swap", crypto_LUKS: qsTr("Encrypted"),
                  BitLocker: "BitLocker" })[fs] ?? (fs || "")
    }
    function kindOf(p) {
        const f = fsName(p.fs)
        if (p.used !== undefined && p.used !== null && p.role !== "esp" && p.role !== "msr" && p.role !== "winre" && p.used > 0)
            return f ? qsTr("%1 · %2 used").arg(f).arg(Setup.gb(p.used)) : qsTr("%1 used").arg(Setup.gb(p.used))
        return f
    }
    // The colour of a part on the bar
    function pieceKind(p) {
        if (p.role === "esp" || p.role === "msr" || p.role === "winre") return "winBoot"
        if (isWin(p) || p.role === "windows" || p.role === "bitlocker") return "win"
        return "linux"
    }

    // ---- the disk after the choices, and its empty pieces ----
    readonly property real first: disk ? (disk.firstUsable || mib) : mib
    readonly property real last: disk ? (disk.lastUsable || (disk.size - mib)) : 0
    // What stays: [{ start, size, part }] in disk order
    readonly property var kept: {
        const out = []
        for (const p of parts) {
            const s = stateOf(p)
            if (s === "remove") continue
            out.push({ start: p.start, size: s === "smaller" ? windowsTo : p.size, part: p })
        }
        return out
    }
    readonly property var gaps: {
        const out = []
        let at = first
        const add = (from, to) => {
            const s = Math.ceil(from / mib) * mib, e = Math.floor(to / mib) * mib
            if (e - s >= mib) out.push({ start: s, size: e - s })
        }
        for (const k of kept) {
            if (k.start > at) add(at, k.start)
            at = Math.max(at, k.start + k.size)
        }
        if (last > at) add(at, last)
        return out
    }
    readonly property var room: {
        let best = null
        for (const g of gaps) if (!best || g.size > best.size) best = g
        return best || { start: 0, size: 0 }
    }
    // Parts marked the way Zirah marks its own, kept
    readonly property var conflicts: parts.filter(p => p.role === "conflict" && stateOf(p) !== "remove")
    readonly property bool roomBigEnough: room.size >= minBytes

    // Zirah's start files: on a start-up part that stays (Windows' first), or one of its own
    readonly property var espKept: {
        let pick = null
        for (const p of parts) if (p.role === "esp" && stateOf(p) !== "remove" && p.windowsBoot) pick = p
        if (!pick) for (const p of parts) if (p.role === "esp" && stateOf(p) !== "remove") { pick = p; break }
        return pick
    }
    readonly property bool needBoot: {
        if (!espKept) return true
        const uki = (disk && disk.ukiBytes) || 100 * mib
        return espKept.free === undefined || espKept.free === null || espKept.free < 2 * uki + 32 * mib
    }
    // Zirah's room, used: start-up, two copies, Your files (and empty), the swap part, the places
    readonly property real fixed: (needBoot ? bootBytes : 0) + 2 * copyBytes
    readonly property real placesBytes: {
        let s = 0
        for (const p of places) s += p.bytes
        return s
    }
    // The swap part: any size that leaves Your files its least, or none.
    // Zirah's choice (install-helper's swapChoice): as big as the memory, at
    // most a quarter of the disk and what fits; none under 1 GB. Whole MiB,
    // as the helper makes it.
    readonly property real swapRoom: Math.max(0, room.size - fixed - placesBytes - 8 * mib - slack - filesMin)
    readonly property real swapMax: Math.floor(swapRoom / 1e9) * 1e9
    readonly property real swapAuto: {
        const s = Math.min(Setup.facts.memoryBytes || 0, Math.floor((disk ? disk.size : 0) / 4), Math.floor(swapRoom / mib) * mib)
        return s < 1e9 ? 0 : s
    }
    readonly property real swap: Math.floor((swapAsked < 0 ? swapAuto : Math.min(swapAsked, swapMax)) / mib) * mib
    // What Your files may have: all of it but a little the first start leaves
    readonly property real area: Math.max(0, room.size - fixed - placesBytes - swap - 8 * mib)
    readonly property real filesMax: Math.max(0, Math.floor((area - slack) / 1e9) * 1e9)
    readonly property real filesAll: Math.max(0, area - slack)
    readonly property real files: ownSize ? Math.max(filesMin, Math.min(filesMax, filesBytes)) : filesAll
    readonly property real empty: ownSize ? Math.max(0, area - files) : 0
    readonly property bool fits: roomBigEnough && area - slack >= filesMin
    // The places may take what leaves Your files its least, and the swap part its size
    readonly property real placesRoom: Math.max(0, room.size - fixed - 8 * mib - slack - filesMin - swap)
    function placeMax(i) {
        let others = 0
        for (let j = 0; j < places.length; ++j) if (j !== i) others += places[j].bytes
        return Math.max(1e9, Math.floor((placesRoom - others) / 1e9) * 1e9)
    }
    function addPlace(kind) {
        if (places.length >= maxPlaces) return
        const free = placesRoom - placesBytes
        if (free < 1e9) return
        const names = kind === "shared" ? qsTr("Shared") : qsTr("Zirah only")
        let name = names, n = 2
        while (places.some(p => p.name.toLowerCase() === name.toLowerCase())) name = names + " " + n++
        const bytes = Math.max(1e9, Math.min(Math.floor(free / 1e9) * 1e9, Math.round(room.size / 10 / 10e9) * 10e9 || 10e9))
        places = places.concat([{ kind: kind, name: name, bytes: bytes }])
        if (ownSize) filesBytes = Math.min(filesBytes, filesMax)
    }
    function setPlace(i, changes) {
        const list = places.slice()
        list[i] = Object.assign({}, list[i], changes)
        places = list
    }
    function removePlace(i) {
        const list = places.slice()
        list.splice(i, 1)
        places = list
    }
    // Disks' rules (zirah-parts-helper): up to 40 letters and 64 bytes
    function utf8Bytes(s) {
        let n = 0
        for (const ch of s) { const c = ch.codePointAt(0); n += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4 }
        return n
    }
    function placeNameOk(name) {
        const n = name.trim()
        return n.length > 0 && n.length <= 40 && utf8Bytes(n) <= 64 && n[0] !== "." && !/[\/\\"\x00-\x1f\x7f]/.test(n)
            && places.filter(p => p.name.trim().toLowerCase() === n.toLowerCase()).length <= 1
    }
    readonly property bool placesOk: places.every(p => placeNameOk(p.name))

    // Removed parts with something on them: the check asks for a tick
    readonly property var removed: parts.filter(p => stateOf(p) === "remove" && p.role !== "esp" && p.role !== "msr" && p.role !== "winre")
    readonly property bool canGoOn: !!disk && disk.canInstallOwn !== false && conflicts.length === 0 && fits

    // ---- the bars ----
    function piece(kind, bytes, label, extra) { return Look.piece(kind, Math.max(bytes / (disk ? disk.size : 1), 0.004), label, extra) }
    // The disk now, as it is
    readonly property var nowBar: {
        const out = []
        let at = 0
        for (const p of parts) {
            if (p.start > at + mib) out.push(piece("free", p.start - at, ""))
            out.push(piece(pieceKind(p), p.size, ""))
            at = p.start + p.size
        }
        if (disk && disk.size > at + mib) out.push(piece("free", disk.size - at, ""))
        return out
    }
    // The disk with the choices: what goes hatched in red, Windows at its new size
    function chosenBar(labels) {
        const out = []
        let at = 0
        for (const p of parts) {
            if (p.start > at + mib) out.push(piece("free", p.start - at, labels ? qsTr("Empty · %1").arg(Setup.gb(p.start - at)) : ""))
            const s = stateOf(p)
            const big = labels && p.size / disk.size > 0.06
            if (s === "remove") out.push(piece("gone", p.size, big ? qsTr("%1 · removed").arg(nameOf(p)) : ""))
            else if (s === "smaller") {
                out.push(piece("win", windowsTo, big ? nameOf(p) : ""))
                out.push(piece("free", p.size - windowsTo, ""))
            } else out.push(piece(pieceKind(p), p.size, big && pieceKind(p) !== "winBoot" ? (isWin(p) ? qsTr("%1 · %2 used").arg(nameOf(p)).arg(Setup.gb(win.used || 0)) : nameOf(p)) : ""))
            at = p.start + p.size
        }
        if (disk && disk.size > at + mib) out.push(piece("free", disk.size - at, labels ? qsTr("Empty · %1").arg(Setup.gb(disk.size - at)) : ""))
        return out
    }
    // Zirah's room, its own parts in it: the small ones drawn wide enough to see
    readonly property string lockIcon: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
    readonly property string kindName: ({ ext4: "ext4", btrfs: "btrfs", xfs: "XFS" })[format]
    function roomPieces(full) {
        const out = []
        const big = files + empty + swap + placesBytes
        const rest = Math.max(1, big)
        const share = 100 - (needBoot ? 4 : 0) - 7
        if (needBoot) out.push(Look.piece("gold", 4, ""))
        out.push(Look.piece("sys", 7, "", { icon: full ? lockIcon : "" }))
        out.push(Look.piece("files", share * files / rest, full ? qsTr("Your files · %1 · %2").arg(kindName).arg(Setup.gb(files)) : qsTr("Your files")))
        if (empty >= 1e9) out.push(Look.piece("free", share * empty / rest, full ? qsTr("%1 empty").arg(Setup.gb(empty)) : ""))
        if (swap > 0) out.push(Look.piece("swap", Math.max(2, share * swap / rest), full && share * swap / rest > 8 ? qsTr("Swap · %1").arg(Setup.gb(swap)) : "",
                                          { icon: full && share * swap / rest > 4 ? lockIcon : "" }))
        for (const p of places)
            out.push(Look.piece(p.kind === "shared" ? "shared" : "files", share * p.bytes / rest, full ? qsTr("%1 · %2").arg(p.name).arg(Setup.gb(p.bytes)) : p.name,
                                p.kind === "zirah" ? { icon: lockIcon } : {}))
        return out
    }
    // The whole disk after Install
    readonly property var afterBar: {
        const out = []
        let at = 0
        const size = disk ? disk.size : 1
        const pushFree = (to) => { if (to > at + mib) out.push(piece("free", to - at, "")) }
        for (const k of kept) {
            if (k.start >= room.start + room.size && at <= room.start) {
                pushFree(room.start)
                for (const r of roomPieces(false)) out.push(Object.assign(r, { f: r.f / 100 * room.size / size, label: r.f / 100 * room.size / size > 0.06 ? r.label : "" }))
                at = room.start + room.size
            }
            pushFree(k.start)
            out.push(piece(pieceKind(k.part), k.size, k.size / size > 0.08 && pieceKind(k.part) !== "winBoot" ? nameOf(k.part) : ""))
            at = k.start + k.size
            if (stateOf(k.part) === "smaller") at = k.part.start + windowsTo
        }
        if (at <= room.start && room.size > 0) {
            pushFree(room.start)
            for (const r of roomPieces(false)) out.push(Object.assign(r, { f: r.f / 100 * room.size / size, label: r.f / 100 * room.size / size > 0.06 ? r.label : "" }))
            at = room.start + room.size
        }
        if (size > at + mib) out.push(piece("free", size - at, ""))
        return out
    }

    // ---- what the helper reads ----
    function whole(x) { return Math.floor(x).toFixed(0) }
    function lines() {
        const out = []
        for (const p of parts) if (stateOf(p) === "remove") out.push("remove=" + p.number)
        if (windowsSmaller) out.push("shrink=" + winPart.number + " " + whole(windowsTo))
        out.push("room=" + whole(room.start + room.size / 2))
        out.push("format=" + format)
        if (ownSize) out.push("files=" + whole(files))
        out.push("swap=" + whole(swap))
        for (const p of places) out.push("place=" + p.kind + " " + whole(p.bytes) + " " + p.name.trim())
        return out
    }
}
