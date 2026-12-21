.pragma library
.import "SearchSettings.js" as Settings
.import "CpItems.js" as CpItems
.import "help/Pages.js" as Pages

// What the professor knows by heart (ProfessorPanel.qml): the pages of Zirah
// Help (src/help/pages, where each is written once), in one line to do (say),
// one line worth knowing (note), and a button that opens the place (open).
// They are answered at once, with the built-in assistant on or off; it gets
// the questions these don't cover.

// The ones on his card before anything is typed
var first = ["install", "printer", "phone-file", "bigger"]
var list = Pages.list

// Small words, left out of a question: English's, and the person's language's (as its translator lists them)
var small = ("a an the my me i you your it its is are be do does did how to can could would should will what whats where when why which who " +
             "on in of for from with at by and or this that these please want need like help into about out so if am not t s " +
             qsTranslate("help", "a an the my me i you your it its is are am be do does did how to can could would should will what where when why which who on in of for from with at by and or this that these please want need like help into about out so if not",
                         "small words to leave out of a question, as people type them, with spaces between")).toLowerCase().split(/\s+/)

// Words in any script (Urdu, Hindi, Arabic, Chinese questions too): split at spaces and punctuation, the
// person's own (، ؟ ۔ । 。) included, not at letters outside a to z
function words(text) {
    return String(text).toLowerCase().replace(/wi-fi/g, "wifi").replace(/[’']/g, "")
        .split(/[\s!-\/:-@\[-`{-~\u00a0-\u00bf\u2010-\u205e\u060c\u061b\u061f\u066a-\u066d\u06d4\u0964\u0965\u3000-\u303f\uff01-\uff0f\uff1a-\uff20]+/)
        .filter(function (w) { return w.length > 0 })
        // Chinese has no spaces: its runs go by two characters at a time ("连接打印机": 连接 接打 打印 印机)
        .reduce(function (all, w) {
            if (!/[\u3400-\u9fff]/.test(w)) { all.push(w); return all }
            // (its small words, 如何 吗 的…, come out first, so none joins the next character)
            for (var k = 0; k < smallChinese.length; ++k) w = w.split(smallChinese[k]).join(" ")
            w.split(" ").forEach(function (run) {
                if (run.length <= 2) { if (run) all.push(run); return }
                for (var i = 0; i + 2 <= run.length; ++i) all.push(run.slice(i, i + 2))
            })
            return all
        }, [])
}
var smallChinese = small.filter(function (w) { return /[\u3400-\u9fff]/.test(w) }).sort(function (a, b) { return b.length - a.length })
function content(text) { return words(text).filter(function (w) { return small.indexOf(w) < 0 }) }

// "printing" and "printer" both mean print: the same beginning is enough for longer words
function same(a, b) {
    if (a === b) return true
    if (a.length < 4 || b.length < 4) return false
    var n = Math.min(a.length, b.length)
    if (a.slice(0, n) === b.slice(0, n)) return true
    var k = Math.max(5, n - 2)
    return n >= 5 && a.slice(0, k) === b.slice(0, k)
}

// The how-to a question is about, or null. Most of the question's own words
// have to be among the how-to's: a question about something else goes to the
// assistant rather than to a near miss.
function answer(question) {
    var want = content(question)
    if (!want.length) return null
    var best = null, score = 0
    for (var i = 0; i < list.length; ++i) {
        // In the person's language, or in English (p.en: Pages.js), whichever they type in
        var en = list[i].en || {}
        var have = content(list[i].q).concat(en.q && en.q !== list[i].q ? content(en.q) : [])
        var also = words(list[i].words).concat(en.words && en.words !== list[i].words ? words(en.words) : []), s = 0, hit = 0
        for (var j = 0; j < want.length; ++j) {
            var w = want[j]
            if (have.indexOf(w) >= 0) { s += 1.5; ++hit }
            else if (have.some(function (h) { return same(w, h) })) { s += 1.3; ++hit }
            else if (also.some(function (h) { return same(w, h) })) { s += 1; ++hit }
        }
        var share = hit / want.length
        if (share < 0.7 || (hit < 2 && want.length > 1)) continue
        // (one word alone is a question too: "printer")
        s = s * share - content(list[i].q).length * 0.01
        if (s > score) { score = s; best = list[i] }
    }
    if (best) return best
    // A word that settles it ("reboot"). Translated, these are often phrases with a little word
    // ("starta om", "skriv ut", "neu starten") whose pieces mean other things alone ("skriv", write):
    // a phrase counts only whole, its words next to each other in the question
    var said = words(question)
    for (var k = 0; k < list.length; ++k) {
        var p = list[k], e = p.en || {}
        var english = words(e.sure !== undefined ? e.sure : (p.sure || ""))
        if (english.some(function (h) { return want.indexOf(h) >= 0 })) return p
        if (e.sure === undefined || e.sure === p.sure) continue
        if (phrases(p.sure || "").some(function (ph) { return inOrder(said, ph) })) return p
    }
    return null
}

// "omstart starta om" → [["omstart"], ["starta", "om"]]: a little word (three letters or
// fewer) belongs to the word before it, or to the next when it comes first ("neu starten");
// little words alone, and Latin words under four letters, settle nothing
function phrases(text) {
    var out = [], lead = []
    words(text).forEach(function (w) {
        var little = w.length <= 3 && !/[\u3400-\u9fff]/.test(w)
        if (little && out.length) out[out.length - 1].push(w)
        else if (little) lead.push(w)
        else { out.push(lead.concat([w])); lead = [] }
    })
    return out
}
function inOrder(said, ph) {
    for (var i = 0; i + ph.length <= said.length; ++i) {
        var all = true
        for (var j = 0; j < ph.length && all; ++j) all = said[i + j] === ph[j]
        if (all) return true
    }
    return false
}

function byId(id) { return Pages.byId(id) }
function starters() { return first.map(byId).filter(Boolean) }
// Has a place he can ring on the screen ("Show me")
function canShow(p) { return !!p && p.steps !== undefined && Pages.shown(p).length > 0 }

// A Control Panel page for the words, when nothing else answers, with what it's for
function page(question) {
    var p = nearest(question)
    if (!p) return null
    var it = p.inPlace ? null : CpItems.byId(p.id) || CpItems.parts.filter(function (o) { return o.id === p.id })[0]
    return { label: p.label, page: p.page, app: p.app, detail: it && it.long ? it.long : p.detail }
}
function nearest(question) {
    var all = Settings.find(content(question).join(" "), 1)
    if (all.length) return all[0]
    // Else the page that knows most of the words (one of them in its name, or not)
    var want = content(question), best = null, top = 0
    for (var i = 0; i < want.length; ++i) {
        if (want[i].length < 4) continue
        var found = Settings.find(want[i], 3)
        for (var j = 0; j < found.length; ++j) {
            var f = found[j], named = f.score >= 20
            if (!named && f.inPlace) continue
            var hits = want.filter(function (w) { return Settings.find(w, 12).some(function (g) { return g.id === f.id }) }).length
            // More than half the words, named or not: one word that begins a
            // page's name is too little ("skriv", write, begins Swedish
            // "skrivare", printers), and so are half ("skriv en kort dikt":
            // "skriva" and "kortkommandon" are Keyboard's)
            if (hits * 2 <= want.length) continue
            if (f.score + hits * 10 > top) { top = f.score + hits * 10; best = f }
        }
    }
    return best
}
