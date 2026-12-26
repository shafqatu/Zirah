import QtQuick
import Zirah.Ui
import Zirah.Shell
import "SearchSettings.js" as SearchSettings

// The launcher in search (canvas board Search): everything in one list on
// the left (a top hit, files by name, files by what's in them, apps,
// settings, a sum, Mail), and a preview of the one picked on the right; with
// nothing typed, recent things. Files come from Zirah's own index
// (zirah-search, through Search); apps and settings from the shell itself.
// Arrows move, Enter opens, Ctrl+Enter shows a file in Files, Tab narrows the
// search down (or hands the words to Ask Professor when that row shows).
// With search by meaning turned on (canvas boards SearchMeaning; src/meaning),
// what means the same comes first, apart from the exact words: files with
// their closest part in violet, photos as a grid, each with its why
// (SearchWhy.qml). A file in the field finds others like it.
Item {
    id: sv
    property var launcher: null
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property string query: launcher ? launcher.query.trim() : ""
    readonly property string fullQuery: launcher ? launcher.fullQuery : ""
    property int selected: 0
    property bool filtersOpen: false
    readonly property var settingsOn: (Search.status.settings || {}).find || {}
    readonly property bool findsApps: settingsOn.apps !== false
    readonly property bool findsSettings: settingsOn.settings !== false
    readonly property bool empty: query === "" && (!launcher || (launcher.pickedChips.length === 0 && !like))

    // ---- by meaning: what it found, and its violet (the board's #7C3AED) -----------------------
    readonly property var like: launcher ? launcher.like : null
    readonly property var m: Search.meaning || ({})
    readonly property bool meaningOn: Search.byMeaning && query !== "" && !like
    readonly property bool meaningReady: meaningOn && m.state === "ready" && ((m.files || []).length > 0 || (m.photos || []).length > 0)
    readonly property bool meaningNone: meaningOn && m.state === "ready" && !meaningReady      // looked, and nothing is close
    readonly property string said: (meaningReady || meaningNone) && m.time && !m.time.nothing ? m.time.label : ""
    readonly property color meaningInk: mono ? t.text : t.dark ? "#B793F5" : t.style === "unix" ? "#523098" : t.style === "gray" ? "#51269A" : "#5B30B2"
    readonly property color meaningSoft: mono ? t.popSolid : t.dark ? Qt.rgba(124 / 255, 58 / 255, 237 / 255, 0.24) : t.style === "unix" ? "#C0B4E1" : t.style === "gray" ? "#E5D8FB" : "#EBE1FC"
    property int photoAt: 0             // the photo picked in a row of three
    property bool touched: false        // moved by hand: an answer that comes late leaves the pick alone
    property bool allPhotos: false
    readonly property int photosShown: allPhotos ? 200 : 12
    onQueryChanged: { touched = false; allPhotos = false; photoAt = 0 }
    onLikeChanged: { touched = false; allPhotos = false; photoAt = 0 }

    // ---- rows ----------------------------------------------------------------------------
    readonly property var rows: buildRows()
    readonly property var current: {
        const r = rows[selected]
        if (!r || r.kind === "header" || r.kind === "note") return null
        if (r.kind !== "photos") return r
        const p = r.items[Math.min(photoAt, r.items.length - 1)]
        return Object.assign({}, p, { kind: "photo", label: p.kind })   // (its own kind is "JPEG picture")
    }
    property string pickedKey: ""
    function keyOf(r) { return !r ? "" : r.kind + ":" + (r.path || (r.app ? r.app.id : "") || r.id || r.text || "") }
    onRowsChanged: {
        // The same thing again, when it was picked by hand
        const key = touched ? pickedKey : ""
        let at = -1
        if (key !== "") for (let i = 0; i < rows.length && at < 0; ++i) {
            if (rows[i].kind === "photos") {
                const k = rows[i].items.findIndex(x => "photo:" + x.path === key)
                if (k >= 0) { at = i; photoAt = k }
            } else if (keyOf(rows[i]) === key) at = i
        }
        if (at < 0) photoAt = 0
        selected = at >= 0 ? at : firstSelectable(0, 1)
    }
    onCurrentChanged: loadPreview()
    function loadPreview() {
        const c = current
        pickedKey = keyOf(c)
        const byMeaning = c && (c.kind === "means" || c.kind === "photo")
        if (c && (c.kind === "file" || c.kind === "inside")) Search.loadPreview(c.path, sv.fullQuery)
        else if (byMeaning && sv.like && c.kind === "means") Search.loadPreview(c.path, "")
        else Search.loadPreview("", "")
        if (byMeaning && !sv.like) Search.loadWhy(c.path, sv.fullQuery, { picture: c.kind === "photo", anyTime: launcher ? launcher.anyTime : false })
        else Search.loadWhy("", "")
    }

    function appMatches(q) {
        if (!findsApps || q === "") return []
        // As search compares text (Say.fold): no capitals or accents, Arabic and
        // Urdu letter forms alike, vowel marks left out
        const ql = Say.fold(q), starts = [], contains = [], called = []
        for (const a of Shell.apps) {
            const name = Say.fold(a.name)
            if (name.startsWith(ql) || name.split(/\s+/).some(w => w.startsWith(ql))) starts.push(a)
            else if (name.indexOf(ql) >= 0 || Say.fold(a.comment || "").indexOf(ql) >= 0) contains.push(a)
            // What else people call it: "help a friend", "anydesk"
            else if (ql.length > 2 && a.keywords.some(k => Say.fold(k).startsWith(ql))) called.push(a)
        }
        return starts.concat(contains, called)
    }
    function header(label, more, count) { return { kind: "header", label: label, more: more || "", count: count || 0 } }
    function note(text) { return { kind: "note", text: text } }
    // Photos found, three in a row, then "All 31 ›" for the rest
    function addPhotos(out, label) {
        const all = (m.photos || []).slice(0, photosShown)
        if (!all.length) return
        const total = m.photosTotal || all.length
        out.push(Object.assign(header(label, total > all.length ? qsTr("All %1 ›").arg(total) : "", total), { all: "photos" }))
        for (let i = 0; i < all.length; i += 3) out.push({ kind: "photos", items: all.slice(i, i + 3) })
    }
    function addFiles(out, label, files, total) {
        if (!files.length) return
        out.push(header(label, "", total))
        for (const f of files) out.push(Object.assign({}, f, { kind: "means", label: f.kind }))
    }
    // Others like the file in the field
    function likeRows() {
        const out = []
        const words = query
        const label = words !== "" ? qsTr("Like it, “%1”").arg(words) : qsTr("Like it")
        if (m.path !== like.path || !m.like) { out.push(header(label)); out.push(note(qsTr("Looking…"))); return out }
        if (m.state === "ready") {
            addPhotos(out, label)
            addFiles(out, label, (m.files || []).slice(0, 12), m.filesTotal)
            if (!out.length) { out.push(header(label)); out.push(note(m.picture ? qsTr("No other picture here is much like it.") : qsTr("No other file here is much like it."))) }
            return out
        }
        out.push(header(label))
        switch (m.state) {
        case "off": case "model": case "pictures":
            out.push(Object.assign({}, SearchSettings.find(qsTranslate("shell", "Search by meaning"), 1, Say.fold)[0] || { kind: "setting", id: "meaning", label: qsTr("Search by meaning"), page: "search", inPlace: "", icon: "search" },
                                   { detail: m.state === "pictures" ? qsTr("Finding pictures like this one needs its picture part. It’s off.") : qsTr("Finding what’s like this one needs it. It’s off.") }))
            break
        case "unreadable": out.push(note(qsTr("Search can’t read this file, so it can’t look for others like it."))); break
        default: out.push(note(m.trouble || qsTr("Search by meaning isn’t answering just now.")))
        }
        return out
    }
    function buildRows() {
        const out = []
        const r = Search.results || {}
        if (like) return likeRows()
        if (empty) {
            const rec = Search.recent || {}
            if ((rec.files || []).length) { out.push(header(qsTr("Recent files"))); for (const f of rec.files) out.push(Object.assign({}, f, { kind: "file", label: f.kind, recent: true })) }
            const apps = (rec.apps || []).map(x => Shell.apps.find(a => a.id === x.key)).filter(a => !!a)
            if (apps.length) { out.push(header(qsTr("Recent apps"))); for (const a of apps.slice(0, 3)) out.push({ kind: "app", app: a, detail: qsTr("Opened %1").arg(sv.when((rec.apps.find(x => x.key === a.id) || {}).at)) }) }
            if ((rec.settings || []).length) {
                out.push(header(qsTr("Recent settings")))
                for (const s of rec.settings.slice(0, 2)) {
                    const found = SearchSettings.find(s.title, 1)[0]
                    out.push(found ? Object.assign({}, found, { detail: s.detail || found.detail }) : { kind: "setting", id: s.key, label: s.title, detail: s.detail, page: s.key, where: "Control Panel", inPlace: "" })
                }
            }
            return out
        }
        if (launcher && launcher.askShown) out.push({ kind: "ask" })
        if (r.sum) { out.push(header(qsTr("Sum"))); out.push(Object.assign({ kind: "sum" }, r.sum)) }
        const kinds = (launcher ? launcher.pickedKinds : [])
        const onlyFiles = kinds.length > 0 && !kinds.includes("app") && !kinds.includes("setting")
        const apps = onlyFiles ? [] : appMatches(query).slice(0, 4)
        // Lend this computer… ("lend", "guest", "repair"), never on a lent desktop nor while trying Zirah;
        // it opens the Lend sheet itself, so Control Panel's tile of it (Users › Lend this computer) steps aside
        let lend = onlyFiles || !canLend() ? null : SearchSettings.findLend(query, Say.fold)
        const settings = (onlyFiles || !findsSettings ? [] : SearchSettings.find(query, 5, Say.fold)).filter(s => !lend || s.id !== "users/lend").slice(0, 4)
        const files = (r.files || []).map(f => Object.assign({}, f, { kind: "file", label: f.kind }))
        const inside = (r.inside || []).map(f => Object.assign({}, f, { kind: "inside", label: f.kind }))
        const drives = (r.drives || []).map(f => Object.assign({}, f, { kind: "file", label: f.kind, drive: true }))
        const waits = meaningOn && Search.meaningBusy && !m.state
        // The top hit: an app whose name starts so, a file named so, a setting, else what's inside
        let top = null
        const ql = Say.fold(query)
        // ("clocks" is Zirah Clocks: nobody types its family name)
        const starts = name => Say.fold(name).startsWith(ql) || Say.fold(name).replace(/^zirah /, "").startsWith(ql)
        // (or what people call it, in more words than one: "help a friend")
        const called = a => ql.trim().indexOf(" ") > 0 && a.keywords.some(k => Say.fold(k).startsWith(ql))
        if (apps.length && ql.length > 0 && (starts(apps[0].name) || called(apps[0]))) top = { kind: "app", app: apps.shift() }
        else if (files.length && (files[0].score || 0) >= 100) top = files.shift()
        else if (lend && lend.score >= 30 && (!settings.length || lend.score >= settings[0].score)) { top = lend; lend = null }
        else if (settings.length && settings[0].score >= 30) top = settings.shift()
        else if (meaningReady || waits) top = null       // what means the same comes first
        else if (files.length) top = files.shift()
        else if (apps.length) top = { kind: "app", app: apps.shift() }
        else if (inside.length) top = inside.shift()
        else if (settings.length) top = settings.shift()
        if (top) { out.push(header(qsTr("Top hit"))); out.push(top) }
        if (waits) { out.push(header(qsTr("By meaning"))); out.push(note(qsTr("Looking…"))) }
        if (meaningNone && m.time) { out.push(header(qsTr("By meaning"))); out.push(note(qsTr("Nothing close to your words, from then or from other times."))) }
        if (meaningReady) {
            const means = m.files || [], photos = m.photos || []
            if (m.time && m.time.nothing) out.push(note(qsTr("Nothing from %1. These are from other times.").arg(m.time.label)))
            if (m.first === "photos") {
                addPhotos(out, qsTr("Photos, closest first"))
                addFiles(out, qsTr("Files"), means.slice(0, 3), m.filesTotal)
            } else {
                // A photo or two among the files, as the second thing to look at
                out.push(header(qsTr("By meaning"), "", (m.filesTotal || 0) + (m.photosTotal || 0)))
                for (const f of means.slice(0, 5)) out.push(Object.assign({}, f, { kind: "means", label: f.kind }))
                for (const f of photos.slice(0, 2)) out.push(Object.assign({}, f, { kind: "photo", label: f.kind }))
            }
            if (m.lessSure && means.length) out.push(note(qsTr("It’s less sure in %1: the file you mean may not come first.").arg(m.askedName)))
            const exact = files.slice(0, 3).concat(inside.slice(0, 3))
            if (exact.length) { out.push(header(qsTr("The exact words"), "", (r.filesTotal || 0) + (r.insideTotal || 0))); for (const f of exact) out.push(f) }
            files.length = 0; inside.length = 0
        }
        if (files.length) { out.push(header(qsTr("Files"), (r.filesTotal || 0) > files.length + 1 ? qsTr("All %1 ›").arg(r.filesTotal) : "", r.filesTotal)); for (const f of files) out.push(f) }
        if (inside.length) { out.push(header(qsTr("Inside files"), (r.insideTotal || 0) > inside.length + 1 ? qsTr("All %1 ›").arg(r.insideTotal) : "", r.insideTotal)); for (const f of inside) out.push(f) }
        if (drives.length) { out.push(header(qsTr("On drives"))); for (const f of drives) out.push(f) }
        if (apps.length) { out.push(header(qsTr("Apps"))); for (const a of apps) out.push({ kind: "app", app: a }) }
        if (lend) { settings.push(lend); settings.sort((a, b) => b.score - a.score) }
        if (settings.length) { out.push(header(qsTr("Settings"))); for (const s of settings) out.push(s) }
        // Zirah Workflows with a Search starter (workflowbridge.h): Enter runs one
        const flows = onlyFiles ? [] : WorkflowRuns.find(query, 3)
        if (flows.length) { out.push(header(qsTr("Workflows"))); for (const w of flows) out.push({ kind: "workflow", id: w.id, label: w.name, hue: w.hue, keys: /^[A-Za-z0-9+]{1,40}$/.test(w.keys || "") ? w.keys : "" }) }
        const found = out.some(x => x.kind !== "header" && x.kind !== "ask")
        if (!found && r.suggestion) {
            out.push(header(qsTr("Did you mean")))
            out.push({ kind: "suggest", text: r.suggestion.text, count: r.suggestion.count })
        }
        if (query !== "") {
            out.push(header(qsTr("Elsewhere")))
            out.push({ kind: "mail", text: query })
        }
        if (!found && (r.notSearched || []).length) {
            out.push(header(qsTr("Not searched")))
            for (const n of r.notSearched) out.push({ kind: "notsearched", what: n.kind, title: n.title, detail: n.detail, label: n.label || "" })
        }
        // Words it can't be trusted with (Pashto), or no answer: said, not hidden
        if (meaningOn && m.state === "language") { out.push(header(qsTr("By meaning"))); out.push(note(qsTr("Not in %1 yet: it would often be wrong. Try the words in Urdu, English or another language.").arg(m.askedName))) }
        if (meaningOn && m.state === "trouble" && m.trouble) { out.push(header(qsTr("By meaning"))); out.push(note(m.trouble)) }
        return out
    }
    function canLend() { return !Lend.borrower && !Lend.active && Shell.userName !== "zirah-guest" }
    function picks(r) { return r.kind !== "header" && r.kind !== "note" }
    function firstSelectable(from, step) {
        for (let i = from; i >= 0 && i < rows.length; i += step) if (picks(rows[i])) return i
        return Math.max(0, Math.min(rows.length - 1, from))
    }
    function move(step) {
        const next = firstSelectable(selected + step, step)
        touched = true
        if (next >= 0 && next < rows.length && picks(rows[next])) selected = next
        list.positionViewAtIndex(selected, ListView.Contain)
        pickedKey = keyOf(current)
    }
    // Left and Right among the photos (false: the key is the field's)
    function sideways(step) {
        const r = rows[selected]
        if (!r || r.kind !== "photos") return false
        const to = Math.min(photoAt, r.items.length - 1) + step
        touched = true
        if (to >= 0 && to < r.items.length) photoAt = to
        else if (rows[selected + step] && rows[selected + step].kind === "photos") { selected += step; photoAt = step > 0 ? 0 : 2; list.positionViewAtIndex(selected, ListView.Contain) }
        else return step > 0
        pickedKey = keyOf(current)
        return true
    }
    function pick(index, photo) { selected = index; if (photo >= 0) photoAt = photo }

    // ---- what Enter and Ctrl+Enter do ----------------------------------------------------------
    function activate(row, alt) {
        if (!row) return
        switch (row.kind) {
        case "file": case "inside":
            if (alt) Search.showInFiles(row.path)
            else Search.openFile(row.path, row.kind === "inside" ? sv.fullQuery : "")
            Shell.closePanels(); break
        case "means": case "photo":
            if (alt) Search.showInFiles(row.path)
            else Search.openAt(row.path, row.kind === "means" ? (row.page || 1) : 1)
            Shell.closePanels(); break
        case "app":
            Search.noteUsed("app", row.app.id, row.app.name, "")
            Shell.launch(row.app.id); Shell.closePanels(); break
        case "setting":
            Search.noteUsed("setting", row.id, row.label, row.detail || "")
            if (row.inPlace && !alt) { toggleInPlace(row.inPlace); break }
            if (row.app) Shell.launch(row.app)
            else Shell.openSettingsPage(row.page)
            Shell.closePanels(); break
        case "sum":
            if (row.refused) break
            if (alt) { Search.openCalculator(row.expr); Shell.closePanels() }
            else { Search.copy(row.copy || row.result); launcher.flash(qsTr("Copied %1").arg(row.copy || row.result)) }
            break
        case "mail": Search.searchMail(row.text); Shell.closePanels(); break
        case "suggest": launcher.typeText(row.text); break
        case "notsearched":
            // Left out: Control Panel › Search; a locked drive: Files unlocks it
            if (row.what === "leftOut") { Shell.openSettingsPage("search"); Shell.closePanels() }
            else if (row.what === "locked") { Shell.launch("org.zirah.Files"); Shell.closePanels() }
            break
        case "ask": launcher.askZirah(); break
        case "workflow": WorkflowRuns.start(row.id, "search"); Shell.closePanels(); break
        case "lend": Shell.closePanels(); LendDesk.openSheet(row.start || ""); break
        }
    }
    function inPlaceValue(id) {
        switch (id) {
        case "night": return Shell.nightLight
        case "dark": return Shell.dark
        case "dnd": return Notifications.doNotDisturb
        case "wifi": return Network.powered
        case "bt": return Bluetooth.powered
        case "motion": return Shell.reduceMotion
        }
        return false
    }
    function toggleInPlace(id) {
        switch (id) {
        case "night": Shell.nightLight = !Shell.nightLight; break
        case "dark": Shell.dark = !Shell.dark; break
        case "dnd": Notifications.doNotDisturb = !Notifications.doNotDisturb; break
        case "wifi": Network.setPowered(!Network.powered); break
        case "bt": Bluetooth.setPowered(!Bluetooth.powered); break
        case "motion": Shell.reduceMotion = !Shell.reduceMotion; break
        }
    }

    // ---- words and times -------------------------------------------------------------------------
    function when(secs) {
        if (!secs) return ""
        const d = new Date(secs * 1000), now = new Date()
        const day = 86400000
        const midnight = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime()
        if (d.getTime() >= midnight) return Say.date(d, "HH:mm")
        if (d.getTime() >= midnight - day) return qsTr("yesterday")
        if (d.getFullYear() === now.getFullYear()) return Say.date(d, "d MMM")
        return Say.date(d, "d MMM yyyy")
    }
    function size(bytes) {
        if (bytes === undefined || bytes === null) return ""
        if (bytes < 1024) return qsTr("%1 bytes").arg(bytes)
        if (bytes < 1024 * 1024) return qsTr("%1 KB").arg(Math.round(bytes / 1024))
        if (bytes < 1024 * 1024 * 1024) return qsTr("%1 MB").arg((bytes / 1048576).toFixed(1))
        return qsTr("%1 GB").arg((bytes / 1073741824).toFixed(1))
    }
    function esc(s) { return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    // Words found: \u0001…\u0002 from the index, or the typed words in a name
    function marked(s, meaning) {
        // (the exact words in yellow; the part closest in meaning in violet)
        const on = mono ? (meaning ? "<u>" : "<b><u>") : "<span style=\"background-color:" + (meaning ? (t.dark ? "#4C3A7A" : "#E1D3FB") : t.dark ? "#78350F" : "#FDE68A") + "\">"
        if (mono && meaning) return esc(s).replace(/\u0001/g, on).replace(/\u0002/g, "</u>").replace(/\n/g, "<br>")
        const off = mono ? "</u></b>" : "</span>"
        return esc(s).replace(/\u0001/g, on).replace(/\u0002/g, off).replace(/\n/g, "<br>")
    }
    function markName(name) {
        const words = query.split(/\s+/).filter(w => w.length > 0)
        if (!words.length) return esc(name)
        // Where search found the words (Say.foldFind: كتاب marks کتاب, کتاب marks كِتَاب)
        const spans = Say.foldFind(name, words)
        let s = "", at = 0
        for (let i = 0; i + 1 < spans.length; i += 2) s += name.slice(at, spans[i]) + "\u0001" + name.slice(spans[i], spans[i + 1]) + "\u0002", at = spans[i + 1]
        s += name.slice(at)
        return marked(s)
    }

    // ---- the list ---------------------------------------------------------------------------------
    readonly property int listW: Math.round(width * 0.46)
    Rectangle {   // the line between the list and the preview
        x: sv.listW; y: 0; width: 1; height: footer.y
        color: sv.t.divider
    }
    // What the words themselves said: a time ("from March"). Pressed, it's left out.
    Row {
        id: saidRow
        visible: sv.said !== ""
        x: 8; y: 0; height: visible ? 30 : 0
        spacing: 8
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("From your words"); color: sv.t.muted; font.family: sv.t.font; font.pixelSize: Theme.fs(11) }
        Rectangle {
            id: saidChip
            anchors.verticalCenter: parent.verticalCenter
            width: saidText.implicitWidth + 46; height: 24
            radius: sv.t.popRadius > 0 ? 12 : 0
            color: sv.mono ? "#FFFFFF" : Qt.alpha(sv.t.accent, 0.13)
            border.width: sv.mono ? 1 : 0; border.color: "#000000"
            PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2"; color: sv.mono ? "#000000" : sv.t.accent }
            Text { id: saidText; x: 26; anchors.verticalCenter: parent.verticalCenter; text: sv.said; color: sv.mono ? "#000000" : sv.t.accent; font.family: sv.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { x: parent.width - 15; anchors.verticalCenter: parent.verticalCenter; text: "×"; color: sv.t.muted; font.pixelSize: Theme.fs(13) }
            MouseArea {
                id: saidMouse
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                hoverEnabled: true
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Leave out %1").arg(sv.said)
                onClicked: { sv.launcher.anyTime = true; sv.launcher.ask() }
            }
            HoverTip { target: saidChip; hovered: saidMouse.containsMouse; text: qsTr("Remove") }
        }
    }
    ListView {
        id: list
        x: 0; y: saidRow.height
        width: sv.listW - 8
        height: footer.y - 6 - y
        clip: true
        model: sv.rows
        currentIndex: sv.selected
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        delegate: SearchRow {
            width: list.width
            view: sv
            selected: index === sv.selected
            photoAt: sv.photoAt
            onPicked: { sv.selected = index }
            onPhotoPicked: (which) => sv.pick(index, which)
            onMore: sv.allPhotos = true
            onOpened: (alt) => sv.activate(sv.rows[index], alt)
        }
        Text {
            anchors.centerIn: parent
            visible: sv.empty && sv.rows.length === 0
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Search.available ? qsTr("Type to search apps, settings, and your files by name and by what’s in them.")
                                   : qsTr("Type to search apps and settings. Search for files starts a moment after logging in.")
            color: sv.t.muted; font.family: sv.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ---- the preview ------------------------------------------------------------------------------
    SearchPreview {
        id: preview
        x: sv.listW + 14; y: 0
        width: sv.width - x
        height: footer.y - 6
        view: sv
        row: sv.current
        visible: !sv.filtersOpen && !why.visible
    }
    SearchWhy {
        id: why
        x: Math.round(sv.listW + 14); y: 0
        width: Math.floor(sv.width - x)
        height: footer.y - 6
        view: sv
        row: sv.current
        visible: !sv.filtersOpen && (sv.like !== null || (sv.current !== null && (sv.current.kind === "means" || sv.current.kind === "photo")))
    }
    SearchFilters {
        x: sv.listW + 14; y: 0
        width: sv.width - x
        height: footer.y - 6
        visible: sv.filtersOpen
        launcher: sv.launcher
    }

    // ---- what the keys do, and how the index is -----------------------------------------------------------
    Item {
        id: footer
        y: sv.height - 30; width: sv.width; height: 30
        Rectangle { width: parent.width; height: 1; color: sv.t.divider }
        Row {
            x: 2; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 2
            spacing: 14
            Repeater {
                model: {
                    const c = sv.current
                    if (c && c.kind === "sum") return [["Enter", qsTr("Copy")], ["Ctrl Enter", qsTr("Open in Calculator")], ["Esc", qsTr("Close")]]
                    if (c && c.kind === "setting") return [["↑↓", qsTr("Move")], ["Enter", c.inPlace ? qsTr("Switch it") : qsTr("Open its page")], ["Ctrl Enter", qsTr("Open its page")]]
                    if (c && c.kind === "lend") return [["↑↓", qsTr("Move")], ["Enter", qsTr("Open")], ["Esc", qsTr("Close")]]
                    if (launcher && launcher.askShown) return [["Tab", qsTr("Ask Professor")], ["↑↓", qsTr("Move")], ["Enter", qsTr("Open")]]
                    return [["↑↓", qsTr("Move")], ["Enter", qsTr("Open")], ["Ctrl Enter", qsTr("Show in Files")], ["Tab", qsTr("Filters")]]
                }
                delegate: Row {
                    required property var modelData
                    spacing: 5
                    Rectangle {
                        width: keyText.implicitWidth + 10; height: 17
                        radius: sv.t.popRadius > 0 ? 4 : 0
                        color: "transparent"; border.width: 1; border.color: sv.t.divider
                        Text { id: keyText; anchors.centerIn: parent; text: modelData[0]; color: sv.t.muted; font.family: sv.t.font; font.pixelSize: Theme.fs(10) }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; color: sv.t.muted; font.family: sv.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 2
            anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 2
            spacing: 6
            readonly property var st: Search.status || {}
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 7; height: 7; radius: 3.5
                color: !Search.available ? sv.t.muted : (parent.st.state === "ready" ? (sv.mono ? "#000000" : "#16A34A")
                                                        : parent.st.state === "paused" || parent.st.state === "off" ? sv.t.muted : (sv.mono ? "#000000" : "#D97706"))
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: {
                    const st = parent.st
                    if (!Search.available) return qsTr("Search for files is starting")
                    if (st.state === "off") return qsTr("Search for files is off")
                    const n = Number(st.files || 0).toLocaleString(Qt.locale(), "f", 0)
                    if (st.state === "paused") return qsTr("%1 · %2 files").arg(st.reason || qsTr("Paused")).arg(n)
                    if (st.state === "first") return qsTr("First look · %1 files so far").arg(n)
                    if (st.state === "reading" || st.state === "looking") return qsTr("Reading new files · %1 to go").arg(Number(st.waiting || 0).toLocaleString(Qt.locale(), "f", 0))
                    if (Search.byMeaning && sv.m.soFar && !sv.empty) return qsTr("By meaning so far: %1 of %2 files").arg(Number(sv.m.soFar.read).toLocaleString(Qt.locale(), "f", 0)).arg(Number(sv.m.soFar.files).toLocaleString(Qt.locale(), "f", 0))
                    if (Search.byMeaning && (st.meaning || {}).done !== false && sv.m.state === "ready") return qsTr("Up to date · %1 files, by meaning too").arg(n)
                    return qsTr("Up to date · %1 files").arg(n)
                }
                color: sv.t.muted; font.family: sv.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
