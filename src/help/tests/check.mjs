// Checks Zirah Help's pages (src/help/pages): the form of every page, and
// that the words it tells people to press are really in the program.
//
//   node src/help/tests/check.mjs [Topic…]      all topics without names ("Start Files")
//   node src/help/tests/check.mjs --find "words"   what Help's search answers
import fs from "node:fs"
import path from "node:path"
import { fileURLToPath } from "node:url"

const src = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..")
const pagesDir = path.join(src, "help/pages")
const files = { Start: 20, Files: 23, Apps: 25, Net: 26, Look: 22, Media: 13, Safe: 35, Fix: 16 }
const read = f => fs.readFileSync(f, "utf8")
// A QML library read as plain JavaScript: .import lines become arguments
function lib(file, give = {}, out = "pages") {
    if (!fs.existsSync(file)) return out === "pages" ? { pages: [] } : {}
    const text = read(file).replace(/^\.(pragma|import).*$/gm, "")
    return new Function(...Object.keys(give), text + `\nreturn {${out}}`)(...Object.values(give))
}
// Outside Qt there's no translation: the pages stay in English
globalThis.qsTranslate = (context, text) => text
const topicLibs = {}
for (const k of Object.keys(files)) topicLibs[k] = lib(path.join(pagesDir, `Pages${k}.js`))
const Pages = lib(path.join(pagesDir, "Pages.js"), topicLibs, "topics, starters, firstDay, list, byId, topic, about, shown, find")
const Items = lib(path.join(src, "controlpanel/Items.js"), {}, "items")

const args = process.argv.slice(2)
if (args[0] === "--find") {
    for (const q of args.slice(1)) console.log(q.padEnd(34), "→", Pages.find(q, 4).map(p => p.q).join(" · ") || "nothing")
    process.exit(0)
}

let bad = 0
const say = (p, why) => { ++bad; console.log(`${p.id || "?"}: ${why}`) }

// Where a program's words are
const folders = { "org.zirah.ControlPanel": ["controlpanel", "common"], "org.zirah.Audio": ["audio"], "org.zirah.NetworkMonitor": ["netmonitor"], "org.zirah.Ask": ["ask"],
                  "org.zirah.Clocks": ["clocks"], "org.zirah.Dictionary": ["dictionary"], "org.zirah.Reader": ["reader", "common/print"], "org.zirah.Screenshot": ["screenshot"] }
const appFolder = id => folders[id] || [id.replace("org.zirah.", "").toLowerCase()]
const cache = {}
function textOf(dirs) {
    const key = dirs.join()
    if (cache[key]) return cache[key]
    let all = ""
    const walk = d => { for (const e of fs.readdirSync(d, { withFileTypes: true })) {
        const f = path.join(d, e.name)
        if (e.isDirectory()) { if (e.name !== "tests") walk(f) }
        else if (/\.(qml|js|cpp|h)$/.test(e.name)) all += read(f) + "\n"
    } }
    for (const d of dirs) if (fs.existsSync(path.join(src, d))) walk(path.join(src, d))
    const plain = s => s.replace(/\\u2026/g, "…").replace(/[’']/g, "'")
    return cache[key] = plain(all)
}
const has = (dirs, label) => textOf(dirs).includes('"' + label.replace(/[’']/g, "'") + '"') || textOf(dirs).includes('"' + label.replace(/[’']/g, "'"))
const apps = new Set()
const walkDesktop = d => { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const f = path.join(d, e.name)
    if (e.isDirectory()) walkDesktop(f); else if (/^org\.zirah\..*\.desktop$/.test(e.name)) apps.add(e.name.replace(".desktop", "")) } }
walkDesktop(src)
const cpIds = new Set(Items.items.map(i => i.id))
const panels = new Set([...read(path.join(src, "shell/MainParts.qml")).matchAll(/name: "(\w+)"/g)].map(m => m[1]))

const ids = new Set()
const only = args.length ? args : Object.keys(files)
for (const p of Pages.list) { if (ids.has(p.id)) say(p, "the id is used twice"); ids.add(p.id) }
const questions = new Map()
for (const k of only) {
    const list = topicLibs[k].pages
    if (list.length !== files[k]) { ++bad; console.log(`Pages${k}.js has ${list.length} pages, not ${files[k]}`) }
    for (const p of list) {
        for (const f of ["id", "q", "words", "note", "say"]) if (typeof p[f] !== "string" || !p[f].trim()) say(p, `no ${f}`)
        if (!/^[a-z][a-z0-9-]*$/.test(p.id || "")) say(p, "id: small letters, digits and hyphens")
        if (questions.has(p.q)) say(p, `same question as ${questions.get(p.q)}`)
        questions.set(p.q, p.id)
        const text = [p.q, p.note, p.say, ...(p.steps || []).map(s => s.t)].join(" ")
        if (/[—–]/.test(text)) say(p, "has a dash: write two sentences or a comma")
        if (/'/.test(text)) say(p, "has a straight apostrophe: ’")
        if (/\b(simply|just click|please|easily|seamless)\b/i.test(text)) say(p, "filler words")
        if ((p.q || "").length > 46) say(p, "q is longer than 46 letters")
        if ((p.note || "").length > 120) say(p, "note is longer than 120 letters")
        if ((p.say || "").length > 110) say(p, "say is longer than 110 letters")
        if (!Array.isArray(p.steps) || !p.steps.length || p.steps.length > 3) { say(p, "one to three steps"); continue }
        if (!p.steps[0].at) say(p, "the first step has no place")
        if (!Array.isArray(p.about)) say(p, "no about")
        for (const a of p.about || []) {
            if (a.startsWith("page:") ? !cpIds.has(a.slice(5)) : !apps.has(a) && a !== "desktop") say(p, `about: there's no ${a}`)
        }
        if (!Array.isArray(p.also) || p.also.length > 2) say(p, "also: up to two ids")
        if (p.open === undefined || typeof p.label !== "string") say(p, "open and label")
        else if (p.open) {
            if (!p.label) say(p, "open without label")
            if (p.open.page && !cpIds.has(p.open.page.split("/")[0])) say(p, `open: no page ${p.open.page}`)
            if (p.open.app && !apps.has(p.open.app)) say(p, `open: no app ${p.open.app}`)
            if (p.open.panel && !panels.has(p.open.panel)) say(p, `open: no panel ${p.open.panel}`)
        }
        for (const s of p.steps) {
            if (!s.t || s.t.length > 92) say(p, `a step is empty or longer than 92 letters: ${s.t}`)
            const at = s.at
            if (!at) continue
            const kind = ["bar", "dock", "start", "quick", "cp", "page", "files", "app", "over", "snap", "keys"].find(x => at[x] !== undefined)
            if (!kind) { say(p, "a place of no known kind"); continue }
            if (kind === "bar" && !["start", "over", "signs", "clock", "face", "power"].includes(at.bar)) say(p, `bar: ${at.bar}`)
            if (kind === "dock" && !["trash", "all"].includes(at.dock) && !apps.has(at.dock)) say(p, `dock: ${at.dock}`)
            if (kind === "start" && at.hit && !at.icon) say(p, "start: a hit needs its icon (an app's id or cp:<page>)")
            if (kind === "quick" && !has(["shell"], at.quick)) say(p, `quick: the panel has no “${at.quick}”`)
            if (kind === "cp" && !cpIds.has(at.cp)) say(p, `cp: ${at.cp}`)
            if (kind === "page" || kind === "app") {
                const dirs = kind === "page" ? appFolder("org.zirah.ControlPanel") : appFolder(at.app)
                if (kind === "page" && !cpIds.has(at.page.split("/")[0])) say(p, `page: ${at.page}`)
                if (kind === "app" && !apps.has(at.app)) say(p, `app: ${at.app}`)
                if (at.rows) {
                    if (at.rows.length > 4 || !at.rows.every(r => Array.isArray(r) && r.length === 3)) say(p, "rows: up to four of [title, line, control]")
                    if (!(at.n >= 0 && at.n < at.rows.length)) say(p, "n isn't one of the rows")
                } else if (kind === "page") say(p, "a page without rows")
                else if (at.n !== undefined && !(at.n >= 0 && at.n < (at.tools || []).length)) say(p, "n isn't one of the tools")
                if ((at.tools || []).length > 5) say(p, "tools: up to five")
                // A word with its note ("Give it back@@the lent computer") is one the app shows as qsTr("Give it back", "the lent computer")
                const shows = w => { const i = w.indexOf("@@"); return i < 0 ? has(dirs, w) : has(dirs, `${w.slice(0, i)}", "${w.slice(i + 2)}"`) }
                if (at.find) for (const f of at.find) if (!shows(f)) say(p, `“${f}” isn't in ${dirs.join(" or ")}${f.includes("@@") ? " with that note" : ""}`)
                if (kind === "page" && !(at.find && at.find.length)) say(p, "a page without find")
                // (drawn words too: the picture shows them as the app does)
                for (const w of [...(at.tools || []), ...(at.rows || []).flat()])
                    if (typeof w === "string" && w.includes("@@") && !shows(w)) say(p, `“${w}”: ${dirs.join(" or ")} has no qsTr with that note`)
            }
            if (kind === "files") {
                if (!["menu", "item", "trash", "side", "tool"].includes(at.files)) say(p, `files: ${at.files}`)
                if (at.files !== "item" && !has(["files", "ui"], at.item)) say(p, `Files has no “${at.item}”`)
                if (at.on && !["doc", "pic", "tab", "exe", "dir", "room"].includes(at.on)) say(p, `on: ${at.on}`)
            }
            if (kind === "keys" && (!Array.isArray(at.keys) || at.keys.length > 4)) say(p, "keys: up to four")
        }
    }
}
if (!args.length) {
    for (const p of Pages.list) for (const a of p.also || []) if (!Pages.byId(a) || a === p.id) say(p, `also: no page ${a}`)
    for (const s of Pages.starters) if (!Pages.byId(s)) { ++bad; console.log(`starter ${s} has no page`) }
    for (const s of Pages.firstDay.pages) if (!Pages.byId(s)) { ++bad; console.log(`first day: ${s} has no page`) }
    // F1 and the question marks lead somewhere for everything
    const quietApps = ["org.zirah.Help", "org.zirah.FilePicker", "org.zirah.Shell", "org.zirah.InstallZirah", "org.zirah.Installer", "org.zirah.Office.Viewer", "org.zirah.ControlPanel"]
    for (const a of apps) if (!quietApps.includes(a) && !Pages.about(a).length) { ++bad; console.log(`nothing is about ${a}`) }
    for (const i of Items.items) if (!i.app && !Pages.about("page:" + i.id).length) { ++bad; console.log(`nothing is about Control Panel's ${i.id}`) }
}
console.log(bad ? `${bad} to put right` : `${only.length === 8 ? Pages.list.length : only.join(", ")} pages are in order`)
process.exit(bad ? 1 : 0)
