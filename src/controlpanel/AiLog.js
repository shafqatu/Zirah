.pragma library

// Reading the AI service's log (Ai.loadLog → logLoaded, newest first) into
// rows for Security Center and its AI log: what kind of thing was handed to
// the assistant, from where, how big, which model answered and which
// suggestion was used. Never the words: the log has none.
//
// Entries: answers {t, uid, who, source, kind: typed|text|file|security,
// purpose, handed[{kind, label, size}], chars, model, ms, suggestions,
// stopped, ref}, failures {…, failed, ref}, the computer's events {event:
// on|off|use|remove|download|installed|mismatch, model; memory with gb, the
// memory the AI may use, 0 for Automatic, 0.9.11}, and suggestions used
// {used, ref}. Zirah AI in Zirah Office logs kind "office" with its task
// (write, rewrite:shorten, document, formula, explain, slides), retry 1 for a
// second try after Zirah's own check, and what became of it as "used" (kept,
// undone, copied, inserted, not written, made, commented, tried again).

var kinds = ["typed", "text", "file", "security", "office", "workflows"]

function kindLabel(k) {
    return ({ typed: qsTr("Typed"), text: qsTr("Selected text"), file: qsTr("A file"), security: qsTr("Security question"), change: qsTr("A change"),
              office: qsTr("In a document"), workflows: qsTr("In a workflow") })[k] || k
}
function kindPlural(k) {
    return ({ typed: qsTr("Typed"), text: qsTr("Selected text"), file: qsTr("Files"), security: qsTr("Security questions"), office: qsTr("Zirah Office"), workflows: qsTr("Zirah Workflows") })[k] || k
}

// Where it came from, as an FxIcon
function iconFor(source) {
    const s = (source || "").toLowerCase()
    const known = { "ask professor": "ai", "ask zirah": "ai", "ai assistant": "ai", "notes": "notes", "mail": "mail", "security": "security", "files": "files",
                    "terminal": "terminal", "control panel": "controlpanel", "zirah pdf": "reader", "zirah reader": "reader", "pdf": "reader", "pictures": "pictures",
                    "zirah pictures": "pictures", "calculator": "calculator", "passwords": "passwords", "network monitor": "netmonitor",
                    "zirah office": "office", "zirah workflows": "workflows" }
    return known[s] || ""
}

function initials(name) {
    return (name || "?").split(/\s+/).filter((x) => x).slice(0, 2).map((x) => x[0].toUpperCase()).join("")
}

function isAnswer(e) { return !!e.kind && !e.event && e.used === undefined }

function modelName(models, id) {
    for (const m of models || []) if (m.id === id) return m.name
    return id || ""
}

// What was handed, and how big: "214 characters", "packing-list.txt · 3 KB · read once"
// Zirah Office's tasks in words
function officeTask(t) {
    const s = t || ""
    if (s.indexOf("rewrite:translate") === 0) return qsTr("Translate")
    if (s.indexOf("rewrite-box:") === 0) return qsTr("Rewrite a slide's box")
    if (s.indexOf("rewrite:") === 0) return qsTr("Rewrite · %1").arg(({ shorten: qsTr("shorten"), plainer: qsTr("plainer"), friendlier: qsTr("friendlier"),
                                                                          formal: qsTr("more formal"), spelling: qsTr("spelling"), custom: qsTr("as asked") })[s.slice(8)] || s.slice(8))
    return ({ write: qsTr("Write at the cursor"), document: qsTr("Whole document"), "document-part": qsTr("Whole document, a part"),
              "document-followup": qsTr("Follow-up question"), formula: qsTr("Formula"), explain: qsTr("Explain a formula"),
              slides: qsTr("Slides from an outline"), sheet: qsTr("Ask about a sheet"), presentation: qsTr("Whole presentation") })[s] || qsTr("In a document")
}

function whatOf(e, bytes) {
    const h = e.handed || []
    if (e.kind === "office") {
        // The task, then each thing handed with its size (characters, cells, bytes): never the words
        const parts = h.map((x) => x.kind === "document" ? bytes(x.size || 0)
                                 : x.kind === "cells" ? (x.size === 1 ? qsTr("1 cell") : qsTr("%1 cells").arg(x.size || 0))
                                 : x.kind === "text" ? (x.size === 1 ? qsTr("1 word") : qsTr("%1 words").arg(x.size || 0))
                                 : x.kind === "choice" ? ""
                                 : qsTr("%1 characters").arg(Number(x.size || 0).toLocaleString(Qt.locale(), "f", 0))).filter((x) => x)
        // (a second try after Zirah's own check found the first answer wrong)
        return [officeTask(e.task)].concat(e.retry ? [qsTr("second try")] : []).concat(parts).join(" · ")
    }
    const first = h[0] || {}
    let what = ""
    if (e.kind === "security") what = first.label || qsTr("A question about a request")
    else if (e.kind === "file") what = [first.label || qsTr("a file"), bytes(first.size || 0), qsTr("read once")].join(" · ")
    else if (e.kind === "text") { const n = first.size || e.chars || 0; what = n === 1 ? qsTr("1 character") : qsTr("%1 characters").arg(Number(n).toLocaleString(Qt.locale(), "f", 0)) }
    else { const n = e.chars || 0; what = n === 1 ? qsTr("1 character") : qsTr("%1 characters").arg(Number(n).toLocaleString(Qt.locale(), "f", 0)) }
    if (h.length > 1) what += " " + qsTr("and %1 more").arg(h.length - 1)
    return what
}

// The model that answered, and how long it took
function answerOf(e, models) {
    if (e.failed) return qsTr("no answer: %1").arg(e.failed)
    const secs = ((e.ms || 0) / 1000).toLocaleString(Qt.locale(), "f", 1)
    if (e.stopped) return qsTr("%1, stopped after %2 s").arg(modelName(models, e.model)).arg(secs)
    return qsTr("%1, %2 s").arg(modelName(models, e.model)).arg(secs)
}

function eventWords(list, models) {
    // list: one model's events close together, oldest first
    const name = modelName(models, list[0].model)
    const has = (x) => list.some((e) => e.event === x)
    const mem = list.find((e) => e.event === "memory")
    if (mem) return mem.gb > 0 ? qsTr("Memory for the AI set to %1").arg((Math.round(mem.gb * 10) / 10).toLocaleString(Qt.locale(), "f", mem.gb % 1 === 0 ? 0 : 1) + " GB")
                               : qsTr("Memory for the AI set to Automatic")
    const parts = []
    if (has("installed")) parts.push(qsTr("downloaded, fingerprint matched"))
    else if (has("download")) parts.push(qsTr("download started"))
    if (has("mismatch")) parts.push(qsTr("downloaded, but its fingerprint didn’t match, so it was deleted"))
    if (has("use")) parts.push(qsTr("made the one in use"))
    if (has("remove")) parts.push(qsTr("removed"))
    if (has("on")) return qsTr("Turned on")
    if (has("off")) return qsTr("Turned off")
    return name + " " + parts.join(", ")
}

// Rows, newest first: {head: false, t, kind, where, icon, what, answer, sugg, who, uid, failed}
function rows(entries, models, bytes) {
    // Newest first (a suggestion used comes before the answer it belongs to)
    entries = (entries || []).slice().sort((a, b) => (b.t || 0) - (a.t || 0))
    // Suggestions used, by the answer they belong to; without a ref, the
    // next older answer by the same person that offered some
    const usedByRef = {}
    for (const e of entries) if (e.used !== undefined && e.ref) (usedByRef[e.ref] = usedByRef[e.ref] || []).push(e.used)
    const loose = {}
    const out = []
    let events = null
    function flushEvents() {
        if (!events) return
        const oldestFirst = events.list.slice().reverse()
        const on = events.list.find((e) => e.event === "on" || e.event === "off")
        const who = events.list.find((e) => (e.uid || 0) !== 0) || events.list[0]
        out.push({ head: false, t: events.list[0].t, kind: "change", where: qsTr("Professor"), icon: "ai",
                   what: on && !events.list[0].model ? (on.event === "on" ? qsTr("Turned on") : qsTr("Turned off")) : eventWords(oldestFirst, models),
                   answer: "", sugg: "", who: who.uid === 0 ? qsTr("Zirah") : (who.who || ""), uid: who.uid || 0, failed: false })
        events = null
    }
    for (const e of entries) {
        if (e.used !== undefined) {
            if (!e.ref) (loose[e.uid] = loose[e.uid] || []).push(e.used)
            continue
        }
        if (e.event) {
            const key = (e.event === "on" || e.event === "off" || e.event === "memory") ? e.event + e.t : (e.model || "")
            if (events && events.key === key && events.list[events.list.length - 1].t - e.t < 900) { events.list.push(e); continue }
            flushEvents()
            events = { key: key, list: [e] }
            continue
        }
        flushEvents()
        if (!isAnswer(e)) continue
        let used = usedByRef[e.ref] || []
        if (!used.length && (e.suggestions || 0) > 0 && loose[e.uid] && loose[e.uid].length) used = [loose[e.uid].shift()]
        const n = e.suggestions || 0
        const sugg = e.failed ? ""
                   : e.kind === "office" ? (used.length ? qsTr("Then: %1").arg(used.join(", ")) : qsTr("Then: nothing yet"))
                   : e.purpose === "explain" ? qsTr("Explanations have none")
                   : n === 0 ? qsTr("None offered")
                   : (n === 1 ? qsTr("1 offered") : qsTr("%1 offered").arg(n)) + " · " + (used.length ? qsTr("used %1").arg(used.join(", ")) : qsTr("none used"))
        out.push({ head: false, t: e.t, kind: kinds.indexOf(e.kind) >= 0 ? e.kind : "typed", where: e.source === "Ask Zirah" ? "Ask Professor" : e.source || qsTr("Somewhere"), icon: iconFor(e.source),
                   what: whatOf(e, bytes), answer: answerOf(e, models), sugg: sugg, who: e.who || "", uid: e.uid || 0, failed: !!e.failed })
    }
    flushEvents()
    return out
}

// The same rows with a heading before each day
function withDays(list) {
    const out = []
    let last = ""
    const today = new Date(); today.setHours(0, 0, 0, 0)
    for (const r of list) {
        const d = new Date(r.t * 1000)
        const key = d.toDateString()
        if (key !== last) {
            last = key
            const day = new Date(d); day.setHours(0, 0, 0, 0)
            const ago = Math.round((today - day) / 86400000)
            const words = d.toLocaleDateString(Qt.locale(), "dddd d MMMM")
            out.push({ head: true, day: ago === 0 ? qsTr("Today, %1").arg(words) : ago === 1 ? qsTr("Yesterday, %1").arg(words) : words })
        }
        out.push(r)
    }
    return out
}

// The last seven days by kind: [{day, today, counts: {typed, text, file, security}}], oldest first
function week(list) {
    const out = []
    const today = new Date(); today.setHours(0, 0, 0, 0)
    for (let i = 6; i >= 0; --i) {
        const d = new Date(today.getTime() - i * 86400000)
        out.push({ day: i === 0 ? qsTr("Today") : d.toLocaleDateString(Qt.locale(), "ddd"), today: i === 0, start: d.getTime() / 1000,
                   counts: { typed: 0, text: 0, file: 0, security: 0, office: 0, workflows: 0 } })
    }
    for (const r of list) {
        if (r.kind === "change") continue
        for (let i = out.length - 1; i >= 0; --i)
            if (r.t >= out[i].start) { if (r.t < out[i].start + 86400 && out[i].counts[r.kind] !== undefined) out[i].counts[r.kind] += 1; break }
    }
    return out
}

function when(t) {
    const d = new Date(t * 1000)
    return d.toLocaleTimeString(Qt.locale(), "HH:mm")
}
