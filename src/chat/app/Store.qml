import QtQuick
import Zirah.Chat

// What the window shows, read from Delta Chat's core through Chat.call and
// kept up to date by its events: the chat list, the open chat and its
// messages. The core is the one place they're kept; this only mirrors them.
QtObject {
    id: store

    // The core's numbers (deltachat.h)
    readonly property int archivedLink: 6
    readonly property int allDoneHint: 7
    readonly property int selfId: 1
    readonly property int infoId: 2
    readonly property int deviceId: 5

    // The chat list
    property var chats: []              // ChatListItem objects (and the archive's link)
    property string query: ""
    property bool archived: false       // showing the archived chats
    property int freshTotal: 0
    // The chat shown
    property int current: 0
    property var full: null             // FullChat
    property var items: []              // { kind: "message", msg_id } | { kind: "dayMarker", timestamp }: the core keeps msg_id's underscore here
    property var msgs: ({})             // id → MessageObject
    property int shownFrom: 0           // the first item fetched (older ones on scrolling up)
    readonly property int pageSize: 200
    property bool loadingOlder: false
    // The relay
    property int connectivity: 0        // 1000 offline, 2000 connecting, 3000 fetching, 4000 connected
    property var transports: []
    readonly property string relayName: transports.length ? String(transports[0].addr || "").split("@").pop() : ""
    property bool active: false         // the window is in front (messages are read then)
    signal say(string text)          // a word for the window to show (an error, or "saved")
    signal messagesReset()

    function acc() { return Chat.account }

    // ---- The chat list ----------------------------------------------------
    property Timer listTimer: Timer { interval: 120; onTriggered: store.reloadChats() }
    function chatsLater() { listTimer.restart() }
    function reloadChats() {
        if (!Chat.ready) { chats = []; return }
        const flags = archived ? 1 : 0
        Chat.call("get_chatlist_entries", [acc(), flags, query.trim() === "" ? null : query.trim(), null], (ids, err) => {
            if (err) return
            Chat.call("get_chatlist_items_by_entries", [acc(), ids], (map, err2) => {
                if (err2 || !map) return
                const list = []
                for (const id of ids) {
                    const it = map[String(id)]
                    if (it && it.kind !== "Error") list.push(it)
                }
                chats = list
                let n = 0
                for (const it of list) if (it.kind === "ChatListItem" && !it.isMuted) n += it.freshMessageCounter || 0
                freshTotal = n
            })
        })
    }
    function chatItem(id) {
        for (const it of chats) if (it.id === id) return it
        return null
    }

    // ---- The chat shown ---------------------------------------------------
    property Timer msgTimer: Timer { interval: 80; onTriggered: store.reloadMessages(false) }
    property int generation: 0
    function open(id) {
        if (id === archivedLink) { archived = true; reloadChats(); return }
        if (id <= 9) return                       // the core's own markers
        current = id
        full = null
        items = []
        msgs = ({})
        messagesReset()
        reloadFull()
        reloadMessages(true)
        Chat.call("marknoticed_chat", [acc(), id])
    }
    function close() { current = 0; full = null; items = []; msgs = ({}) }
    function reloadFull() {
        const id = current
        if (!id) return
        Chat.call("get_full_chat_by_id", [acc(), id], (f, err) => {
            if (id !== current) return
            if (err) { store.say(err); return }
            full = f
        })
    }
    function reloadMessages(reset) {
        const id = current
        if (!id) return
        const gen = ++generation
        Chat.call("get_message_list_items", [acc(), id, false, true], (list, err) => {
            if (gen !== generation || id !== current || err || !list) return
            const from = reset ? Math.max(0, list.length - pageSize) : Math.min(shownFrom, Math.max(0, list.length - pageSize))
            const want = []
            for (let i = from; i < list.length; ++i)
                if (list[i].kind === "message") want.push(list[i].msg_id)
            fetch(want, () => {
                if (gen !== generation) return
                shownFrom = from
                items = list.slice(from)
                markSeen()
            }, !reset)
        })
    }
    // Messages the core changed (delivered, read, reactions, edits): fetched again
    function fetch(ids, done, onlyMissing) {
        const need = onlyMissing ? ids.filter(i => !msgs[i]) : ids
        if (!need.length) { done(); return }
        Chat.call("get_messages", [acc(), need], (map, err) => {
            if (err || !map) { done(); return }
            const next = Object.assign({}, msgs)
            for (const k in map) if (map[k].kind === "message") next[k] = map[k]
            msgs = next
            done()
        })
    }
    function refetch(msgId) {
        if (!msgId || !msgs[msgId]) return
        fetch([msgId], () => {}, false)
    }
    function loadOlder() {
        if (loadingOlder || shownFrom <= 0 || !current) return
        loadingOlder = true
        const id = current
        Chat.call("get_message_list_items", [acc(), id, false, true], (list, err) => {
            if (id !== current || err || !list) { loadingOlder = false; return }
            const end = list.length - items.length
            const from = Math.max(0, end - pageSize)
            const want = []
            for (let i = from; i < end; ++i) if (list[i].kind === "message") want.push(list[i].msg_id)
            fetch(want, () => {
                shownFrom = from
                items = list.slice(from)
                loadingOlder = false
            }, true)
        })
    }
    function markSeen() {
        if (!current || !active) return
        const fresh = []
        for (const k in msgs) {
            const m = msgs[k]
            if (m.chatId === current && m.fromId !== selfId && m.state === 10) fresh.push(m.id)
        }
        if (fresh.length) Chat.call("markseen_msgs", [acc(), fresh])
        Chat.call("marknoticed_chat", [acc(), current])
    }

    // ---- Sending ----------------------------------------------------------
    function kindOf(path) {
        const ext = String(path).split(".").pop().toLowerCase()
        if (ext === "gif") return "Gif"
        if (["jpg", "jpeg", "png", "webp", "heic"].indexOf(ext) >= 0) return "Image"
        if (["mp4", "webm", "mov", "mkv"].indexOf(ext) >= 0) return "Video"
        if (["mp3", "ogg", "opus", "m4a", "flac", "wav"].indexOf(ext) >= 0) return "Audio"
        return "File"
    }
    function send(text, path, quoteId, done) {
        const id = current
        if (!id) return
        const data = { text: text, viewtype: path ? kindOf(path) : "Text" }
        if (path) { data.file = path; data.filename = String(path).split("/").pop() }
        if (quoteId) data.quotedMessageId = quoteId
        Chat.call("send_msg", [acc(), id, data], (msgId, err) => {
            if (err) store.say(err)
            if (done) done(!err)
        })
    }
    function edit(msgId, text) { Chat.call("send_edit_request", [acc(), msgId, text], (r, err) => { if (err) store.say(err) }) }
    function react(msgId, emoji) {
        const m = msgs[msgId]
        let mine = []
        if (m && m.reactions && m.reactions.reactions)
            for (const r of m.reactions.reactions) if (r.isFromSelf) mine.push(r.emoji)
        // The same one again takes it back
        const next = mine.indexOf(emoji) >= 0 ? mine.filter(e => e !== emoji) : [emoji]
        Chat.call("send_reaction", [acc(), msgId, next], (r, err) => { if (err) store.say(err) })
    }
    function remove(ids, forAll) {
        Chat.call(forAll ? "delete_messages_for_all" : "delete_messages", [acc(), ids], (r, err) => { if (err) store.say(err) })
    }
    function pin(msgId, on) { Chat.call("set_pinned_message_state", [acc(), msgId, on], (r, err) => { if (err) store.say(err) }) }

    // ---- Chats ------------------------------------------------------------
    function accept(id) { Chat.call("accept_chat", [acc(), id], (r, err) => { if (err) store.say(err); reloadFull(); chatsLater() }) }
    function block(id) { Chat.call("block_chat", [acc(), id], (r, err) => { if (err) store.say(err); if (id === current) close(); chatsLater() }) }
    function removeChat(id) { Chat.call("delete_chat", [acc(), id], (r, err) => { if (err) store.say(err); if (id === current) close(); chatsLater() }) }
    function leave(id) { Chat.call("leave_group", [acc(), id], (r, err) => { if (err) store.say(err); reloadFull() }) }
    function setVisibility(id, v) { Chat.call("set_chat_visibility", [acc(), id, v], (r, err) => { if (err) store.say(err); chatsLater() }) }
    function mute(id, on) {
        Chat.call("set_chat_mute_duration", [acc(), id, on ? { kind: "Forever" } : { kind: "NotMuted" }], (r, err) => { if (err) store.say(err); chatsLater(); reloadFull() })
    }

    // ---- The relay --------------------------------------------------------
    function reloadRelay() {
        if (!Chat.account) return
        Chat.call("get_connectivity", [acc()], (v, err) => { if (!err) connectivity = v })
        if (Chat.ready) Chat.call("list_transports", [acc()], (list, err) => { if (!err && list) transports = list })
    }

    // ---- The core's events ------------------------------------------------
    function onEvent(kind, ev) {
        switch (kind) {
        case "ChatlistChanged":
        case "ChatlistItemChanged":
        case "ContactsChanged":
        case "ChatDeleted":
            chatsLater()
            if (kind === "ChatDeleted" && ev.chat_id === current) close()   // ChatDeleted keeps chat_id's underscore
            if (kind === "ContactsChanged" && current) reloadFull()
            break
        case "IncomingMsg":
        case "MsgsChanged":
        case "MsgDeleted":
        case "IncomingMsgBunch":
            chatsLater()
            if (current && (!ev.chatId || ev.chatId === current)) {
                // a message shown already changed (an edit, a download finished): fetched again
                if (ev.msgId && msgs[ev.msgId]) refetch(ev.msgId)
                msgTimer.restart()
            }
            break
        case "MsgDelivered":
        case "MsgRead":
        case "MsgFailed":
        case "ReactionsChanged":
        case "IncomingReaction":
            if (ev.chatId === current) {
                if (ev.msgId && msgs[ev.msgId]) refetch(ev.msgId)
                else msgTimer.restart()
            }
            if (kind !== "ReactionsChanged") chatsLater()
            break
        case "ChatModified":
        case "PinnedMessagesChanged":
            chatsLater()
            if (ev.chatId === current) { reloadFull(); msgTimer.restart() }
            break
        case "MsgsNoticed":
            chatsLater()
            break
        case "ConnectivityChanged":
        case "TransportsModified":
            reloadRelay()
            break
        }
    }
    onActiveChanged: if (active) markSeen()
    onQueryChanged: chatsLater()
    onArchivedChanged: chatsLater()
}
