.pragma library
.import "CpItems.js" as CpItems

// Settings the search box finds (canvas board Search, "Settings, working in
// place"): every Control Panel page (Control Panel's own list, Items.js,
// built into the shell as CpItems.js) and the switches that work right in
// the box's preview. A switch here changes at once, as in Control Panel;
// anything that needs the administrator's password opens its page instead.
//
// inPlace: what the preview's switch is
//   night    Shell.nightLight          dark     Shell.dark
//   dnd      Notifications.doNotDisturb
//   wifi     Network.powered           bt       Bluetooth.powered
//   motion   Shell.reduceMotion

var inPlace = [
    { id: "night", label: "Night light", detail: "Displays · warmer colours after sunset", page: "displays", where: "Control Panel › Displays",
      words: "night light warm warmer colours colors blue light evening sunset eyes", icon: "displays" },
    { id: "dark", label: "Dark look", detail: "Appearance · every look has one", page: "appearance", where: "Control Panel › Appearance",
      words: "dark night mode theme black look appearance", icon: "appearance" },
    { id: "dnd", label: "Do Not Disturb", detail: "Notifications · quiet banners and sounds", page: "notifications", where: "Control Panel › Notifications",
      words: "do not disturb dnd quiet focus silence notifications night", icon: "notifications" },
    { id: "wifi", label: "Wi-Fi", detail: "Network · on or off", page: "network", where: "Control Panel › Network",
      words: "wifi wi-fi wireless wlan internet network", icon: "network" },
    { id: "bt", label: "Bluetooth", detail: "Bluetooth · on or off", page: "bluetooth", where: "Control Panel › Bluetooth",
      words: "bluetooth headphones pair wireless", icon: "bluetooth" },
    { id: "motion", label: "Reduce motion", detail: "Appearance · fewer animations", page: "appearance", where: "Control Panel › Appearance",
      words: "reduce motion animations animation accessibility", icon: "appearance" },
    // (open: no switch here, its page: turning it on fetches something first)
    { id: "meaning", label: "Search by meaning", detail: "Search · find files and photos in your own words", page: "search", where: "Control Panel › Search",
      words: "meaning own words similar photos pictures albums search find", icon: "search", open: true }
]

// In other languages the words come translated (src/language/words.py reads
// these fields); the English stays on as it.en, for searching in either
function tr(text, meaning) { return text ? (meaning ? qsTranslate("shell", text, meaning) : qsTranslate("shell", text)) : text }
inPlace.forEach(function (it) {
    it.en = { label: it.label, detail: it.detail, words: it.words }
    it.label = tr(it.label)
    it.detail = tr(it.detail)
    it.words = tr(it.words, "help search words")
    it.where = qsTranslate("shell", "Control Panel › %1").arg((CpItems.byId(it.page) || {}).label || it.page)
})

// Not a setting, but found beside them: "Lend this computer…" (the power
// card's row, lendshell.h), which opens the Lend sheet; for a repair, on
// Others with the Repair shop preset
var lend = [
    { id: "lend", label: "Lend this computer…", detail: "Someone else uses it. Your things stay locked away.",
      words: "lend lending lent borrow borrower borrowing guest visitor loan" },
    { id: "repair", label: "Lend this computer…", detail: "For a repair shop: Others, from the Repair shop preset",
      words: "repair repairs repairer technician" }
]
lend.forEach(function (it) {
    it.en = { label: it.label, detail: it.detail, words: it.words }
    it.label = tr(it.label)
    it.detail = tr(it.detail)
    it.words = tr(it.words, "help search words")
})

// The words of a text, as search compares them: with fold (Say.fold, given by
// SearchView) Urdu, Pashto and Arabic words stay words and their letter forms
// match; letters from U+00C0 on are word letters, punctuation splits
var currentFold = null
function words(text) {
    var t = currentFold ? currentFold(text) : text.toLowerCase()
    return t.replace(/[-'’]/g, "").split(/[^0-9a-z\u00C0-\u1FFF\u3040-\uFFEF]+|[\u060C\u061B\u061F\u06D4\u0964\u0965\u3000-\u303F\uFF01-\uFF0F\uFF1A-\uFF20]/)
            .filter(function (w) { return w.length > 0 })
}
// Chinese has no spaces: its words may be inside a longer run
function begins(h, w) { return h.indexOf(w) === 0 || (/[\u3400-\u9fff]/.test(w) && h.indexOf(w) > 0) }

// How well the words match (0: not at all); the label counts most. far: a
// page's longer lines, which a word of a page's name doesn't search, as in
// Control Panel (Items.js): "About" found the weekly report by "A short note
// about last week" (25 Dec 2026)
function score(label, more, want, far) {
    if (!want.length) return 0
    var l = words(label), m = words(more), f = far ? words(far) : []
    var s = 0
    for (var i = 0; i < want.length; ++i) {
        var w = want[i], hit = 0
        for (var j = 0; j < l.length; ++j) if (begins(l[j], w)) { hit = j === 0 ? 30 : 20; break }
        if (!hit) for (var k = 0; k < m.length; ++k) if (begins(m[k], w)) { hit = 6; break }
        if (!hit && f.length && !CpItems.naming(w)) for (var n = 0; n < f.length; ++n) if (begins(f[n], w)) { hit = 6; break }
        if (!hit) return 0
        s += hit
    }
    return s
}

// A switch by its own name, line and words only, a short word (three letters or
// fewer) whole: for a page's whole name typed (Slovenian "O" listed every
// switch, Afrikaans "Oor" Bluetooth by "oorfone")
function byOwn(it, want) {
    var have = words(it.label + " " + it.detail + " " + it.words + " " + it.en.label + " " + it.en.detail + " " + it.en.words)
    return want.every(function (w) { return have.some(function (h) { return w.length < 4 && !/[\u3400-\u9fff]/.test(w) ? h === w : begins(h, w) }) })
}

// Settings for the words typed: in-place switches first, then pages
function find(text, limit, fold) {
    currentFold = fold || null
    var want = words(text)
    if (!want.length) return []
    var out = []
    // A page's whole name typed: only the pages Control Panel lists for it
    var named = CpItems.named(CpItems.words(text))
    for (var i = 0; i < inPlace.length; ++i) {
        var it = inPlace[i]
        if (named && !byOwn(it, want)) continue
        var s = Math.max(score(it.label, it.detail + " " + it.words, want), score(it.en.label, it.en.detail + " " + it.en.words, want))
        if (s > 0) out.push({ kind: "setting", id: it.id, label: it.label, detail: it.detail, page: it.page, where: it.where, inPlace: it.open ? "" : it.id, icon: it.icon, score: s + 4 })
    }
    var pages = CpItems.items.concat(CpItems.parts)     // (parts: pages inside a page)
    for (var p = 0; p < pages.length; ++p) {
        var c = pages[p]
        var e = c.en || {}
        if (named && !CpItems.matches(c, text)) continue
        var t = Math.max(score(c.label, c.desc + " " + (CpItems.keywords[c.id] || c.words || ""), want, c.long || ""),
                         score(e.label || "", (e.desc || "") + " " + (CpItems.keywordsEn[c.id] || e.words || ""), want, e.long || ""))
        if (t > 0) out.push({ kind: "setting", id: c.id, label: c.label, detail: c.desc, page: c.app ? "" : c.id, app: c.app || "",
                              where: qsTranslate("shell", "Control Panel › %1").arg(CpItems.groupName(c.group)), inPlace: "", icon: c.app ? "" : CpItems.iconOf(c.id), score: t })   // (a tile that opens an app shows the app's own icon; the others Control Panel's picture)
    }
    out.sort(function (a, b) { return b.score - a.score })
    return out.slice(0, limit || 4)
}

// The Lend row for the words typed, or null: the repair one when it fits better
function findLend(text, fold) {
    currentFold = fold || null
    var want = words(text)
    if (!want.length) return null
    var best = null
    for (var i = 0; i < lend.length; ++i) {
        var it = lend[i]
        var s = Math.max(score(it.label, it.detail + " " + it.words, want), score(it.en.label, it.en.detail + " " + it.en.words, want))
        if (s <= 0) continue
        // (one of its own words, "lend", "guest", "repair", makes it the top hit; "computer" alone doesn't)
        var own = words(it.words + " " + it.en.words + " " + words(it.label)[0] + " " + words(it.en.label)[0])
        if (want.some(function (w) { return own.some(function (o) { return begins(o, w) }) })) s += 30
        if (!best || s > best.score)
            best = { kind: "lend", id: it.id, start: it.id === "repair" ? "repair" : "", label: it.label, detail: it.detail, score: s }
    }
    return best
}

function count() { return inPlace.length + CpItems.items.length + CpItems.parts.length }
