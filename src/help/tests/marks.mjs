// What each app has to show a ring around: one line an app or a page of
// Control Panel, "app<TAB>args<TAB>[[words]…]", for marks.sh. Files' menus and
// the shell's own places are left out (they need a pointer, or the desktop).
import fs from "node:fs"
import path from "node:path"
import { fileURLToPath } from "node:url"
const pages = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../pages")
const to = {}
for (const f of fs.readdirSync(pages).sort()) {
    const m = /^Pages(\w+)\.js$/.exec(f)
    if (!m) continue
    const list = new Function(fs.readFileSync(path.join(pages, f), "utf8").replace(/^\.pragma.*$/m, "") + "\nreturn pages")()
    for (const p of list) for (const s of p.steps) {
        const a = s.at || {}
        if (!a.find) continue
        const key = a.page ? "org.zirah.ControlPanel\t--page " + a.page : a.app + "\t-"
        ;(to[key] = to[key] || []).push(a.find)
    }
}
for (const k of Object.keys(to)) console.log(k + "\t" + JSON.stringify(to[k]))
