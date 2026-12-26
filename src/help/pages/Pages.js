.pragma library
.import "PagesStart.js" as Start
.import "PagesFiles.js" as Files
.import "PagesApps.js" as Apps
.import "PagesNet.js" as Net
.import "PagesLook.js" as Look
.import "PagesMedia.js" as Media
.import "PagesSafe.js" as Safe
.import "PagesFix.js" as Fix

// Zirah Help's pages, one list for everything that uses them: the Help app
// (src/help/app), the professor's card in the top bar (ProfessorPanel.qml),
// "Show me on my screen" and Files' guide (src/shell/guide.h). One question a
// page, three steps at most, each with a picture of the place. Keep every
// line true when the thing it describes changes: src/help/tests/check.mjs
// looks each label up in the program it belongs to.
//
// A page, in Pages<Topic>.js:
//   id     short name, never changed ("phone-file")
//   q      the question, as the list shows it: a thing to do ("Send a file to a phone")
//   words  how else people ask for it, without q's own words
//   sure   words that mean this page even among others nobody knows ("install spotify")
//   steps  [{ t: what to do, at: the place }]; a step without "at" keeps the picture before it
//   note   one thing worth knowing
//   say    all of it in one line, for his card
//   open   what the card's button opens: { page } a Control Panel page · { app } ·
//          { panel } one of the top bar's panels · { search: true } · null
//   label  the button's words, "" without one
//   about  what F1 and the question marks show this page for: app ids
//          ("org.zirah.Files") and Control Panel pages ("page:displays")
//   also   ids of two pages to see too
//
// A place ("at") is what the picture shows and what his pen goes around:
//   { bar: "start" | "over" | "signs" | "clock" | "face" | "power" }
//   { dock: "org.zirah.Store" | "trash" | "all" }
//   { start: "disk", hit: "Disks", icon: "org.zirah.DiskUsage" }   the start menu, those letters typed
//   { quick: "Cast" }                     a switch in the quick panel, by its label
//   { cp: "displays" }                    a tile on Control Panel's first page, by its id (Items.js)
//   { page: "displays", rows: [[title, line under it, control]…], n: 0, find: ["Bigger"] }
//          a Control Panel page. rows: up to four for the picture; control: "sw" a switch that's
//          off, "on" one that's on, "" nothing, else a button's words. n: the row that's marked.
//          find: the words on the real thing, as the page's QML has them, most exact first.
//   { files: "menu", item: "Rename…", on: "doc" | "pic" | "tab" | "exe" | "dir" | "room" }
//          Files with the menu open on a letter, a picture, a table, a program, a folder or an empty place
//   { files: "item", on: "exe" }          a file in Files
//   { files: "trash", item: "Put Back" }  the Trash with a file's menu open
//   { files: "side", item: "Trash" }      a place in Files' sidebar
//   { files: "tool", item: "Search" }     something in Files' toolbar
//   { app: "org.zirah.Notes", tools: ["Format", "Export"], n: 1, find: ["Export"], body: "text" }
//          an app's window: up to five things from its toolbar and what's under it: "text", "list",
//          "grid", "table", "picture", "page", "calendar", "chat", "blank"; or rows and n as a page has
//   { over: "Notes" }                     all windows side by side, one marked
//   { snap: "left" }                      a window taken to the screen's edge
//   { keys: ["Super", "V"] }              keys pressed together

var topics = [
    { id: "start", name: "Getting around", line: "Menus, windows, shortcuts", icon: "allapps", pages: Start.pages },
    { id: "files", name: "Files and folders", line: "Find, send, undo, back up", icon: "org.zirah.Files", pages: Files.pages },
    { id: "apps", name: "Apps", line: "Add, remove, Windows programs", icon: "org.zirah.Store", pages: Apps.pages },
    { id: "net", name: "Internet and devices", line: "Wi-Fi, printers, phones", icon: "cp:network", pages: Net.pages },
    { id: "look", name: "Screen and comfort", line: "Text size, looks, quiet time", icon: "cp:appearance", pages: Look.pages },
    { id: "media", name: "Pictures and sound", line: "Screenshots, recording, speakers", icon: "org.zirah.Pictures", pages: Media.pages },
    { id: "safe", name: "Passwords and people", line: "Accounts, locking, sharing", icon: "cp:security", pages: Safe.pages },
    { id: "fix", name: "When something’s wrong", line: "Stuck apps, updates, going back", icon: "cp:updates", pages: Fix.pages }
]

// Help's first page offers these before anything is typed
var starters = ["install", "phone-file", "bigger", "lost", "keys"]
// …and "Your first day": what someone new to Zirah sets up first, in this order
var firstDay = { name: "Your first day", pages: ["wifi", "backup", "passwords", "install", "theme", "phone", "update", "keys"] }

// In Urdu or Pashto a page reads in that language: the program's translation
// has every page's words (src/language/translations/<lang>/help.json, made by
// scripts/translations.py from these files), as it has its other texts. The
// words on the real things (a place's hit, item, quick, rows, tools, find)
// stay in English here: the pictures show them as the program does
// (Picture.qml) and the guide looks for both (src/common/helpmark.h). The
// English stays on as p.en, for searching in either.
var searchWords = "help search words"
function tr(text, meaning) { return text ? (meaning ? qsTranslate("help", text, meaning) : qsTranslate("help", text)) : text }
function translate(p) {
    p.en = { q: p.q, words: p.words, sure: p.sure || "", say: p.say, note: p.note }
    p.q = tr(p.q)
    p.words = tr(p.words, searchWords)
    if (p.sure) p.sure = tr(p.sure, searchWords)
    p.note = tr(p.note)
    p.say = tr(p.say)
    p.label = tr(p.label)
    p.steps.forEach(function (st) { st.t = tr(st.t) })
}
topics.forEach(function (tp) { tp.name = tr(tp.name); tp.line = tr(tp.line) })
firstDay.name = tr(firstDay.name)

var list = []
var index = {}
topics.forEach(function (tp) { tp.pages.forEach(function (p) { p.topic = tp.id; translate(p); list.push(p); index[p.id] = p }) })

function byId(id) { return index[id] || null }
/** The pages of "Your first day", in order. */
function firstDayPages() { return firstDay.pages.map(byId).filter(Boolean) }
function topic(id) { for (var i = 0; i < topics.length; ++i) if (topics[i].id === id) return topics[i]; return null }
/** The pages about an app ("org.zirah.Files") or a Control Panel page ("page:displays"), the most about it first. */
function about(what) {
    what = String(what)
    if (what.indexOf("page:") === 0) what = what.split("/")[0]
    return list.map(function (p) { return { p: p, at: (p.about || []).indexOf(what) } })
               .filter(function (x) { return x.at >= 0 })
               .sort(function (a, b) { return a.at - b.at }).map(function (x) { return x.p })
}
/** The steps "Show me on my screen" can point at (a place, not keys). */
function shown(p) { return p.steps.map(function (s, i) { return s.at && !s.at.keys ? i : -1 }).filter(function (i) { return i >= 0 }) }

// ---- finding a page in plain words ----
// Letters as search compares them (src/common/textfold.h does the same for
// Search, Files, Notes and Mail): no accents or vowel marks, and Arabic's and
// Pashto's forms of a letter the same as Urdu's (ي ى ئ → ی, ك → ک, ه ة ۀ → ہ, ګ → گ)
var sameLetter = { "\u0649": "\u06CC", "\u064A": "\u06CC", "\u0643": "\u06A9", "\u0647": "\u06C1", "\u0629": "\u06C1",
                   "\u06C0": "\u06C1", "\u06C2": "\u06C1", "\u06C3": "\u06C1", "\u06D5": "\u06C1", "\u06AB": "\u06AF",
                   "\u0671": "\u0627", "\u0672": "\u0627", "\u0673": "\u0627" }
function fold(text) {
    return String(text).normalize("NFKD").toLowerCase()
        .replace(/[\u0300-\u036F\u0610-\u061A\u064B-\u065F\u0670\u06D6-\u06ED\u0640\u061C\u200B-\u200F\u202A-\u202E\u2066-\u2069\uFEFF]/g, "")
        .replace(/[\u0649\u064A\u0643\u0647\u0629\u06C0\u06C2\u06C3\u06D5\u06AB\u0671-\u0673]/g, function (c) { return sameLetter[c] })
        .replace(/[\u0660-\u0669]/g, function (d) { return String.fromCharCode(d.charCodeAt(0) - 0x0660 + 48) })
        .replace(/[\u06F0-\u06F9]/g, function (d) { return String.fromCharCode(d.charCodeAt(0) - 0x06F0 + 48) })
}
function words(text) {
    return fold(text).replace(/wi-fi/g, "wifi").replace(/e-?mail/g, "mail").replace(/[’']/g, "")
        .split(/[^0-9a-z\u00C0-\u1FFF\u3040-\uFFEF]+|[\u060C\u061B\u061F\u06D4]/).filter(function (w) { return w.length > 0 })
}
// Words that don't say what's wanted: English, Urdu ("میں کیسے … کروں؟"), Pashto ("زۀ څنګه … کړم؟")
var small = words("a an the my me i you your it its is are be do does did how to can could would should will what whats where when why which who " +
                  "on in of for from with at by and or this that these please want need like help into about so if am t s get make " +
                  "میں مجھے میرا میری میرے آپ کیسے کیا کہاں کب کیوں کون کو کی کا کے ہے ہیں ہو سے پر اور یا یہ وہ اس ان کریں کروں کرنا کرتے سکتا سکتی چاہیے " +
                  "زۀ ما زما زمونږ تاسو څنګه څۀ چرته کله ولې څوک د په ته کې او يا دا هغه کړم کړئ کول شي غواړم")
function meant(text) {
    var all = words(text), w = all.filter(function (x) { return small.indexOf(x) < 0 })
    return w.length ? w : all
}
// The word begins with what's typed, or is nearly it ("printing", "printer")
function near(have, typed) {
    if (have === typed) return 1
    if (have.indexOf(typed) === 0) return 0.9
    return typed.length > 4 && have.length > 3 && typed.indexOf(have.slice(0, Math.max(4, have.length - 2))) === 0 ? 0.4 : 0
}
var known = null
function wordsOf(p) {
    var e = p.en || {}, two = e.q !== undefined && e.q !== p.q
    return { q: words(p.q).concat(two ? words(e.q) : []), w: words(p.words).concat(two ? words(e.words) : []),
             s: words(p.say).concat(words(p.note)), k: words(p.sure || "").concat(two ? words(e.sure) : []) }
}
/** Pages for what's typed, the best first, at most `limit` (7). */
function find(text, limit) {
    var want = meant(text)
    if (!want.length) return []
    if (!known) known = list.map(wordsOf)
    var hit = want.map(function (x) {
        return known.map(function (k) {
            function m(l) { return l.reduce(function (n, y) { return Math.max(n, near(y, x)) }, 0) }
            return Math.max(2 * m(k.q), 1.4 * m(k.w), 0.5 * m(k.s)) + (k.k.indexOf(x) >= 0 ? 1 : 0)
        })
    })
    // A word few pages have says more
    var rare = hit.map(function (r) { return 1 / Math.sqrt(Math.max(1, r.filter(Boolean).length)) })
    var out = []
    for (var i = 0; i < list.length; ++i) {
        var n = 0, s = 0
        for (var j = 0; j < want.length; ++j) if (hit[j][i]) { ++n; s += hit[j][i] * rare[j] }
        if (n / want.length >= 0.5) out.push({ p: list[i], s: s * (0.6 + 0.4 * n / want.length) - i * 1e-6 })
    }
    return out.sort(function (a, b) { return b.s - a.s }).slice(0, limit || 7).map(function (x) { return x.p })
}
