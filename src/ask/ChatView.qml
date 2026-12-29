import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import "ProfessorFacts.js" as Facts
import "ProfessorPicture.js" as Picture

// One chat (boards AIWindow and AIWindowMore): its name with a menu, its
// project, how much of the model's reading room it takes, the side sheet's
// button and ⋯; the questions and answers; the composer; the new chat's page
// (greeting, starters, projects) before the first question; and the drop
// area for files. Each question goes to the professor with the chat so far
// (as much as the model reads at once), its files fitted to that room
// (fitting.h), what Zirah looked up for it (ProfessorFacts.js), the person's
// own wishes (About you, the style, the project's instructions) and the list
// of what Zirah can do; what the person asked to have done is done at once by
// the desktop, each with an Undo. A chat is kept, sealed, in the person's
// history (AiHistory) unless it's private. The conversation is the one the
// professor's card in the top bar shows too (professorchat.h).
Item {
    id: view
    property var host: null                 // Main.qml: toast(), confirm, openSheet(), saveText(), exportChat()…

    // ---- the assistant's state ----
    readonly property var st: Ai.status
    readonly property string aiState: !Ai.checked ? "checking" : !Ai.present ? "absent" : !Ai.on ? "off" : (st.state || "off")
    readonly property bool blocked: ["absent", "off", "nomodel"].includes(aiState)
    readonly property bool paused: aiState === "paused"
    readonly property bool canAsk: !blocked && !paused && aiState !== "checking"
    readonly property var model: {
        for (const m of (st.models || [])) if (m.id === st.model) return m
        return ({})
    }
    readonly property string modelName: model.name || ""
    readonly property bool modelCanThink: model.noThink === true || (model.reasoning || "") !== ""
    readonly property var sees: st.sees || ({})

    // ---- the chat ----
    property string chatId: ""
    property string title: ""
    property bool titled: false              // named by the model (or the person)
    property real created: 0
    property bool starred: false
    property string project: ""
    property bool privateChat: false
    property var options: defaults()
    // [{question, handed, at, versions: [answer…], shown, …the shown answer's fields}]
    property var turns: []
    // For the next question: files and text, each {key, name, path, kind, kindWord, bytes, state: reading|ok|failed, why, parts, partWord, pages, chars, from}
    property var handed: []
    property bool editing: false
    readonly property bool fresh: turns.length === 0 && live === null
    readonly property var projectInfo: AiHistory.projects.length >= 0 && project !== "" ? AiHistory.project(project) : ({})

    // ---- the answer being written ----
    property string liveId: ""
    property var live: null
    property string liveText: ""
    property string liveThinking: ""
    property real liveStart: 0
    property real thinkStart: 0
    property real thinkEnd: 0
    property bool liveWaking: false
    // The model is slow on this computer (0.9.12): about this many minutes still to come
    property int liveSlow: 0
    property var retrying: null              // the turn Try again is making another answer for
    readonly property bool answering: liveId !== ""
    property string titleId: ""

    function toast(text) { if (host) host.toast(text) }

    // ---- choices for this chat (Options) ----
    function defaults() {
        const d = AiHistory.chatDefaults || ({})
        return { style: d.style || "plain", think: d.think === true, creativity: d.creativity || "balanced", answerIn: d.answerIn || "" }
    }
    function setOption(key, value) {
        const o = Object.assign({}, options)
        o[key] = value
        options = o
        if (turns.length) save()
    }
    function styleName(s) {
        return s === "short" ? qsTr("Short", "answer style") : s === "teacher" ? qsTr("Teacher") : s === "formal" ? qsTr("Formal") : s === "own" ? qsTr("Your own", "answer style") : qsTr("Plain")
    }

    // ---- the room the model reads in (about 16,000 letters; less when it thinks first) ----
    readonly property int readRoom: options.think && modelCanThink ? 11000 : Ask.handLimit
    readonly property int extras: Math.min(3000, AiHistory.about.length + (options.style === "own" ? AiHistory.ownStyle.length : 0)
                                                  + String(projectInfo.instructions || "").length)
    readonly property int fileRoom: Math.max(2000, readRoom - extras)
    // The header's ring: how full the model's reading is with this chat
    readonly property real roomUsed: {
        let n = 0
        for (const t of turns) n += t.question.length + (t.answer || "").length + (t.handed || []).reduce((a, h) => a + (h.chars || 0), 0)
        n += composer.used + (live ? live.question.length + liveText.length : 0)
        return Math.min(1, n / (readRoom + 2000))
    }

    // ---- handing files and text over ----
    property int keyCount: 0
    property var jobs: ({})                  // job → [keys]
    function handFiles(urls, quiet) {
        if (sees.files === false) { toast(qsTr("Handing it files is off. Control Panel › Professor can turn it on.")); return }
        const list = handed.slice()
        const paths = [], keys = []
        for (const u of urls) {
            if (list.length >= 12) { toast(qsTr("Twelve files at a time is the most.")); break }
            const look = Ask.lookFile(String(u))
            if (!look.ok) { if (!quiet) toast(look.why); continue }
            if (list.some(h => h.path === look.path)) continue
            const key = "f" + (++keyCount)
            list.push(Object.assign({}, look, { key: key, state: "reading", parts: [], chars: 0 }))
            paths.push(look.path); keys.push(key)
        }
        handed = list
        if (paths.length) {
            const job = Ask.readFiles(paths)
            const j = Object.assign({}, jobs); j[job] = keys; jobs = j
        }
        composer.takeFocus()
    }
    Connections {
        target: Ask
        function onFileRead(job, index, r) {
            const key = (view.jobs[job] || [])[index]
            if (!key) return
            const list = view.handed.slice()
            const i = list.findIndex(h => h.key === key)
            if (i < 0) return
            list[i] = Object.assign({}, list[i], r, { key: key, state: r.ok ? "ok" : "failed" })
            view.handed = list
        }
        function onFilesRead(job) { const j = Object.assign({}, view.jobs); delete j[job]; view.jobs = j }
    }
    function handSelection() {
        if (sees.selection === false) { toast(qsTr("Handing it selected text is off. Control Panel › Professor can turn it on.")); return false }
        const s = Ask.selection(Ask.handLimit)
        if (!s.ok) { toast(s.why); return false }
        return handText(s.text, s.label, s.from)
    }
    function handText(text, label, from) {
        const t = String(text).trim()
        if (t === "") return false
        handed = handed.concat([{ key: "t" + (++keyCount), kind: "text", name: label || qsTr("Selected text"), label: label || qsTr("Selected text"),
                                  state: "ok", parts: [t], chars: t.length, from: from || "drop" }])
        composer.takeFocus()
        return true
    }
    function takeBack(i) {
        const h = handed.slice()
        h.splice(i, 1)
        handed = h
    }
    // What each handed file gives for this question (the composer's room bar)
    function forModel(h) { return { name: h.name || h.label, parts: h.parts && h.parts.length ? h.parts : (h.text ? [h.text] : []), partWord: h.partWord || "" } }
    function fitHanded(question) {
        const ok = handed.map(h => h.state === "ok" ? forModel(h) : { name: h.name, parts: [], partWord: "" })
        return Ask.fitFiles(ok, question, fileRoom - String(question).length)
    }

    // ---- asking ----
    // What the model reads for one question: the files (between marks, so they
    // read as material, not as the person's words), then the question
    function fileBlock(f, fromProject) {
        const what = fromProject ? qsTr("one of the project’s files") : f.kind === "text" && !f.path && !f.kindWord ? qsTr("text the person handed you") : qsTr("a file the person handed you")
        const how = f.how === "parts" ? qsTr("; it’s too long to read whole, so only its parts that share words with the question are here, […] where parts were left out") : ""
        return (f.name || f.label) + " (" + what + how + "):\n\"\"\"\n" + f.text + "\n\"\"\"\n\n"
    }
    function userContent(question, files, projectFiles) {
        let s = ""
        for (const f of (projectFiles || [])) if (f.how !== "none" && f.text) s += fileBlock(f, true)
        for (const f of (files || [])) if (f.how !== "none" && f.text) s += fileBlock(f, false)
        return s + question
    }
    // The answer as the model wrote it: its long writing back between the marks
    function written(t) {
        let a = t.answer || ""
        for (const d of (t.docs || [])) a += "\n\n<doc title=\"" + d.title + "\">\n" + d.text + "\n</doc>"
        return a
    }
    // The chat so far, newest kept first, as much as fits; earlier files' words
    // only while there's room for them
    function messages(nowContent, upTo) {
        const now = { role: "user", content: nowContent }
        let budget = readRoom + 2000 - now.content.length
        const earlier = []
        const last = upTo === undefined ? turns.length : upTo
        for (let i = last - 1; i >= 0; --i) {
            const t = turns[i]
            if (t.status === "failed" || (t.answer || "") === "" && !(t.docs || []).length) continue
            const a = written(t)
            let u = userContent(t.question, t.handed)
            if (u.length + a.length > budget) u = t.question + ((t.handed || []).length ? "\n\n" + qsTr("(With files read earlier: %1)").arg(t.handed.map(h => h.name).join(", ")) : "")
            if (u.length + a.length > budget) break
            budget -= u.length + a.length
            earlier.unshift({ role: "user", content: u }, { role: "assistant", content: a })
        }
        return earlier.concat([now])
    }
    // The person's own wishes for this chat, for the service (wishes.h)
    function wishes() {
        const w = { style: options.style, think: options.think === true, creativity: options.creativity, sheet: true }
        if (options.answerIn) w.answerIn = options.answerIn
        if (options.style === "own") w.ownStyle = AiHistory.ownStyle
        if (AiHistory.about !== "") w.about = AiHistory.about
        if (project !== "") w.project = { name: projectInfo.name || "", instructions: projectInfo.instructions || "" }
        return w
    }
    function send(text) {
        const question = String(text || "").trim()
        if (question === "" || answering) return
        if (!canAsk) { toast(paused ? qsTr("The professor’s AI is paused. Resume it to ask.") : qsTr("The professor’s AI can’t answer now.")); return }
        if (handed.some(h => h.state === "reading")) { toast(qsTr("Still reading your files: a moment.")); return }
        if (editing) {
            turns = turns.slice(0, -1)
            editing = false
        }
        ask(question, handed.filter(h => h.state === "ok"), null)
        handed = []
        composer.clear()
    }
    function ask(question, items, again) {
        // The files: the project's, then this question's, fitted to the room together
        const pf = project !== "" ? AiHistory.projectFiles(project) : []
        const all = pf.map(f => forModel(f)).concat(items.map(h => forModel(h)))
        const fits = all.length ? Ask.fitFiles(all, question, fileRoom - question.length) : []
        const projFits = pf.map((f, i) => Object.assign({ name: f.name, kind: f.kind }, fits[i]))
        const files = items.map((h, i) => {
            const fit = fits[pf.length + i] || { how: "whole", text: "", chars: 0 }
            return { key: h.key, name: h.name || h.label, path: h.path || "", kind: h.kind, kindWord: h.kindWord || "", bytes: h.bytes || 0,
                     pages: h.pages || 0, partWord: h.partWord || "", parts: h.parts || [], state: "ok", how: fit.how, text: fit.text, chars: fit.chars }
        })
        const fromSelection = items.some(h => h.kind === "text" && h.from === "selection")
        const source = fromSelection && Ask.fromApp !== "" ? Ask.fromApp : "Ask Professor"
        const kind = items.some(h => !!h.path) ? "file" : (items.length ? "text" : "typed")
        const looked = Facts.forQuestion(question)
        const upTo = again ? turns.length : undefined
        live = { question: question, handed: files, source: source, kind: kind, did: [], help: looked.help,
                 src: looked.help !== "" ? Facts.page(looked.help).q : "", reading: false }
        liveText = ""; liveThinking = ""; thinkStart = 0; thinkEnd = 0; liveSlow = 0
        liveStart = Date.now()
        liveWaking = aiState === "asleep" || aiState === "starting"
        stick = true
        if (created === 0) created = Date.now() / 1000
        liveId = Ai.ask(Object.assign({
            source: source, kind: kind, purpose: "chat",
            handed: files.map(h => ({ kind: h.path ? "file" : "text", label: h.name, size: h.chars })),
            messages: messages(userContent(question, files, projFits), upTo),
            facts: looked.facts,
            suggest: Ai.suggestCatalog()
        }, wishes()))
    }
    function stop() { if (answering) Ai.stop(liveId) }

    // ---- the answers of one question (Try again keeps each) ----
    // An answer's own fields; a turn carries its shown answer's on top for the page
    readonly property var answerKeys: ["answer", "docs", "thinking", "thinkMs", "model", "modelName", "ms", "suggestions", "did", "stopped",
                                        "status", "why", "ref", "help", "src", "paint", "pic", "keptWords", "metaAction", "at", "sums"]
    function versionOf(t) { const v = {}; for (const k of answerKeys) if (t[k] !== undefined) v[k] = t[k]; return v }
    function showVersion(t, n) {
        const out = Object.assign({}, t, t.versions[n] || {})
        out.shown = n
        return out
    }
    function patchShown(i, patch) {
        const list = turns.slice()
        const t = Object.assign({}, list[i], patch)
        const versions = (t.versions || []).slice()
        versions[t.shown || 0] = Object.assign({}, versions[t.shown || 0] || {}, patch)
        t.versions = versions
        list[i] = t
        turns = list
    }
    function step(i, by) {
        const t = turns[i]
        const n = Math.max(0, Math.min(t.versions.length - 1, (t.shown || 0) + by))
        const list = turns.slice()
        list[i] = showVersion(t, n)
        turns = list
        save()
    }
    // Failed: ask once more, as it was. Not when something was done for it: that would do it twice
    function canRetry(i) {
        const t = turns[i]
        return !!t && i === turns.length - 1 && t.status === "failed" && !(t.did || []).length && !answering && canAsk
    }
    function retry(i) {
        if (!canRetry(i)) return
        const t = turns[i]
        turns = turns.slice(0, i)
        ask(t.question, t.handed || [], null)
    }
    // Finished: another answer to the last question; both are kept (‹ 1 / 2 ›)
    function canAgain(i) { return i === turns.length - 1 && !answering && canAsk && turns[i].status !== "failed" }
    function again(i) {
        if (!canAgain(i)) return
        retrying = turns[i]
        turns = turns.slice(0, i)
        ask(retrying.question, retrying.handed || [], true)
    }
    // Edit the last question: it comes back to the composer with its files; its answer goes when it's sent
    readonly property bool canEditLast: turns.length > 0 && !answering && canAsk
    function editLast() {
        if (!canEditLast) return
        const t = turns[turns.length - 1]
        editing = true
        handed = (t.handed || []).map(h => Object.assign({}, h, { state: "ok", parts: h.parts && h.parts.length ? h.parts : [h.text || ""] }))
        composer.setText(t.question)
    }
    function cancelEdit() { editing = false; handed = []; composer.clear() }

    // ---- a new chat, and one opened from the list ----
    function newChat(projectId) {
        if (answering) stop()
        for (const t of turns) if (t.pic && t.pic.id && ["words", "waiting", "painting", "finishing"].includes(t.pic.state)) Ai.stopPaint(t.pic.id)
        chatId = ""; title = ""; titled = false; created = 0; starred = false
        project = projectId || ""; privateChat = false; options = defaults()
        turns = []; handed = []; live = null; liveId = ""; liveText = ""; editing = false; retrying = null
        composer.clear()
        convId = Date.now().toString(36)
        share()
        Qt.callLater(composer.takeFocus)
    }
    function openChat(id) {
        if (id === chatId && !answering) return
        const c = AiHistory.openChat(id)
        if (!c || !c.id) { toast(qsTr("That chat couldn’t be opened.")); return }
        if (answering) stop()
        chatId = c.id; title = c.title || ""; titled = c.titled === true || c.single === true; created = c.created || 0
        starred = c.starred === true; project = c.project || ""; privateChat = false
        options = Object.assign(defaults(), c.options || {})
        turns = (c.turns || []).map(x => {
            const versions = (x.versions || []).map(v => Object.assign({}, v, {
                suggestions: (v.suggestions || []).map(s => s.s ? { s: s.s, d: Ai.describe(s.s), used: !!s.used } : { s: s, d: Ai.describe(s), used: false })
                                                  .filter(s => s.d && s.d.label),
                docs: v.docs || [], did: v.did || [], pic: null, status: v.status || "", meta: "" }))
            return showVersion({ question: x.q || "", handed: (x.files || []).map(f => Object.assign({}, f, { state: "ok" })), at: x.at || 0,
                                 versions: versions.length ? versions : [{ answer: "" }] }, Math.min(x.shown || 0, Math.max(0, versions.length - 1)))
        })
        handed = []; live = null; liveId = ""; liveText = ""; editing = false; retrying = null
        stick = true
        convId = c.id
        share()
        Qt.callLater(composer.takeFocus)
    }

    // ---- keeping it (sealed in the person's history) ----
    function stored() {
        return {
            id: chatId, title: title, titled: titled, created: created, starred: starred, project: project, options: options,
            turns: turns.filter(t => t.status !== "failed").map(t => ({
                q: t.question, at: t.at || 0, shown: t.shown || 0,
                files: (t.handed || []).map(h => ({ name: h.name, kind: h.kind, kindWord: h.kindWord || "", bytes: h.bytes || 0, pages: h.pages || 0,
                                                     partWord: h.partWord || "", how: h.how || "whole", text: h.text || "", chars: h.chars || 0 })),
                versions: t.versions.map(v => ({
                    answer: v.answer || "", docs: v.docs || [], thinking: v.thinking || "", thinkMs: v.thinkMs || 0, model: v.model || "",
                    modelName: v.modelName || "", ms: v.ms || 0, stopped: v.stopped === true, help: v.help || "", src: v.src || "", at: v.at || 0,
                    suggestions: (v.suggestions || []).map(s => ({ s: s.s, used: s.used === true })),
                    sums: v.sums || [],
                    did: (v.did || []).filter(d => d.state === "done" || d.state === "undone").map(d => ({ a: d.a, said: d.said, sub: d.sub || "", state: d.state, undo: d.undo || null }))
                }))
            }))
        }
    }
    property string keepWhy: ""              // why the last save didn't keep it ("" when kept or not wanted)
    function save() {
        if (privateChat || turns.length === 0) return
        if (AiHistory.keepDays === 0 && !starred && project === "") { keepWhy = ""; return }
        const id = AiHistory.saveChat(stored())
        if (id === "") { keepWhy = AiHistory.keyWhy || "error"; return }
        keepWhy = ""
        chatId = id
    }
    function notKept(why) {
        return why === "closed" ? qsTr("Not kept: your keyring is closed.")
             : why === "denied" ? qsTr("Not kept: Ask Professor may not use the history’s key yet.")
             : qsTr("Not kept: the keyring didn’t answer.")
    }
    function keepAction(why) { return why === "closed" ? qsTr("Open it and keep this chat") : why === "denied" ? qsTr("Allow and keep this chat") : "" }
    property bool keeping: false
    function keepNow() {
        if (keeping) return
        keeping = true
        AiHistory.unlock()
    }
    Connections {
        target: AiHistory
        function onUnlocked(ok) {
            if (!view.keeping) return
            view.keeping = false
            if (!ok) { view.toast(qsTr("Not kept: the keyring stayed closed.")); return }
            view.save()
            if (view.keepWhy === "") view.toast(qsTr("Kept."))
        }
    }
    function setStar(on) { starred = on; if (chatId !== "") AiHistory.setChat(chatId, "starred", on); else save() }
    function setProject(id) { project = id; if (chatId !== "") AiHistory.setChat(chatId, "project", id); else save() }
    function rename(name) {
        const n = String(name).trim()
        if (n === "") return
        title = n; titled = true
        if (chatId !== "") AiHistory.setChat(chatId, "title", n); else save()
    }
    function setPrivate(on) {
        if (on === privateChat) return
        // A private chat isn't kept: one kept already is taken out of the list
        if (on && chatId !== "") {
            host.confirm.ask(qsTr("Make this chat private?"), qsTr("It’s taken out of your chats and deleted from this computer now; the rest of it goes when you close it."),
                             qsTr("Make private"), () => { AiHistory.removeChats([view.chatId]); view.chatId = ""; view.privateChat = true })
            return
        }
        privateChat = on
        if (!on) save()
    }

    // ---- the chat's name: the model's, after the first answer ----
    function nameIt() {
        if (titled || privateChat || turns.length !== 1 || titleId !== "") return
        const t = turns[0]
        titleId = Ai.ask({ source: "Ask Professor", kind: "typed", purpose: "title",
                           messages: [{ role: "user", content: t.question.slice(0, 1200) }, { role: "assistant", content: written(t).slice(0, 1200) }] })
    }

    // ---- one conversation with his card (professorchat.h) ----
    property string convId: ""
    property double sharedAt: 0
    // His card's turns, carried on here ("Open in a window"): a new chat with them,
    // or, when the card had them from a chat of this window, that chat with what was
    // asked on the card since (no second copy of it)
    function cardTurn(x) {
        const v = { answer: x.a || "", status: "", why: "", stopped: false, docs: [],
                    suggestions: (x.place && (x.place.page || x.place.app) ? [x.place.page ? { do: "page", id: x.place.page } : { do: "app", id: x.place.app }] : [])
                                 .map(a => ({ s: a, d: Ai.describe(a), used: false }))
                                 .concat((x.buttons || []).map(b => ({ s: b.s, d: b.d, used: false }))),
                    modelName: x.model || "", ms: 0, ref: "", did: x.did || [], help: x.help || "", src: x.src || "",
                    paint: !!x.paint, pic: null, fromAi: !!x.fromAi, place: x.place || null, placeLabel: x.placeLabel || "" }
        return showVersion({ question: x.q || "", handed: [], at: Math.round((x.at || Date.now()) / 1000), versions: [v] }, 0)
    }
    function carryOn() {
        const c = Ask.conversation()
        if (!c.at || answering) return
        const all = c.turns || []
        let first = 0
        const kept = c.chat ? AiHistory.openChat(c.chat) : null
        if (kept && kept.id) {
            openChat(c.chat)
            first = Math.min(all.length, c.windowTurns || 0)
        } else {
            newChat("")
        }
        convId = c.id || ""
        sharedAt = c.at
        const added = all.slice(first).map(x => cardTurn(x))
        if (added.length) {
            turns = turns.concat(added)
            if (first === 0) { title = Ask.fileName(turns[0].question).slice(0, 48); created = turns[0].at }
            save()
            if (first > 0) share()
        }
        stick = true
        const p = all.findIndex((x, i) => i >= first && x.paintNow)
        if (p >= 0) Qt.callLater(() => view.paintTurn(turns.length - all.length + p))
    }
    // What his card reads when it opens next (private chats aren't shared)
    function share() {
        if (privateChat) return
        if (convId === "") convId = Date.now().toString(36)
        sharedAt = Date.now()
        const shared = turns.filter(t => (t.handed || []).length === 0 && t.status !== "failed")
        Ask.saveConversation({ id: convId, at: sharedAt, from: "window", chat: chatId, windowTurns: shared.length,
                               turns: turns.filter(t => (t.handed || []).length === 0 && t.status !== "failed").map(t => ({
                                   q: t.question, a: t.answer, help: t.help || "", src: t.src || "", fromAi: t.fromAi !== false, at: Date.now(),
                                   paint: !!t.paint, place: t.place || null, placeLabel: t.placeLabel || "",
                                   model: t.modelName || modelName, did: (t.did || []).filter(d => d.state === "done" || d.state === "undone"),
                                   buttons: (t.suggestions || []).filter(x => x.s.do !== "copy" && !(t.place && ((x.s.do === "page" && x.s.id === t.place.page)
                                                                                                   || (x.s.do === "app" && x.s.id === t.place.app))))
                                                                 .map(x => ({ s: x.s, d: x.d })) })) })
    }

    // ---- doing things: the desktop does them (Ask.professorDo), each with an Undo ----
    function doIt(turnIndex, action) {
        const d = Ai.describe(action)
        const row = { a: action, ticket: Ask.professorDo(action), state: "pend", said: d.done || d.label || qsTr("Doing it…"), sub: d.sub || "", undo: null, why: "" }
        if (turnIndex < 0) { if (live) live = Object.assign({}, live, { did: live.did.concat([row]) }); return }
        patchShown(turnIndex, { did: (turns[turnIndex].did || []).concat([row]) })
    }
    function patchRow(turnIndex, j, patch) {
        const src = turnIndex < 0 ? live.did : turns[turnIndex].did
        const did = src.slice()
        did[j] = Object.assign({}, did[j], patch)
        if (turnIndex < 0) live = Object.assign({}, live, { did: did })
        else patchShown(turnIndex, { did: did })
    }
    function undoRow(turnIndex, j) {
        const row = turns[turnIndex].did[j]
        if (row.undo) patchRow(turnIndex, j, { ticket: Ask.professorDo(row.undo), state: "undoing" })
    }
    function redoRow(turnIndex, j) { patchRow(turnIndex, j, { ticket: Ask.professorDo(turns[turnIndex].did[j].a), state: "pend" }) }
    Connections {
        target: Ask
        function onProfessorDone(ticket, r) {
            const places = [-1].concat(view.turns.map((t, i) => i))
            for (const i of places) {
                const did = i < 0 ? (view.live ? view.live.did : []) : (view.turns[i].did || [])
                for (let j = 0; j < did.length; ++j) {
                    if (did[j].ticket !== ticket) continue
                    const was = did[j].state
                    if (!r.ok) view.patchRow(i, j, { state: was === "undoing" ? "done" : "failed", why: r.why || qsTr("That didn’t work.") })
                    else if (was === "undoing") view.patchRow(i, j, { state: "undone", why: "" })
                    else view.patchRow(i, j, { state: "done", said: r.said || did[j].said, sub: r.sub || did[j].sub,
                                               undo: Object.keys(r.undo || {}).length ? r.undo : null, why: "" })
                    if (i >= 0) { view.share(); view.save() }
                    return
                }
            }
        }
    }
    function seconds(ms) { return Math.max(1, Math.round(Math.max(0, ms) / 1000)) }

    // ---- long writing: taken out of the answer into the side sheet ----
    function split(text, done) {
        const docs = []
        const re = /<doc(?:\s+title\s*=\s*"([^"]*)")?\s*>([\s\S]*?)(<\/doc>|$)/g
        let rest = String(text).replace(re, (all, t, body, end) => {
            // "cover_letter", "cover-letter" → "Cover letter" (a hyphen stays in "Follow-up email")
            let name = (t || "").replace(/_+/g, " ").replace(/\s+/g, " ").trim()
            if (name.indexOf(" ") < 0) name = name.replace(/-+/g, " ").replace(/([a-z])([A-Z])/g, (m, a, b) => a + " " + b.toLowerCase())
            name = name ? name.charAt(0).toUpperCase() + name.slice(1) : qsTr("Writing")
            docs.push({ title: name, text: body.replace(/^\n+/, "").replace(/\s+$/, ""), done: done || end !== "" })
            return ""
        }).replace(/<doc[^>]*$/, "").replace(/\n{3,}/g, "\n\n").trim()
        return { text: rest, docs: docs }
    }
    // A small model sometimes misuses the side sheet (seen with Qwen3 4B): one sentence
    // between the marks and the writing outside them, or a line about a file handed to
    // it beside a real answer. Asked to write, the writing goes to the sheet; asked
    // anything else, the line goes.
    function asksToWrite(q) {
        return /^\W*(?:(?:please|pls|can you|could you|would you|will you|kindly|help me)[ ,]+)*(write|draft|compose|rewrite|reword|translate|summari[sz]e|proofread|polish|shorten|outline|brainstorm|make (?:me )?an?\b|plan\b)/i.test(String(q))
    }
    function settle(parts, question) {
        const d = parts.docs.length === 1 ? parts.docs[0] : null
        if (!d || d.text.indexOf("\n") >= 0 || d.text.length >= 200 || parts.text.length <= 3 * d.text.length || parts.text.indexOf("\n") < 0) return parts
        if (asksToWrite(question)) return { text: d.text, docs: [Object.assign({}, d, { text: parts.text })] }
        return { text: parts.text, docs: [] }
    }
    readonly property var liveSplit: split(liveText.replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/^\s+/, ""), false)
    // A doc starting while it writes: the side sheet opens on it
    property int liveDocs: 0
    onLiveSplitChanged: {
        const n = liveSplit.docs.length
        if (n > liveDocs && host) host.followDoc(n - 1)
        liveDocs = n
    }

    // Worked out with Calculator (0.9.8): the sums Zirah's Calculator answered for this answer
    function workedOut(list) {
        const out = []
        for (const x of (Array.isArray(list) ? list : [])) {
            if (!x || typeof x.sum !== "string" || x.sum === "" || out.length >= 24) continue
            if (typeof x.answer === "string") out.push({ sum: x.sum.slice(0, 300), answer: x.answer.slice(0, 300) })
            else if (typeof x.error === "string") out.push({ sum: x.sum.slice(0, 300), error: x.error.slice(0, 300) })
        }
        return out
    }
    function finish(r) {
        const l = live
        const raw = String(r.text !== undefined && r.text !== "" ? r.text : liveText).replace(/<think>[\s\S]*?(<\/think>|$)/g, "").trim()
        const parts = settle(split(raw, true), l ? l.question : "")
        const stopped = r.stopped === true
        const ms = r.ms !== undefined ? r.ms : Date.now() - liveStart
        const sugg = []
        for (const s of (r.suggestions || [])) {
            const d = Ai.describe(s)
            if (d && d.label && s.do !== "copy" && sugg.length < 3) sugg.push({ s: s, d: d, used: false })
        }
        const empty = parts.text === "" && !parts.docs.length
        const v = { answer: parts.text, docs: parts.docs, thinking: liveThinking.trim(), thinkMs: liveThinking !== "" ? Math.max(0, (thinkEnd || Date.now()) - thinkStart) : 0,
                    model: r.model || st.model || "", modelName: r.modelName || modelName, ms: ms, suggestions: stopped ? [] : sugg,
                    did: l.did, stopped: stopped, status: empty && !stopped && !l.did.length ? "failed" : "",
                    why: qsTr("It finished without saying anything. Try asking another way."), ref: r.ref || "",
                    help: empty ? "" : l.help, src: empty ? "" : l.src, paint: !stopped && r.paint === true, pic: null, at: Math.round(Date.now() / 1000),
                    sums: workedOut(r.sums) }
        let t
        if (retrying) {
            const versions = retrying.versions.concat([v])
            t = showVersion(Object.assign({}, retrying, { versions: versions }), versions.length - 1)
            retrying = null
        } else {
            t = showVersion({ question: l.question, handed: l.handed, at: Math.round(liveStart / 1000), versions: [v] }, 0)
        }
        turns = turns.concat([t])
        live = null; liveId = ""; liveText = ""; liveThinking = ""; liveDocs = 0; liveSlow = 0
        if (host) host.liveDone()
        if (!titled && title === "") title = Ask.fileName(turns[0].question).slice(0, 48)
        save()
        share()
        nameIt()
        composer.takeFocus()
    }
    function fail(why) {
        const l = live
        let words = why
        if (!Ai.present) words = qsTr("The professor’s AI isn’t installed on this computer.")
        else if (/org\.freedesktop|DBus|not provided/i.test(why)) words = qsTr("The professor’s AI didn’t answer. Try again in a moment.")
        if (retrying) {
            // Another answer failed: the ones there were stay
            turns = turns.concat([retrying])
            retrying = null
            toast(words)
        } else {
            const v = { answer: liveText.replace(/<think>[\s\S]*?(<\/think>|$)/g, "").trim(), docs: [], status: "failed", why: words, stopped: false,
                        suggestions: [], did: l.did, help: "", src: "", ref: "" }
            turns = turns.concat([showVersion({ question: l.question, handed: l.handed, at: Math.round(liveStart / 1000), versions: [v] }, 0)])
            // What was handed stays handed, for asking again
            if (liveText === "") handed = l.handed.map(h => Object.assign({}, h, { state: "ok" })).concat(handed)
        }
        live = null; liveId = ""; liveText = ""; liveThinking = ""; liveDocs = 0; liveSlow = 0
        if (host) host.liveDone()
    }

    // ---- the professor's pictures (PictureBox.qml) ----
    readonly property var pictures: st.pictures || ({})
    function setPic(i, patch) {
        if (i < 0 || i >= turns.length) return
        const t = turns[i]
        patchShown(i, { pic: patch === null ? null : Object.assign({}, t.pic || {}, patch) })
    }
    function picIndex(id) { return turns.findIndex(t => t.pic && t.pic.id === id) }
    function paintTurn(i) {
        const t = turns[i]
        if (!t) return
        if (!pictures.ready) { setPic(i, { state: "offer", id: "" }); Ai.refreshPicturesAddon(); return }
        const id = Ai.paint({ source: "Ask Professor", subject: t.question, answer: t.answer })
        setPic(i, { state: "words", id: id, done: 0, total: pictures.steps || 8, url: "", why: "", saved: "" })
    }
    function getPictures(i) {
        setPic(i, { state: "getting" })
        if (pictures.painter !== true && Ai.picturesAddon.system === true && Ai.picturesAddon.state !== "installing") Ai.installPicturesAddon()
        if ((pictures.needBytes || 0) > 0) Ai.getPictures()
    }
    function pictureAction(i, what) {
        const t = turns[i]
        const p = t.pic || {}
        if (what === "paint") paintTurn(i)
        else if (what === "get") getPictures(i)
        else if (what === "notNow") setPic(i, null)
        else if (what === "stop") {
            if (p.state === "getting") { Ai.cancelDownload(); setPic(i, null) }
            else Ai.stopPaint(p.id)
        } else if (what === "save" || what === "paintApp") {
            let saved = p.saved || ""
            if (saved === "") {
                saved = Ask.savePicture(p.url, t.question)
                if (saved === "") { toast(qsTr("The picture couldn’t be saved.")); return }
                setPic(i, { saved: saved })
            }
            if (what === "paintApp" && !Ask.openInPaint(saved)) toast(qsTr("Zirah Paint didn’t open."))
            else if (what === "save") toast(qsTr("Saved in Pictures › Professor."))
        } else if (what === "copy") toast(Ask.copyPicture(p.url) ? qsTr("Copied the picture.") : qsTr("The picture couldn’t be copied."))
        else if (what === "showSaved") Ask.showInFiles(p.saved || "")
    }
    onPicturesChanged: {
        if (!pictures.ready) return
        for (let i = 0; i < turns.length; ++i)
            if (turns[i].pic && turns[i].pic.state === "getting") paintTurn(i)
    }
    Connections {
        target: Ai
        function onPaintProgress(id, stage, done, total) {
            const i = view.picIndex(id)
            if (i >= 0) view.setPic(i, { state: stage, done: done, total: total })
        }
        function onPainted(id, url, info) {
            const i = view.picIndex(id)
            if (i >= 0) view.setPic(i, { state: "done", url: url, ms: info.ms || 0 })
        }
        function onPaintFailed(id, why) {
            const i = view.picIndex(id)
            if (i >= 0) view.setPic(i, why === "" ? { state: "stopped" } : { state: "failed", why: why })
        }
    }

    Connections {
        target: Ai
        function onToken(id, text) {
            if (id !== view.liveId) return
            if (view.thinkStart > 0 && view.thinkEnd === 0) view.thinkEnd = Date.now()
            view.liveText += text
        }
        function onThinking(id, text) {
            if (id !== view.liveId) return
            if (view.thinkStart === 0) view.thinkStart = Date.now()
            view.liveThinking += text
        }
        function onDone(id, result) {
            if (id === view.liveId) view.finish(result)
            else if (id === view.titleId) {
                view.titleId = ""
                const t = String(result.text || "").trim()
                if (t !== "" && !view.titled) { view.title = t; view.titled = true; view.save() }
            }
        }
        function onChose(id, picks) { if (id === view.liveId) for (const a of (picks.do || [])) view.doIt(-1, a) }
        // Slow here: the model is loaded and reading, so no longer "Waking up…"
        function onSlow(id, minutes) { if (id === view.liveId) { view.liveSlow = minutes; view.liveWaking = false } }
        function onFailed(id, why) {
            if (id === view.liveId) view.fail(why)
            else if (id === view.titleId) view.titleId = ""
        }
    }

    // ---- the professor's buttons (only on a click) ----
    function use(turnIndex, i) {
        const t = turns[turnIndex]
        const item = t.suggestions[i]
        const s = item.s
        if (s.do === "set") { doIt(turnIndex, s); used(turnIndex, i); return }
        let ok = true
        if (s.do === "page") ok = Ask.openPage(s.id)
        else if (s.do === "app") ok = Ask.openApp(s.id)
        else if (s.do === "copy") { Clipboard.copy(t.answer); toast(qsTr("Copied to the clipboard.")) }
        if (!ok) { toast(qsTr("That couldn’t be opened.")); return }
        used(turnIndex, i)
    }
    function used(turnIndex, i) {
        const t = turns[turnIndex]
        const label = t.suggestions[i].d.label
        patchShown(turnIndex, { suggestions: t.suggestions.map((x, j) => j === i ? Object.assign({}, x, { used: true }) : x) })
        if (t.ref !== "") Ai.used(t.ref, label)
        save()
    }
    // An answer's words with its long writing, for Copy, Save and Notes
    function wholeAnswer(t) {
        let a = t.answer || ""
        for (const d of (t.docs || [])) a += (a !== "" ? "\n\n" : "") + "## " + d.title + "\n\n" + d.text
        return a.trim()
    }

    // ===================================================================== the page
    StateCard {
        visible: view.blocked
        anchors.centerIn: parent
        width: parent.width
        kind: view.aiState
        why: view.st.brokenWhy || ""
        onOpenSettings: Ask.openPage("ai")
        onAddModel: view.host.openAddModel()
    }

    // ---- the header: name, project, reading room, side sheet, ⋯ ----
    Item {
        id: header
        visible: !view.blocked && !view.fresh
        width: parent.width
        height: 54
        Row {
            x: 22
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Rectangle {
                id: titleButton
                objectName: "chatTitleMenu"
                anchors.verticalCenter: parent.verticalCenter
                height: 32
                width: titleRow.implicitWidth + 16
                radius: Look.square ? 0 : 7
                color: titleMouse.containsMouse ? Look.hover : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("%1: rename, star, move or delete").arg(view.title)
                Row {
                    id: titleRow
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PathIcon { visible: view.privateChat; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: Look.muted; path: Look.icons.lock }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, header.width - 420)
                        elide: Text.ElideRight
                        text: view.privateChat ? qsTr("Private chat") : (view.title || qsTr("New chat"))
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; color: Look.muted; path: Look.icons.down }
                }
                MouseArea {
                    id: titleMouse
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { const p = titleButton.mapToItem(null, 0, titleButton.height + 4); view.host.chatMenu(p.x, p.y) }
                }
            }
            Rectangle {
                visible: view.project !== "" && !!view.projectInfo.name
                anchors.verticalCenter: parent.verticalCenter
                height: 24
                width: projRow.implicitWidth + 16
                radius: Look.square ? 0 : 6
                readonly property color hue: view.projectInfo.hue || Look.hues[0]
                color: Look.mono ? Look.paper : Look.rgba(hue, Look.dark ? 0.22 : 0.12)
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Project %1").arg(view.projectInfo.name || "")
                Row {
                    id: projRow
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2; color: Look.hueInk(parent.parent.hue); path: Look.icons.folder }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: view.projectInfo.name || ""; color: Look.hueInk(parent.parent.hue); font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
                MouseArea { objectName: "openChatProject"; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: view.host.openProject(view.project) }
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            // How full the model's reading is with this chat
            Item {
                id: roomGauge
                anchors.verticalCenter: parent.verticalCenter
                width: roomRow.implicitWidth + 12; height: 30
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Read room: %1% of what the model reads at once").arg(Math.round(view.roomUsed * 100))
                HoverHandler { id: roomHover }
                HoverTip { target: roomGauge; hovered: roomHover.hovered; text: qsTr("Read room: %1% of what the model reads at once").arg(Math.round(view.roomUsed * 100)) }
                Row {
                    id: roomRow
                    anchors.centerIn: parent
                    spacing: 7
                    Shape {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: Look.track; strokeWidth: 2.5; fillColor: "transparent"
                            PathAngleArc { centerX: 8; centerY: 8; radiusX: 6.5; radiusY: 6.5; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: view.roomUsed > 0.85 ? Look.tone("warn").fill : (Look.mono ? Look.ink : Look.primary)
                            strokeWidth: 2.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                            PathAngleArc { centerX: 8; centerY: 8; radiusX: 6.5; radiusY: 6.5; startAngle: -90; sweepAngle: 360 * view.roomUsed }
                        }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Read room"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: Math.round(view.roomUsed * 100) + "%"; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
            IconButton {
                objectName: "sideSheetToggle"
                anchors.verticalCenter: parent.verticalCenter
                icon: Look.icons.sheetPanel; iconSize: 17
                active: view.host ? view.host.sheetOpen : false
                tip: qsTr("Side sheet (Ctrl+Shift+S)")
                onClicked: view.host.toggleSheet()
            }
            IconButton {
                id: moreButton
                objectName: "chatMore"
                anchors.verticalCenter: parent.verticalCenter
                icon: Look.icons.more; iconSize: 18
                tip: qsTr("More for this chat")
                onClicked: { const p = moreButton.mapToItem(null, moreButton.width - 230, moreButton.height + 4); view.host.chatMenu(p.x, p.y) }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
    }

    // ---- the chat ----
    Item {
        id: body
        anchors.top: header.visible ? header.bottom : parent.top
        anchors.bottom: parent.bottom
        width: parent.width
        visible: !view.blocked
        readonly property real column: Math.min(width - 48, 760)

        Flickable {
            id: flick
            visible: !view.fresh
            anchors.top: parent.top
            anchors.bottom: bottomArea.top; anchors.bottomMargin: 8
            width: parent.width
            contentHeight: talk.height + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            function follow() { if (view.stick) contentY = Math.max(0, contentHeight - height) }
            onContentHeightChanged: follow()
            onHeightChanged: follow()
            onMovementEnded: view.stick = atYEnd
            Column {
                id: talk
                x: (flick.width - width) / 2
                y: 24
                width: body.column
                spacing: 22
                Repeater {
                    model: view.turns
                    delegate: Turn {
                        required property var modelData
                        required property int index
                        width: talk.width
                        question: modelData.question
                        handed: modelData.handed || []
                        answer: modelData.answer || ""
                        docs: modelData.docs || []
                        thinking: modelData.thinking || ""
                        thinkMs: modelData.thinkMs || 0
                        status: modelData.status || ""
                        why: modelData.why || ""
                        stopped: modelData.stopped === true
                        suggestions: modelData.suggestions || []
                        meta: (modelData.modelName || "") !== "" && (modelData.ms || 0) > 0
                              ? (modelData.stopped ? qsTr("%1 · stopped after %2 s") : qsTr("%1 · %2 s")).arg(modelData.modelName).arg(view.seconds(modelData.ms)) : ""
                        did: modelData.did || []
                        help: modelData.help || ""
                        src: modelData.src || ""
                        versions: (modelData.versions || []).length
                        shown: modelData.shown || 0
                        latest: index === view.turns.length - 1
                        canRetry: view.canRetry(index)
                        canAgain: view.canAgain(index)
                        canEdit: latest && view.canEditLast && !view.editing
                        keptWords: latest && view.keepWhy !== "" && !view.privateChat ? view.notKept(view.keepWhy) : ""
                        metaAction: view.keeping ? "" : view.keepAction(view.keepWhy)
                        paint: modelData.paint === true
                        pic: modelData.pic || null
                        sums: modelData.sums || []
                        onCalculatorPressed: Ask.openInCalculator((modelData.sums || []).map(x => x.sum))
                        onRetryPressed: view.retry(index)
                        onMemoryPressed: Ask.openPage("ai")
                        onAgainPressed: view.again(index)
                        onEditPressed: view.editLast()
                        onVersionPressed: (by) => view.step(index, by)
                        onCopyPressed: { Clipboard.copy(view.wholeAnswer(modelData)); view.toast(qsTr("Copied to the clipboard.")) }
                        onSavePressed: view.host.saveText(view.title || modelData.question, view.wholeAnswer(modelData))
                        onNotesPressed: view.host.toNotes(view.title || modelData.question, view.wholeAnswer(modelData))
                        onDocPressed: (d) => view.host.openDoc(index, d)
                        onMetaActionPressed: view.keepNow()
                        onPicturePressed: (what) => view.pictureAction(index, what)
                        onPickedSuggestion: (i) => view.use(index, i)
                        onUndoPressed: (j) => view.undoRow(index, j)
                        onRedoPressed: (j) => view.redoRow(index, j)
                    }
                }
                Turn {
                    visible: view.live !== null
                    width: talk.width
                    live: true
                    question: view.live ? view.live.question : ""
                    handed: view.live ? view.live.handed : []
                    did: view.live ? view.live.did : []
                    answer: view.liveSplit.text
                    docs: view.liveSplit.docs
                    thinking: view.liveThinking
                    thinkingNow: view.liveThinking !== "" && view.liveText === ""
                    thinkMs: view.thinkEnd > 0 ? view.thinkEnd - view.thinkStart : 0
                    status: answer !== "" || docs.length ? "" : (view.liveWaking || view.aiState === "starting" ? "waking" : "thinking")
                    slowMinutes: view.liveSlow
                    onDocPressed: (d) => view.host.followDoc(d)
                    onFasterPressed: view.host.openModels(view.composerItem)
                }
            }
        }
        // The top of the chat fades out under the header
        Rectangle {
            visible: flick.visible && flick.contentY > 4
            anchors.top: flick.top
            width: flick.width - 14; height: 28
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.t.cTint }
                GradientStop { position: 1; color: Qt.rgba(Qt.color(Theme.t.cTint).r, Qt.color(Theme.t.cTint).g, Qt.color(Theme.t.cTint).b, 0) }
            }
        }
        ScrollBar { visible: flick.visible; flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom }

        // ---- the new chat's page ----
        Flickable {
            id: freshFlick
            visible: view.fresh
            anchors.fill: parent
            contentHeight: Math.max(height, welcome.implicitHeight + 60)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Welcome {
                id: welcome
                width: Math.min(freshFlick.width - 48, 720)
                x: (freshFlick.width - width) / 2
                y: Math.max(24, (freshFlick.height - implicitHeight) / 2 - 10)
            }
        }
        Text {
            visible: view.fresh
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Runs only on this computer: no internet, no cloud. It can be wrong, so check what matters.")
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }

        Column {
            id: bottomArea
            anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            x: (parent.width - width) / 2
            width: body.column
            spacing: 8
            // Paused from the top bar's panel
            Rectangle {
                visible: view.paused
                width: parent.width
                height: 44
                radius: Look.ir
                color: Look.aiSoft
                border.width: 1
                border.color: Look.aiLine
                PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.4; color: Look.aiInk; path: Look.icons.pause }
                Text {
                    x: 36; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 36 - resume.width - 20
                    elide: Text.ElideRight
                    readonly property real until: view.st.pausedUntil || 0
                    readonly property int minutes: Math.max(1, Math.ceil((until - clock.now) / 60))
                    text: until > 0 ? (minutes === 1 ? qsTr("Paused for 1 more minute. It answers again after that.")
                                                     : qsTr("Paused for %1 more minutes. It answers again after that.").arg(minutes))
                                    : qsTr("Paused until you resume it.")
                    color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PushButton { id: resume; objectName: "resumeAi"; anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Resume"); onClicked: Ai.resume() }
            }
            // The composer sits here in a chat, and in the middle of a new one
            Item {
                id: composerSlot
                visible: !view.fresh
                width: parent.width
                height: view.fresh ? 0 : composer.implicitHeight
            }
        }
    }

    Composer {
        id: composer
        view: view
        big: view.fresh
        parent: view.fresh ? welcome.composerSlot : composerSlot
        width: parent ? parent.width : 0
        onPlusPressed: (x, y) => view.host.plusMenu(x, y)
        onStylePressed: (from) => view.host.openOptions(from)
        onModelPressed: (from) => view.host.openModels(from)
    }

    // The clock the pause line reads (once a minute is enough)
    QtObject { id: clock; property real now: Date.now() / 1000 }
    Timer { interval: 30000; repeat: true; running: view.paused; onTriggered: clock.now = Date.now() / 1000 }
    property bool stick: true

    // ---- files dragged over the window ----
    property var dragInfo: null     // {count, names, refused: [{name, why}], text}
    DropArea {
        anchors.fill: parent
        enabled: !view.blocked
        onEntered: (drag) => {
            if (drag.hasUrls && drag.urls.length > 0) {
                const ok = [], refused = []
                for (const u of drag.urls) {
                    const l = Ask.lookFile(String(u))
                    if (l.ok) ok.push(l); else refused.push({ name: l.name, why: l.why })
                }
                if (view.sees.files === false) view.dragInfo = { count: 0, ok: [], refused: [], off: true }
                else view.dragInfo = { count: ok.length, ok: ok, refused: refused }
                drag.accept(Qt.CopyAction)
            } else if (drag.hasText) {
                view.dragInfo = { count: 0, ok: [], refused: [], text: true, off: view.sees.selection === false }
                drag.accept(Qt.CopyAction)
            }
        }
        onExited: view.dragInfo = null
        onDropped: (drop) => {
            const info = view.dragInfo
            view.dragInfo = null
            if (info && info.off) { view.toast(info.text ? qsTr("Handing it text is off. Control Panel › Professor can turn it on.") : qsTr("Handing it files is off. Control Panel › Professor can turn it on.")); return }
            // What can't be read was said on the card: only the rest is handed
            if (drop.hasUrls) view.handFiles(drop.urls.map(u => String(u)), true)
            else if (drop.hasText) view.handText(drop.text, qsTr("Dropped text"), "drop")
            drop.accept(Qt.CopyAction)
        }
    }
    DropOverlay {
        anchors.fill: parent
        anchors.margins: 14
        anchors.topMargin: header.visible ? header.height + 12 : 14
        anchors.bottomMargin: view.fresh ? 14 : bottomArea.height + 26
        info: view.dragInfo
    }

    function focusInput() { composer.takeFocus() }
    function setQuestion(text) { composer.setText(text) }
    function openPicker() { if (canAsk) host.pickFiles() }
    readonly property alias composerItem: composer

    // ---- the new chat: greeting, the composer, starters, projects ----
    component Welcome: Column {
        id: wcol
        spacing: 16
        property alias composerSlot: slot
        // The professor, saying hello (his stand-in, a mortarboard, if his pictures aren't there)
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 104; height: 104
            radius: Look.square ? 0 : 52
            color: Look.mono ? Look.paper : Look.rgba(Look.primary, Look.dark ? 0.22 : 0.12)
            border.width: Look.mono ? 1.5 : 0; border.color: Look.ink
            clip: Look.square
            AnimatedImage {
                id: hello
                anchors.centerIn: parent
                width: 96; height: 96
                source: Picture.move("hello", Look.mono)
                sourceSize: Qt.size(192, 192)
                smooth: true; mipmap: true
                playing: visible && !Theme.reduceMotion
                visible: status === Image.Ready
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The professor, waving hello")
            }
            PathIcon { visible: !hello.visible; anchors.centerIn: parent; size: 48; lineWidth: 1.6; color: Look.mono ? Look.ink : Look.dark ? "#93C5FD" : Look.primary; path: Look.icons.mortarboard }
        }
        Column {
            width: parent.width
            spacing: 4
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                readonly property int hour: new Date().getHours()
                readonly property string part: hour < 5 ? "night" : hour < 12 ? "morning" : hour < 18 ? "afternoon" : "evening"
                text: Ask.firstName !== ""
                      ? (part === "morning" ? qsTr("Good morning, %1. What shall we work on?") : part === "afternoon" ? qsTr("Good afternoon, %1. What shall we work on?")
                         : qsTr("Good evening, %1. What shall we work on?")).arg(Ask.firstName)
                      : (part === "morning" ? qsTr("Good morning. What shall we work on?") : part === "afternoon" ? qsTr("Good afternoon. What shall we work on?")
                         : qsTr("Good evening. What shall we work on?"))
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: view.project !== "" && view.projectInfo.name ? qsTr("A new chat in %1: it starts with the project’s instructions and files.").arg(view.projectInfo.name)
                      : view.privateChat ? qsTr("A private chat: not kept and not in the list. It’s gone when you close it.")
                      : qsTr("The professor answers here, on this computer. Nothing you ask leaves it.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
        }
        Item { id: slot; width: parent.width; height: composer.implicitHeight }
        // Starters: as tall as the tallest one's words (Urdu's lines and a larger text size need more)
        Row {
            id: starters
            width: parent.width
            spacing: 10
            readonly property real tallest: {
                let m = 0
                for (let i = 0; i < children.length; ++i)
                    if (children[i].need !== undefined) m = Math.max(m, children[i].need)
                return m
            }
            Repeater {
                model: [
                    { id: "starterFile", title: qsTr("Explain a file"), sub: qsTr("Hand it a letter, a PDF or a picture of a page"), hue: "#2563EB", icon: Look.icons.doc, ask: "" },
                    { id: "starterWrite", title: qsTr("Write something"), sub: qsTr("An email, a letter, a cover letter, a toast"), hue: "#7C3AED", icon: Look.icons.edit, ask: qsTr("Help me write ") },
                    { id: "starterPlan", title: qsTr("Make a plan"), sub: qsTr("A trip, a week of meals, a garden"), hue: "#16A34A", icon: Look.icons.cal, ask: qsTr("Make a plan for ") },
                    { id: "starterZirah", title: qsTr("Help with Zirah"), sub: qsTr("Settings, apps, shortcuts: it can do them, with Undo"), hue: "#D97706", icon: Look.icons.info, ask: qsTr("How do I ") }
                ]
                delegate: Rectangle {
                    id: starter
                    required property var modelData
                    objectName: modelData.id
                    width: (wcol.width - 30) / 4
                    height: Math.max(116, starters.tallest)
                    readonly property real need: starterCol.implicitHeight + 28
                    radius: Look.square ? 0 : 10
                    readonly property color hue: modelData.hue
                    color: Look.mono ? Look.paper : Look.classic ? (starterMouse.containsMouse ? Look.hover : Look.tile)
                         : Look.rgba(hue, Look.dark ? (starterMouse.containsMouse ? 0.24 : 0.16) : (starterMouse.containsMouse ? 0.14 : 0.08))
                    border.width: 1
                    border.color: Look.mono ? Look.ink : Look.classic ? Look.tileBorder : Look.rgba(hue, Look.dark ? 0.45 : 0.3)
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.title + ": " + modelData.sub
                    Column {
                        id: starterCol
                        x: 13; y: 14
                        width: parent.width - 26
                        spacing: 6
                        PathIcon { size: 17; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.hueInk(starter.hue); path: starter.modelData.icon }
                        Text { width: parent.width; elide: Text.ElideRight; text: starter.modelData.title; color: Look.mono ? Look.ink : Look.hueInk(starter.hue); font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: starter.modelData.sub; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea {
                        id: starterMouse
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: starter.modelData.ask === "" ? view.openPicker() : view.setQuestion(starter.modelData.ask)
                    }
                }
            }
        }
        // Start in a project
        Flow {
            visible: AiHistory.projects.length > 0 && view.project === ""
            width: parent.width
            spacing: 8
            Text { height: 28; verticalAlignment: Text.AlignVCenter; text: qsTr("Start in a project:"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Repeater {
                model: AiHistory.projects.slice(0, 5)
                delegate: Rectangle {
                    id: pchip
                    required property var modelData
                    objectName: "startInProject"
                    height: 28
                    width: pRow.implicitWidth + 22
                    radius: Look.square ? 0 : 14
                    color: pMouse.containsMouse ? Look.hover : Look.tile
                    border.width: 1; border.color: Look.tileBorder
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Start a chat in %1").arg(modelData.name)
                    Row {
                        id: pRow
                        x: 11; anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: Look.square ? 0 : 4; color: Look.mono ? Look.ink : (pchip.modelData.hue || Look.hues[0]) }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: pchip.modelData.name; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: (pchip.modelData.chats || 0) === 1 ? qsTr("1 chat") : qsTr("%n chats", "", pchip.modelData.chats || 0); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea { id: pMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { view.project = pchip.modelData.id; composer.takeFocus() } }
                }
            }
        }
    }

    // ---- the card while files are dragged over (board AIWindow "Files") ----
    component DropOverlay: Rectangle {
        id: drop
        property var info: null
        readonly property bool off: info !== null && info.off === true
        readonly property bool none: info !== null && !info.text && (info.count || 0) === 0
        visible: info !== null
        radius: Look.r
        color: Look.mono ? Look.paper : Look.unix ? "#C9CDD8" : Look.gray ? "#ECECF8"
             : Look.dark ? Qt.rgba(24 / 255, 24 / 255, 27 / 255, 0.9) : Qt.rgba(1, 1, 1, 0.86)
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: drop.off || drop.none ? Look.tone("warn").fill : (Look.mono ? Look.ink : Look.primary)
                strokeWidth: 2
                strokeStyle: ShapePath.DashLine
                dashPattern: [4, 3]
                fillColor: "transparent"
                PathRectangle { x: 1; y: 1; width: drop.width - 2; height: drop.height - 2; radius: Look.r }
            }
        }
        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 560)
            spacing: 10
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                Repeater {
                    model: [Look.icons.doc, Look.icons.image, Look.icons.code]
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: 50; height: 56
                        radius: Look.square ? 0 : 9
                        rotation: (index - 1) * 6
                        color: Look.mono ? Look.paper : Look.dark ? "#2A2A2E" : "#FFFFFF"
                        border.width: 1; border.color: Look.tileBorder
                        PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: modelData }
                    }
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                readonly property var i: drop.info || ({})
                text: drop.off ? qsTr("Handing it files is off")
                    : i.text ? qsTr("Drop to hand the text to the professor")
                    : (i.count || 0) === 0 ? qsTr("The professor can’t read these")
                    : (i.count === 1 ? qsTr("Drop to hand %1 to the professor").arg(i.ok[0].name) : qsTr("Drop to hand these %1 to the professor").arg(i.count))
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: drop.off ? qsTr("Control Panel › Professor can turn it on.")
                    : qsTr("Text, code and Markdown; PDF; Word, LibreOffice and spreadsheets; pictures (the words in them, English, Urdu and Pashto). Zirah’s walled readers read them here: nothing leaves this computer.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                lineHeight: 1.12
            }
            // What stays out, and why
            Repeater {
                model: drop.info && !drop.off ? (drop.info.refused || []).slice(0, 3) : []
                delegate: Rectangle {
                    required property var modelData
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, outText.implicitWidth + 44)
                    height: outText.implicitHeight + 12
                    radius: Look.square ? 0 : 6
                    color: Look.tone("bad").soft
                    PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; color: Look.tone("bad").ink; path: Look.icons.x }
                    Text {
                        id: outText
                        x: 30; anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.parent.width - 44)
                        wrapMode: Text.Wrap
                        text: qsTr("%1 stays out: %2").arg(modelData.name).arg(modelData.why)
                        color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
    }
}
