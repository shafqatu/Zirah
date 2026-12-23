.pragma library
.import Zirah.Ui as Ui

// Security Center › Lending's words and pictures for one lending, from the
// head of its note as zirah-lendd's History() gives it (src/lend/CONTRACT.md,
// "The note"): {id, kind, preset, name, since, back, minutes, apps, devices,
// sticks, stopped, sites, kept, decided, addonsKept, addonsRemoved, spans,
// nothingReached}, counts not lists (a note's own lists are read too).

var brass = "#B7791F"

var icons = {
    key: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01",
    friend: "M8.5 4.5a3.2 3.2 0 1 0 0.01 0 M2.5 20c.6-3.4 2.9-5.2 6-5.2s5.4 1.8 6 5.2 M16 6a2.8 2.8 0 1 0 0.01 0 M15.6 14.9c2.9-.3 5.2 1.3 5.9 4.6",
    person: "M12 4a3.6 3.6 0 1 0 0.01 0 M5 20c.7-4 3.4-6 7-6s6.3 2 7 6",
    child: "M12 5.5a3 3 0 1 0 0.01 0 M7 21l1.2-6.5 M17 21l-1.2-6.5 M8 11.5c1.2 1.3 2.5 2 4 2s2.8-.7 4-2",
    wrench: "M14.5 4.5a4.5 4.5 0 0 0-4.2 6.1L4 16.9 7.1 20l6.3-6.3a4.5 4.5 0 0 0 6.1-4.2l-2.7 2.7-3-.5-.5-3z",
    chevron: "M9 6l6 6-6 6"
}

function repair(h) { return (h.kind || "") === "others" && (h.preset || "") === "repair" }

function kindLabel(h) {
    switch (h.kind || "") {
    case "friend": return qsTr("A friend")
    case "partner": return qsTr("Partner")
    case "child": return qsTr("A child")
    case "others": return repair(h) ? qsTr("Others: repair") : qsTr("Others")
    }
    return ""
}

function iconOf(h) {
    switch (h.kind || "") {
    case "friend": return icons.friend
    case "child": return icons.child
    case "others": return repair(h) ? icons.wrench : icons.person
    }
    return icons.person
}

// A list from C++ (Lend.history's lists are sequences, not JS arrays) or from JS
function isList(v) { return v !== undefined && v !== null && typeof v === "object" && typeof v.length === "number" }

// A list or how many: the note's own list, or the head's count
function count(v) {
    if (v === undefined || v === null) return 0
    if (typeof v === "number") return Math.max(0, Math.round(v))
    if (isList(v)) return v.length
    return 0
}

function apps(h) { return count(h.apps) }
// Sticks and other storage plugged in while it was lent
function sticks(h) {
    if (typeof h.sticks === "number") return h.sticks
    if (isList(h.devices)) return h.devices.filter(function (d) { return (d.kind || "storage") === "storage" }).length
    return count(h.devices)
}
// What the walls stopped (the LAN, the administrator)
function stopped(h) {
    if (typeof h.stopped === "number") return h.stopped
    return count(h.walls)
}
function sites(h) { return count(h.sites) }

function minutesOf(h) {
    if (typeof h.minutes === "number" && h.minutes > 0) return Math.round(h.minutes)
    const since = Number(h.since || 0), back = Number(h.back || 0)
    return back > since && since > 0 ? Math.round((back - since) / 60) : 0
}

// "53 min", "1 hour", "1 h 20 min", "8 days"
function length(m) {
    if (m < 1) return qsTr("less than a minute")
    if (m < 60) return m === 1 ? qsTr("1 min") : qsTr("%1 min").arg(m)
    if (m < 24 * 60) {
        const hrs = Math.floor(m / 60), rest = m % 60
        if (rest === 0) return hrs === 1 ? qsTr("1 hour") : qsTr("%1 hours").arg(hrs)
        return qsTr("%1 h %2 min").arg(hrs).arg(rest)
    }
    const days = Math.max(1, Math.round(m / (24 * 60)))
    return days === 1 ? qsTr("1 day") : qsTr("%1 days").arg(days)
}

function sameDay(a, b) { return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate() }

// "Today", "Yesterday" or "30 Nov"
function dayWord(d, now) {
    if (sameDay(d, now)) return qsTr("Today")
    const y = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)
    if (sameDay(d, y)) return qsTr("Yesterday")
    return Ui.Say.day(d, d.getFullYear() !== now.getFullYear())
}

// "Today 14:05", "12–20 Dec", "30 Nov–2 Dec"
function when(h, now) {
    const since = new Date(Number(h.since || 0) * 1000)
    const back = new Date(Number(h.back || h.since || 0) * 1000)
    now = now || new Date()
    if (!h.since) return ""
    if (sameDay(since, back))
        return qsTr("%1 %2", "a day and a time: Today 14:05").arg(dayWord(since, now)).arg(Ui.Say.clock(since))
    // "12–20 Dec" where the day comes first, "Dec 12–Dec 20" where the month does (src/language: Say.dayStart)
    const from = since.getMonth() === back.getMonth() && since.getFullYear() === back.getFullYear() ? Ui.Say.dayStart(since)
               : Ui.Say.day(since, since.getFullYear() !== back.getFullYear())
    return qsTr("%1–%2", "from one day to another: 12–20 Dec").arg(from).arg(Ui.Say.day(back, back.getFullYear() !== now.getFullYear()))
}

// "Today 14:05 · 53 min"
function line(h, now) {
    const w = when(h, now)
    const m = minutesOf(h)
    return w === "" ? length(m) : w + " · " + length(m)
}

function size(bytes) {
    if (!(bytes > 0)) return ""
    if (bytes >= 1e9) return qsTr("%1 GB").arg((bytes / 1e9).toLocaleString(Qt.locale(), "f", bytes >= 1e10 ? 0 : 1))
    if (bytes >= 1e6) return qsTr("%1 MB").arg(Math.round(bytes / 1e6))
    return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1e3)))
}

// The kept desktop of a Partner's lending, from Lend.kept: {id, name, uid, bytes, since, last}
// (a head says kept: true; the desktop is the one of that name)
function keptOf(h, kept) {
    if ((h.kind || "") !== "partner" || !kept || h.kept === false) return null
    for (let i = 0; i < kept.length; ++i) {
        const k = kept[i]
        if (h.keptId && k.id === h.keptId) return k
    }
    for (let j = 0; j < kept.length; ++j) {
        const k2 = kept[j]
        if (!h.keptId && (k2.name || "").toLowerCase() === (h.name || "").toLowerCase()) return k2
    }
    return null
}

// What it adds up to, on the right of its row: "6 apps · 1 stick · 2 stopped",
// "Desktop kept · 4.1 GB", "2 changes kept · 1 removed", "3 sites · nothing stopped"
function summary(h, kept) {
    const parts = []
    const k = keptOf(h, kept)
    if (k || ((h.kind || "") === "partner" && h.kept === true)) {
        parts.push(qsTr("Desktop kept"))
        if (k && k.bytes > 0) parts.push(size(k.bytes))
        return parts.join(" · ")
    }
    if (repair(h)) {
        const r = h.repair || {}
        let keptN = typeof h.addonsKept === "number" ? h.addonsKept : 0, removed = typeof h.addonsRemoved === "number" ? h.addonsRemoved : 0
        if (isList(r.addons)) {
            keptN = r.addons.filter(function (a) { return a.decided === "keep" }).length
            removed = r.addons.filter(function (a) { return a.decided === "remove" }).length
        }
        keptN += count(r.firmware)
        parts.push(keptN === 0 ? qsTr("No changes kept") : keptN === 1 ? qsTr("1 change kept") : qsTr("%1 changes kept").arg(keptN))
        if (removed > 0) parts.push(removed === 1 ? qsTr("1 removed") : qsTr("%1 removed").arg(removed))
        return parts.join(" · ")
    }
    if ((h.kind || "") === "child") {
        const s = sites(h)
        parts.push(s === 1 ? qsTr("1 site") : qsTr("%1 sites").arg(s))
    } else {
        const a = apps(h)
        parts.push(a === 0 ? qsTr("No apps") : a === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(a))
    }
    const st = sticks(h)
    if (st > 0) parts.push(st === 1 ? qsTr("1 stick") : qsTr("%1 sticks").arg(st))
    const n = stopped(h)
    parts.push(n === 0 ? qsTr("nothing stopped") : qsTr("%1 stopped", "tries the walls stopped").arg(n))
    return parts.join(" · ")
}

// When it was used, as parts of the lending's own time (0…1): the head's
// spans, else the internet's, else each app's
function spans(h) {
    const since = Number(h.since || 0), back = Number(h.back || 0)
    const whole = back - since
    if (!(since > 0) || !(whole > 0)) return []
    let raw = []
    if (isList(h.spans)) raw = h.spans
    else if (h.internet && isList(h.internet.spans) && h.internet.spans.length) raw = h.internet.spans
    else if (isList(h.apps)) raw = h.apps.map(function (a) { return [a.from, a.to] })
    const out = []
    for (let i = 0; i < raw.length && out.length < 16; ++i) {
        const s = raw[i]
        const a = isList(s) ? Number(s[0]) : Number(s.from), b = isList(s) ? Number(s[1]) : Number(s.to)
        if (!(a > 0) || !(b >= a)) continue
        out.push({ a: Math.max(0, Math.min(1, (a - since) / whole)), b: Math.max(0, Math.min(1, (b - since) / whole)) })
    }
    return out
}
