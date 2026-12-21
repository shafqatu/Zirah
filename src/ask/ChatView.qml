import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import "ProfessorFacts.js" as Facts

// The conversation (board AIDesktop "An answer" and "Handing it things"): the
// questions and answers, what's being handed, the warning about text that
// gives orders, the field to ask in, and the drop target for text files.
// Each question goes to the assistant with the conversation so far (as much
// of it as the model can read at once), what Zirah looked up for it (Zirah
// Help's pages: ProfessorFacts.js) and the list of what Zirah can do; what the
// person asked to have done is done at once by the desktop, each with an Undo
// (16 Dec 2026, one professor); each finished answer is kept in the person's
// history. The conversation is the one his card in the top bar shows too
// (professorchat.h): "Open in a window" there carries on here, and back.
Item {
    id: chat
    property var host: null                 // Main.qml: toast(), confirm, openPage()

    // ---- the assistant's state ----
    readonly property var st: Ai.status
    // checking (before the first answer), absent, off, nomodel, asleep, starting, ready, working, paused, broken
    readonly property string aiState: !Ai.checked ? "checking" : !Ai.present ? "absent" : !Ai.on ? "off" : (st.state || "off")
    // "broken": the last start failed; asking again makes the service try afresh
    readonly property bool blocked: ["absent", "off", "nomodel"].includes(aiState)
    readonly property bool paused: aiState === "paused"
    readonly property bool canAsk: !blocked && !paused && aiState !== "checking"
    readonly property string modelName: {
        const models = st.models || []
        for (const m of models) if (m.id === st.model) return m.name
        return ""
    }
    readonly property var sees: st.sees || ({})

    // ---- the conversation ----
    // Finished: {question, handed, answer, status, why, stopped, suggestions: [{s, d, used}], meta, ref, histId, source, kind,
    //            did: [{a, said, sub, state, why, undo, ticket}], help, src}
    property var turns: []
    // Handed, waiting for the next question: {kind, label, size, bytes, text, cut, from}
    property var handed: []
    // The question being answered
    property string liveId: ""
    property var live: null
    property string liveText: ""
    property double liveStart: 0
    readonly property bool answering: liveId !== ""
    // The assistant was asleep when asked: it loads first
    property bool liveWaking: false

    readonly property int handedChars: handed.reduce((n, h) => n + (h.size || 0), 0)
    readonly property int room: Ask.handLimit - handedChars
    // Text in a file or a selection can try to give orders: the board's warning
    readonly property bool showWarning: handed.length > 0 || (turns.length > 0 && turns[turns.length - 1].handed.length > 0)
                                        || (live !== null && live.handed.length > 0)

    function toast(text) { if (host) host.toast(text) }

    // ---- handing things over ----
    function hand(item) {
        if (!item.ok) { toast(item.why); return false }
        if (item.kind === "file" && sees.files === false) { toast(qsTr("Handing it files is off. Control Panel › Professor can turn it on.")); return false }
        if (item.kind === "text" && sees.selection === false) { toast(qsTr("Handing it selected text is off. Control Panel › Professor can turn it on.")); return false }
        handed = handed.concat([item])
        if (item.cut) toast(qsTr("Only the first %1 went to it: the assistant can read about %2 characters at once.").arg(Ask.chars(item.size)).arg(Ask.handLimit.toLocaleString(Qt.locale(), "f", 0)))
        input.forceActiveFocus()
        return true
    }
    function handFile(url) { return hand(Ask.readFile(url, room)) }
    function handSelection() { return hand(Ask.selection(room)) }
    function handText(text, label) {
        let t = String(text).trim()
        const cut = t.length > room
        if (cut) t = t.slice(0, Math.max(0, room))
        return hand({ ok: t.length > 0, why: qsTr("There’s no room for more. Take something back first."), kind: "text", label: label, size: t.length, text: t, cut: cut, from: "drop" })
    }
    function takeBack(i) { const h = handed.slice(); h.splice(i, 1); handed = h }

    // ---- asking ----
    // What the model reads for one question: what was handed (between marks,
    // so it reads as material, not as the person's words), then the question
    function userContent(question, items) {
        let s = ""
        for (const h of items)
            s += h.label + (h.kind === "file" ? qsTr(" (a file the person handed you)") : qsTr(" (text the person handed you)")) + ":\n\"\"\"\n" + h.text + "\n\"\"\"\n\n"
        return s + question
    }
    // The conversation so far, newest kept first, as much as fits
    function messages(question, items) {
        const now = { role: "user", content: userContent(question, items) }
        let budget = Ask.handLimit + 2000 - now.content.length
        const earlier = []
        for (let i = turns.length - 1; i >= 0; --i) {
            const t = turns[i]
            if (t.status === "failed" || t.answer === "") continue
            const u = userContent(t.question, t.handed)
            if (u.length + t.answer.length > budget) break
            budget -= u.length + t.answer.length
            earlier.unshift({ role: "user", content: u }, { role: "assistant", content: t.answer })
        }
        return earlier.concat([now])
    }
    function send(text) {
        const question = String(text || "").trim()
        if (question === "" || answering) return
        if (!canAsk) { toast(paused ? qsTr("The professor’s AI is paused. Resume it to ask.") : qsTr("The professor’s AI can’t answer now.")); return }
        const items = handed
        const fromSelection = items.some(h => h.kind === "text" && h.from === "selection")
        const source = fromSelection && Ask.fromApp !== "" ? Ask.fromApp : "Professor"
        const kind = items.some(h => h.kind === "file") ? "file" : (items.length ? "text" : "typed")
        const looked = Facts.forQuestion(question)
        live = { question: question, handed: items, source: source, kind: kind, did: [], help: looked.help,
                 src: looked.help !== "" ? Facts.page(looked.help).q : "" }
        liveText = ""
        liveStart = Date.now()
        liveWaking = aiState === "asleep" || aiState === "starting"
        handed = []
        input.text = ""
        stick = true
        liveId = Ai.ask({
            source: source, kind: kind, purpose: "chat",
            handed: items.map(h => ({ kind: h.kind, label: h.label, size: h.size })),
            messages: messages(question, items),
            facts: looked.facts,
            suggest: Ai.suggestCatalog()
        })
    }
    function stop() { if (answering) Ai.stop(liveId) }
    // The last answer failed: ask it once more, as it was (what was handed is
    // handed again). Not when something was done for it: that would do it twice.
    function canRetry(i) {
        const t = turns[i]
        return !!t && i === turns.length - 1 && t.status === "failed" && !(t.did || []).length && !answering && canAsk
    }
    function again(i) {
        if (!canRetry(i)) return
        const t = turns[i]
        const list = turns.slice()
        list.splice(i, 1)
        turns = list
        // fail() handed them back already when nothing was shown
        if (t.answer !== "") handed = t.handed.concat(handed)
        send(t.question)
    }
    function newConversation() {
        if (answering) stop()
        // Pictures still being painted for this conversation stop too
        for (const t of turns) if (t.pic && t.pic.id && ["words", "waiting", "painting", "finishing"].includes(t.pic.state)) Ai.stopPaint(t.pic.id)
        turns = []; handed = []; live = null; liveId = ""; liveText = ""
        input.text = ""
        input.forceActiveFocus()
        convId = Date.now().toString(36)
        share()
    }

    // ---- one conversation with his card (professorchat.h) ----
    property string convId: ""
    property double sharedAt: 0
    // His card's turns, carried on here ("Open in a window")
    function carryOn() {
        const c = Ask.conversation()
        if (!c.at || answering) return
        convId = c.id || ""
        sharedAt = c.at
        turns = (c.turns || []).map(x => ({
            question: x.q || "", handed: [], answer: x.a || "", status: "", why: "", stopped: false,
            suggestions: (x.place && (x.place.page || x.place.app) ? [x.place.page ? { do: "page", id: x.place.page } : { do: "app", id: x.place.app }] : [])
                         .map(a => ({ s: a, d: Ai.describe(a), used: false }))
                         .concat((x.buttons || []).map(b => ({ s: b.s, d: b.d, used: false })))
                         .concat(x.a ? [{ s: { do: "copy" }, d: Ai.describe({ do: "copy" }), used: false }] : []),
            meta: x.fromAi ? (x.model ? qsTr("Answered on this computer by %1").arg(x.model) : qsTr("Answered on this computer")) : qsTr("From Zirah Help"),
            ref: "", histId: "", source: "Professor", kind: "typed", did: x.did || [], help: x.help || "", src: x.src || "",
            fromAi: !!x.fromAi, place: x.place || null, placeLabel: x.placeLabel || "", paint: !!x.paint, pic: null }))
        stick = true
        // His card's Paint it: painted here, where the picture has room
        const p = (c.turns || []).findIndex(x => x.paintNow)
        if (p >= 0) Qt.callLater(() => chat.paintTurn(p))
    }
    // What his card reads when it opens next
    function share() {
        if (convId === "") convId = Date.now().toString(36)
        sharedAt = Date.now()
        Ask.saveConversation({ id: convId, at: sharedAt, from: "window",
                               turns: turns.filter(t => t.handed.length === 0 && t.status !== "failed").map(t => ({
                                   q: t.question, a: t.answer, help: t.help || "", src: t.src || "", fromAi: t.fromAi !== false, at: Date.now(),
                                   paint: !!t.paint,
                                   place: t.place || null, placeLabel: t.placeLabel || "",
                                   model: modelName, did: (t.did || []).filter(d => d.state === "done" || d.state === "undone"),
                                   buttons: (t.suggestions || []).filter(x => x.s.do !== "copy" && !(t.place && ((x.s.do === "page" && x.s.id === t.place.page)
                                                                                                   || (x.s.do === "app" && x.s.id === t.place.app))))
                                                                 .map(x => ({ s: x.s, d: x.d })) })) })
    }

    // ---- doing things: the desktop does them (Ask.professorDo), each with an Undo ----
    // The turn: -1 the live one
    function doIt(turnIndex, action) {
        const d = Ai.describe(action)
        const row = { a: action, ticket: Ask.professorDo(action), state: "pend", said: d.done || d.label || qsTr("Doing it…"), sub: d.sub || "", undo: null, why: "" }
        if (turnIndex < 0) { if (live) live = Object.assign({}, live, { did: live.did.concat([row]) }); return }
        setDid(turnIndex, (turns[turnIndex].did || []).concat([row]))
    }
    function setDid(turnIndex, did) {
        const list = turns.slice()
        list[turnIndex] = Object.assign({}, list[turnIndex], { did: did })
        turns = list
    }
    function patchRow(turnIndex, j, patch) {
        const src = turnIndex < 0 ? live.did : turns[turnIndex].did
        const did = src.slice()
        did[j] = Object.assign({}, did[j], patch)
        if (turnIndex < 0) live = Object.assign({}, live, { did: did })
        else setDid(turnIndex, did)
    }
    function undoRow(turnIndex, j) {
        const row = turns[turnIndex].did[j]
        if (row.undo) patchRow(turnIndex, j, { ticket: Ask.professorDo(row.undo), state: "undoing" })
    }
    function redoRow(turnIndex, j) { patchRow(turnIndex, j, { ticket: Ask.professorDo(turns[turnIndex].did[j].a), state: "pend" }) }
    Connections {
        target: Ask
        function onProfessorDone(ticket, r) {
            const places = [-1].concat(chat.turns.map((t, i) => i))
            for (const i of places) {
                const did = i < 0 ? (chat.live ? chat.live.did : []) : (chat.turns[i].did || [])
                for (let j = 0; j < did.length; ++j) {
                    if (did[j].ticket !== ticket) continue
                    const was = did[j].state
                    if (!r.ok) chat.patchRow(i, j, { state: was === "undoing" ? "done" : "failed", why: r.why || qsTr("That didn’t work.") })
                    else if (was === "undoing") chat.patchRow(i, j, { state: "undone", why: "" })
                    else chat.patchRow(i, j, { state: "done", said: r.said || did[j].said, sub: r.sub || did[j].sub,
                                               undo: Object.keys(r.undo || {}).length ? r.undo : null, why: "" })
                    if (i >= 0) chat.share()
                    return
                }
            }
        }
    }
    // Why an answer wasn't kept, and what would keep it
    function notKept(why) {
        return why === "closed" ? qsTr("not kept: your keyring is closed")
             : why === "denied" ? qsTr("not kept: Ask Professor may not use the history’s key yet")
             : qsTr("not kept: the keyring didn’t answer")
    }
    function keepAction(why) { return why === "closed" ? qsTr("Open it and keep this") : why === "denied" ? qsTr("Allow and keep this") : "" }
    // The keyring's own prompt; then the answers waiting are kept
    property bool keeping: false
    function keepNow() {
        if (keeping) return
        keeping = true
        AiHistory.unlock()
    }
    Connections {
        target: AiHistory
        function onUnlocked(ok) {
            chat.keeping = false
            if (!ok) { chat.toast(qsTr("Not kept: the keyring stayed closed.")); return }
            const list = chat.turns.slice()
            let n = 0
            for (let i = 0; i < list.length; ++i) {
                const t = list[i]
                if (!t.pending) continue
                const id = AiHistory.add(t.pending)
                if (id === "") continue
                const meta = t.meta.slice(0, t.meta.lastIndexOf(" · ")) + " · " + chat.keepWords(AiHistory.keepDays)
                list[i] = Object.assign({}, t, { histId: id, pending: null, metaAction: "", meta: meta })
                ++n
            }
            chat.turns = list
            if (n) chat.toast(n === 1 ? qsTr("Kept.") : qsTr("%1 answers kept.").arg(n))
        }
    }
    function keepWords(days) {
        return days === 1 ? qsTr("kept in your history for a day") : days === 7 ? qsTr("kept in your history for a week")
                                                                     : qsTr("kept in your history for %1 days").arg(days)
    }
    function seconds(ms) { return (Math.max(0, ms) / 1000).toFixed(1) }

    function finish(r) {
        const l = live
        const answer = String(r.text !== undefined && r.text !== "" ? r.text : liveText).replace(/<think>[\s\S]*?(<\/think>|$)/g, "").trim()
        const stopped = r.stopped === true
        const ms = r.ms !== undefined ? r.ms : Date.now() - liveStart
        // Only what the catalogue has, as words: describe() is empty for anything else
        const sugg = []
        for (const s of (r.suggestions || [])) {
            const d = Ai.describe(s)
            if (d && d.label && s.do !== "copy" && sugg.length < 3) sugg.push({ s: s, d: d, used: false })
        }
        // Copy is always there, last, not a guess of the model's
        if (answer !== "") sugg.push({ s: { do: "copy" }, d: Ai.describe({ do: "copy" }), used: false })
        let histId = ""
        let meta = ""
        let pending = null
        let metaAction = ""
        const who = r.modelName || modelName
        if (stopped) {
            meta = qsTr("You stopped it after %1 s · not kept").arg(seconds(ms))
        } else {
            const entry = { source: l.source, kind: l.kind, question: l.question,
                            handed: l.handed.map(h => ({ kind: h.kind, label: h.label, size: h.size, text: h.text })),
                            answer: answer, model: r.model || st.model || "", modelName: who, ms: ms, suggestions: r.suggestions || [] }
            if (answer !== "" && AiHistory.keepDays > 0) histId = AiHistory.add(entry)
            let kept = AiHistory.keepDays === 0 ? qsTr("not kept") : keepWords(AiHistory.keepDays)
            // Not kept for want of its key: say why, and offer the keyring's own prompt
            if (answer !== "" && AiHistory.keepDays > 0 && histId === "") {
                pending = entry
                kept = notKept(AiHistory.keyWhy)
                metaAction = keepAction(AiHistory.keyWhy)
            }
            meta = qsTr("Answered on this computer by %1 in %2 s").arg(who).arg(seconds(ms)) + " · " + kept
        }
        turns = turns.concat([{ question: l.question, handed: l.handed, answer: answer, status: answer === "" && !stopped && !l.did.length ? "failed" : "",
                                why: qsTr("It finished without saying anything. Try asking another way."), stopped: stopped,
                                suggestions: stopped ? [] : sugg, meta: meta, ref: r.ref || "", histId: histId, source: l.source, kind: l.kind,
                                did: l.did, help: answer !== "" ? l.help : "", src: answer !== "" ? l.src : "",
                                pending: pending, metaAction: metaAction, paint: !stopped && r.paint === true, pic: null }])
        live = null; liveId = ""; liveText = ""
        share()
        input.forceActiveFocus()
    }
    function fail(why) {
        const l = live
        let words = why
        if (!Ai.present) words = qsTr("The professor’s AI isn’t installed on this computer.")
        else if (/org\.freedesktop|DBus|not provided/i.test(why)) words = qsTr("The professor’s AI didn’t answer. Try again in a moment.")
        turns = turns.concat([{ question: l.question, handed: l.handed, answer: liveText, status: "failed", why: words, stopped: false,
                                suggestions: [], meta: "", ref: "", histId: "", source: l.source, kind: l.kind, did: l.did, help: "", src: "" }])
        // What was handed stays handed, for asking again
        if (liveText === "") handed = l.handed.concat(handed)
        live = null; liveId = ""; liveText = ""
    }
    // ---- the professor's pictures (PictureBox.qml) ----
    readonly property var pictures: st.pictures || ({})
    function setPic(i, patch) {
        if (i < 0 || i >= turns.length) return
        const list = turns.slice()
        const t = Object.assign({}, list[i])
        t.pic = patch === null ? null : Object.assign({}, t.pic || {}, patch)
        list[i] = t
        turns = list
    }
    function picIndex(id) { return turns.findIndex(t => t.pic && t.pic.id === id) }
    // Paint it: at once when everything's here; else what has to come first, with the person's OK
    function paintTurn(i) {
        const t = turns[i]
        if (!t) return
        if (!pictures.ready) { setPic(i, { state: "offer", id: "" }); Ai.refreshPicturesAddon(); return }
        const id = Ai.paint({ source: "Ask Professor", subject: t.question, answer: t.answer })
        setPic(i, { state: "words", id: id, done: 0, total: pictures.steps || 8, url: "", why: "", saved: "" })
    }
    // The person's OK: the add-on (through Zirah's updates, an administrator's
    // password) and the files (the professor's downloads); painted once both are here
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
    // Everything came: the pictures waiting for it are painted
    onPicturesChanged: {
        if (!pictures.ready) return
        for (let i = 0; i < turns.length; ++i)
            if (turns[i].pic && turns[i].pic.state === "getting") paintTurn(i)
    }
    Connections {
        target: Ai
        function onPaintProgress(id, stage, done, total) {
            const i = chat.picIndex(id)
            if (i >= 0) chat.setPic(i, { state: stage, done: done, total: total })
        }
        function onPainted(id, url, info) {
            const i = chat.picIndex(id)
            if (i >= 0) chat.setPic(i, { state: "done", url: url, ms: info.ms || 0 })
        }
        function onPaintFailed(id, why) {
            const i = chat.picIndex(id)
            if (i >= 0) chat.setPic(i, why === "" ? { state: "stopped" } : { state: "failed", why: why })
        }
    }

    Connections {
        target: Ai
        function onToken(id, text) { if (id === chat.liveId) chat.liveText += text }
        function onDone(id, result) { if (id === chat.liveId) chat.finish(result) }
        // Asked to do something: done at once, before the answer
        function onChose(id, picks) { if (id === chat.liveId) for (const a of (picks.do || [])) chat.doIt(-1, a) }
        function onFailed(id, why) { if (id === chat.liveId) chat.fail(why) }
    }

    // ---- using a suggestion (only on a click) ----
    // A setting is done at once, with an Undo under the answer: pressing it is asking
    function use(turnIndex, i) {
        const t = turns[turnIndex]
        const item = t.suggestions[i]
        const s = item.s, d = item.d
        if (s.do === "set") {
            doIt(turnIndex, s)
            used(turnIndex, i)
            return
        }
        let ok = true
        if (s.do === "page") ok = Ask.openPage(s.id)
        else if (s.do === "app") ok = Ask.openApp(s.id)
        else if (s.do === "copy") { Clipboard.copy(t.answer); toast(qsTr("Copied to the clipboard.")) }
        if (!ok) { toast(qsTr("That couldn’t be opened.")); return }
        used(turnIndex, i)
    }
    // Every used suggestion goes in the AI log (the service) and the history
    function used(turnIndex, i) {
        const list = turns.slice()
        const t = Object.assign({}, list[turnIndex])
        const label = t.suggestions[i].d.label
        t.suggestions = t.suggestions.map((x, j) => j === i ? Object.assign({}, x, { used: true }) : x)
        list[turnIndex] = t
        turns = list
        if (t.ref !== "") Ai.used(t.ref, label)
        if (t.histId !== "") AiHistory.markUsed(t.histId, label)
    }

    // ---- the page ----
    StateCard {
        visible: chat.blocked
        anchors.centerIn: parent
        width: parent.width
        kind: chat.aiState
        why: chat.st.brokenWhy || ""
        onOpenSettings: Ask.openPage("ai")
    }

    Item {
        anchors.fill: parent
        anchors.leftMargin: 18; anchors.rightMargin: 18; anchors.topMargin: 16; anchors.bottomMargin: 12
        visible: !chat.blocked

        // The conversation, or what to ask before there is one
        Flickable {
            id: flick
            anchors.top: parent.top
            anchors.bottom: bottomArea.top; anchors.bottomMargin: 10
            width: parent.width
            contentHeight: talk.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // Follows the answer as it grows, unless the person scrolled up; the welcome stays at its top
            readonly property bool talking: chat.turns.length > 0 || chat.live !== null
            function follow() { contentY = talking && chat.stick ? Math.max(0, contentHeight - height) : (talking ? contentY : 0) }
            onContentHeightChanged: follow()
            onHeightChanged: follow()
            onTalkingChanged: follow()
            onMovementEnded: chat.stick = atYEnd
            Column {
                id: talk
                width: flick.width - 14
                spacing: 18
                Welcome {
                    visible: chat.turns.length === 0 && chat.live === null
                    width: parent.width
                    height: Math.max(implicitHeight, flick.height)
                }
                Repeater {
                    model: chat.turns
                    delegate: Turn {
                        required property var modelData
                        required property int index
                        width: talk.width
                        question: modelData.question
                        handed: modelData.handed
                        answer: modelData.answer
                        status: modelData.status
                        why: modelData.why
                        stopped: modelData.stopped
                        suggestions: modelData.suggestions
                        meta: modelData.meta
                        did: modelData.did || []
                        help: modelData.help || ""
                        src: modelData.src || ""
                        canRetry: chat.canRetry(index)
                        metaAction: chat.keeping ? "" : (modelData.metaAction || "")
                        onMetaActionPressed: chat.keepNow()
                        onRetryPressed: chat.again(index)
                        paint: modelData.paint === true
                        pic: modelData.pic || null
                        onPicturePressed: (what) => chat.pictureAction(index, what)
                        onPickedSuggestion: (i) => chat.use(index, i)
                        onUndoPressed: (j) => chat.undoRow(index, j)
                        onRedoPressed: (j) => chat.redoRow(index, j)
                    }
                }
                Turn {
                    visible: chat.live !== null
                    width: talk.width
                    live: true
                    question: chat.live ? chat.live.question : ""
                    handed: chat.live ? chat.live.handed : []
                    did: chat.live ? chat.live.did : []
                    answer: chat.liveText.replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/^\s+/, "")
                    status: answer !== "" ? "" : (chat.liveWaking || chat.aiState === "starting" ? "waking" : "thinking")
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom }

        Column {
            id: bottomArea
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 10

            // Text in a file can give orders: say what that can and can't do
            Rectangle {
                visible: chat.showWarning
                width: parent.width
                height: warnRow.implicitHeight + 16
                radius: Look.ir
                color: Look.tone("warn").soft
                border.width: 1
                border.color: Look.tone("warn").line
                Row {
                    id: warnRow
                    x: 11; y: 8
                    width: parent.width - 22
                    spacing: 8
                    PathIcon { y: 1; size: 14; lineWidth: 2.2; color: Look.tone("warn").ink; path: Look.icons.warn }
                    Text {
                        width: parent.width - 22
                        wrapMode: Text.Wrap
                        text: qsTr("Text in a file can try to give the assistant orders. That can’t do harm here: its answers are words and suggestions, and you decide what to click.")
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        lineHeight: 1.1
                    }
                }
            }

            // Paused from the top bar's panel
            Rectangle {
                visible: chat.paused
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
                    readonly property real until: chat.st.pausedUntil || 0
                    readonly property int minutes: Math.max(1, Math.ceil((until - clock.now) / 60))
                    text: until > 0 ? (minutes === 1 ? qsTr("Paused for 1 more minute. It answers again after that.")
                                                     : qsTr("Paused for %1 more minutes. It answers again after that.").arg(minutes))
                                    : qsTr("Paused until you resume it.")
                    color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PushButton { id: resume; anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Resume"); onClicked: Ai.resume() }
            }

            // What's handed for the next question; each can be taken back
            Flow {
                visible: chat.handed.length > 0
                width: parent.width
                spacing: 6
                Text {
                    height: 24; verticalAlignment: Text.AlignVCenter
                    text: qsTr("Handed to it:")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Repeater {
                    model: chat.handed
                    delegate: HandedChip {
                        required property var modelData
                        required property int index
                        item: modelData
                        onRemoved: chat.takeBack(index)
                    }
                }
            }

            // The question
            Rectangle {
                id: field
                width: parent.width
                height: 40
                radius: Theme.c.fieldRadius
                color: Theme.c.fieldBg
                border.width: input.activeFocus && !Theme.c.square ? 2 : 1
                border.color: input.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                opacity: chat.canAsk || chat.answering ? 1 : 0.6
                TextInput {
                    id: input
                    x: 12
                    width: parent.width - 12 - tools.width - 8
                    height: parent.height
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    enabled: chat.canAsk
                    color: Theme.c.fieldText
                    selectionColor: Theme.c.accent
                    selectedTextColor: "#FFFFFF"
                    selectByMouse: true
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                    Accessible.name: qsTr("Your question")
                    Keys.onReturnPressed: chat.send(text)
                    Keys.onEnterPressed: chat.send(text)
                    Keys.onEscapePressed: chat.stop()
                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        visible: input.text === "" && !input.preeditText
                        elide: Text.ElideRight
                        text: chat.paused ? qsTr("Paused. Resume it to ask.")
                            : chat.handed.length > 0 ? qsTr("Ask about what you handed it…")
                            : chat.turns.length > 0 ? qsTr("Ask a follow-up, or tell me to do something…") : qsTr("Ask, or tell me to do something…")
                        color: Theme.c.muted
                        font: input.font
                    }
                    SpellCheck { field: "ask/question"; place: qsTr("Ask Professor’s question"); app: "Ask Professor" }
                }
                Row {
                    id: tools
                    anchors.right: parent.right; anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    IconButton {
                        anchors.verticalCenter: parent.verticalCenter
                        icon: Look.icons.clip; iconSize: 17; color: Theme.c.muted
                        tip: qsTr("Hand it a text file")
                        enabled: chat.canAsk
                        onClicked: picker.open()
                    }
                    // Ask, or Stop while it answers
                    Rectangle {
                        id: sendButton
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30
                        radius: Look.ir
                        readonly property bool ready: chat.answering || (input.text.trim() !== "" && chat.canAsk)
                        color: Look.mono ? (ready ? Look.ink : Look.paper) : chat.answering ? Look.aiMid : Look.qBg
                        border.width: Theme.t.pBorder !== "transparent" || Look.mono ? 1 : 0
                        border.color: Look.mono ? Look.ink : Theme.t.pBorder
                        opacity: ready ? 1 : 0.45
                        Accessible.role: Accessible.Button
                        Accessible.name: chat.answering ? qsTr("Stop") : qsTr("Ask")
                        PathIcon {
                            anchors.centerIn: parent
                            size: 15; lineWidth: 2.2
                            color: Look.mono ? (sendButton.ready ? Look.paper : Look.ink) : "#FFFFFF"
                            path: chat.answering ? Look.icons.stop : Look.icons.send
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: chat.answering ? chat.stop() : chat.send(input.text)
                        }
                    }
                }
            }
        }
    }

    // The clock the pause line reads (once a minute is enough)
    QtObject { id: clock; property real now: Date.now() / 1000 }
    Timer { interval: 30000; repeat: true; running: chat.paused; onTriggered: clock.now = Date.now() / 1000 }
    property bool stick: true

    // ---- a file dragged over the window ----
    property var dragInfo: null     // {name, bytes, folder, why, text}
    DropArea {
        anchors.fill: parent
        enabled: !chat.blocked
        onEntered: (drag) => {
            if (drag.hasUrls && drag.urls.length > 0) {
                const p = Ask.peekFile(String(drag.urls[0]))
                if (chat.sees.files === false) p.why = qsTr("Handing it files is off. Control Panel › Professor can turn it on.")
                if (drag.urls.length > 1 && p.why === "") p.extra = drag.urls.length - 1
                chat.dragInfo = p
                drag.accept(Qt.CopyAction)
            } else if (drag.hasText) {
                chat.dragInfo = { name: "", text: true, why: chat.sees.selection === false ? qsTr("Handing it text is off. Control Panel › Professor can turn it on.") : "" }
                drag.accept(Qt.CopyAction)
            }
        }
        onExited: chat.dragInfo = null
        onDropped: (drop) => {
            const info = chat.dragInfo
            chat.dragInfo = null
            if (info && info.why) { chat.toast(info.why); return }
            if (drop.hasUrls) for (const u of drop.urls) chat.handFile(String(u))
            else if (drop.hasText) chat.handText(drop.text, qsTr("Dropped text"))
            drop.accept(Qt.CopyAction)
        }
    }
    DropCard {
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: 10; anchors.rightMargin: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 60
        info: chat.dragInfo
    }

    FilePicker {
        id: picker
        onPicked: (path) => { picker.close(); chat.handFile(path) }
    }

    function focusInput() { input.forceActiveFocus() }
    function setQuestion(text) { input.text = text; input.forceActiveFocus() }
    function openPicker() { if (canAsk) picker.open() }
    // Pictures only (--demo): a question still loading the model, and one that failed
    function demoWaking(question) {
        live = { question: question, handed: [], source: "Professor", kind: "typed", did: [], help: "", src: "" }
        liveText = ""; liveWaking = true; liveId = "demo"
    }
    function demoFailed(question, why) {
        turns = turns.concat([{ question: question, handed: [], answer: "", status: "failed", why: why, stopped: false,
                                suggestions: [], meta: "", ref: "", histId: "", source: "Professor", kind: "typed", did: [], help: "", src: "" }])
    }

    // ---- what to ask, before the first question ----
    component Welcome: Item {
        implicitHeight: wcol.implicitHeight + 20
        Column {
            id: wcol
            anchors.centerIn: parent
            width: Math.min(parent.width, 500)
            spacing: 14
            // The professor, saying hello; the assistant's sparkle when he's switched
            // off (Control Panel › Notifications)
            Professor {
                id: him
                visible: Appearance.prefs["professor.show"] !== false
                anchors.horizontalCenter: parent.horizontalCenter
                width: 176; height: 176
                move: "hello"
            }
            Item {
                visible: !him.visible
                anchors.horizontalCenter: parent.horizontalCenter
                width: 84; height: 84
                Rectangle {
                    anchors.fill: parent
                    radius: Look.square ? 0 : 42
                    color: Look.aiSoft
                    border.width: 1; border.color: Look.aiLine
                }
                FxIcon { id: wfx; anchors.centerIn: parent; size: 52; iconId: "ai" }
                Sparkle { anchors.centerIn: parent; visible: !wfx.available; size: 40; color: Look.aiInk }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Ask me, or tell me what to do")
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: chat.modelName !== "" ? qsTr("I answer with %1 here on this computer, and do what you ask with an Undo for each thing. Nothing you ask leaves it.").arg(chat.modelName)
                                            : qsTr("I answer here on this computer, and do what you ask with an Undo for each thing. Nothing you ask leaves it.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            // The three promises, as on the setup boards
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                Repeater {
                    model: [
                        { d: Look.icons.lock, title: qsTr("Only on this computer"), text: qsTr("No way to the internet. The system cuts it off.") },
                        { d: Look.icons.hand, title: qsTr("Sees what you give it"), text: qsTr("What you type, select or drop here. Nothing else.") },
                        { d: Look.icons.click, title: qsTr("An Undo for each thing"), text: qsTr("What you ask him to do is done at once. Passwords and protections he never touches.") }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        width: (wcol.width - 16) / 3
                        height: 112
                        radius: Look.ir
                        color: Look.tile
                        border.width: 1
                        border.color: Look.tileBorder
                        Column {
                            x: 10; y: 10
                            width: parent.width - 20
                            spacing: 5
                            Rectangle {
                                width: 26; height: 26; radius: Look.square ? 0 : 7
                                color: Look.aiSoft
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; color: Look.aiInk; path: modelData.d }
                            }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.title; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
            }
            Text {
                topPadding: 4
                text: qsTr("Things people ask")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Flow {
                width: parent.width
                spacing: 7
                Repeater {
                    model: [qsTr("Turn on the night light"), qsTr("Set a timer for 10 minutes"), qsTr("Explain this error message"),
                            qsTr("Make this email shorter and kinder"), qsTr("What does “metered network” mean?")]
                    delegate: Rectangle {
                        required property var modelData
                        width: exRow.implicitWidth + 20; height: 30
                        radius: Look.pillR
                        color: exMouse.containsMouse ? Look.aiSoft : Look.tile
                        border.width: 1; border.color: Look.aiLine
                        Row {
                            id: exRow
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: Look.aiInk; path: Look.icons.chat }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: modelData; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        MouseArea { id: exMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chat.setQuestion(modelData) }
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                topPadding: 4
                text: qsTr("Hand it something: select text anywhere and press Super+Shift+Space, or drop a text file on this window.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // ---- the card while something is dragged over ----
    component DropCard: Rectangle {
        id: dropCard
        property var info: null
        readonly property bool refused: info !== null && (info.why || "") !== ""
        visible: info !== null
        height: 210
        radius: Look.r
        color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(30 / 255, 30 / 255, 33 / 255, 0.96) : (Look.classic ? Theme.c.bg : Qt.rgba(1, 1, 1, 0.96)))
        border.width: 0
        // The dashed edge (purple, or amber when it can't be handed)
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: dropCard.refused ? Look.tone("warn").fill : Look.aiMid
                strokeWidth: 2
                strokeStyle: ShapePath.DashLine
                dashPattern: [3, 2]
                fillColor: "transparent"
                PathRectangle { x: 1; y: 1; width: dropCard.width - 2; height: dropCard.height - 2; radius: Look.r }
            }
        }
        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 40, 400)
            spacing: 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 56; height: 56
                radius: Look.ir
                color: dropCard.refused ? Look.tone("warn").soft : Look.aiSoft
                border.width: 1; border.color: dropCard.refused ? Look.tone("warn").line : Look.aiLine
                PathIcon { anchors.centerIn: parent; size: 28; lineWidth: 1.8; color: dropCard.refused ? Look.tone("warn").ink : Look.aiInk
                           path: dropCard.refused ? Look.icons.warn : Look.icons.drop }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                readonly property var i: dropCard.info || ({})
                text: dropCard.refused ? qsTr("Ask Professor can’t take that")
                    : i.text ? qsTr("Hand it the dropped text?")
                    : i.extra ? (i.extra === 1 ? qsTr("Hand it %1 and 1 more?").arg(i.name) : qsTr("Hand it %1 and %2 more?").arg(i.name).arg(i.extra))
                    : qsTr("Hand it %1?").arg(i.name || "")
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                readonly property var i: dropCard.info || ({})
                text: dropCard.refused ? i.why
                    : i.text ? qsTr("It reads only what you dropped, now. The security log notes its size, never the words.")
                    : qsTr("It reads this one file, now, and nothing else in the folder. Text, Markdown or code, up to 1 MB. The security log notes the file’s name and size.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                lineHeight: 1.12
            }
        }
    }
}
