pragma Singleton
import QtQuick
import Zirah.Shell

// "Explain this request" on a security question (canvas board AIDesktop
// "Explain this request"): one explanation at a time, kept here rather than in
// the card, which is drawn again whenever the list of questions changes.
// The assistant gets only the facts the card shows (the app's name, where it
// came from, the address and the port), it can't look anything up, and the
// explanation is never kept in the history. Asking also asks the security
// service to hold the question's 24-second timer (Security.hold); the card
// says "Timer stopped" only once the service has done so.
QtObject {
    id: ex
    property string questionId: ""
    property string aiId: ""
    property string text: ""
    property bool done: false
    property string error: ""
    property real ms: 0
    property string modelName: ""
    property double started: 0
    readonly property bool busy: aiId !== "" && !done && error === ""

    // Shown only while the assistant can answer and the person lets it explain
    readonly property bool available: Ai.present && Ai.on && ((Ai.status.sees || {}).explain === true)
                                      && ["asleep", "ready", "working", "starting", "broken"].includes(Ai.status.state || "")

    function site(q) { return q.host || q.ip || "" }
    function explain(q) {
        if (!q || !available) return
        if (busy) stop()
        const app = q.app ? q.app.name : (q.name || qsTr("An app"))
        const origin = q.app ? (q.app.origin || (q.app.from ? qsTr("Started from %1").arg(q.app.from) : "")) : ""
        const port = String(q.port || "") + (q.proto ? " (" + String(q.proto).toUpperCase() + (q.what ? ", " + q.what : "") + ")" : "")
        questionId = q.id
        text = ""; done = false; error = ""; ms = 0; modelName = ""
        started = Date.now()
        Security.hold(q.id)
        aiId = Ai.ask({
            purpose: "explain", kind: "security", source: "Security",
            handed: [{ kind: "security", label: qsTr("%1 → %2, port %3").arg(app).arg(site(q)).arg(q.port || ""), size: 3 }],
            messages: [{ role: "user", content: "App: " + app + "\nCame from: " + (origin || "unknown") + "\nAddress: " + site(q) + "\nPort: " + port }]
        })
    }
    function stop() { if (busy) Ai.stop(aiId) }
    // The question was answered or went: its explanation goes too
    function forget() {
        stop()
        questionId = ""; aiId = ""; text = ""; done = false; error = ""
    }

    property Connections answers: Connections {
        target: Ai
        function onToken(id, t) { if (id === ex.aiId) ex.text += t }
        function onDone(id, r) {
            if (id !== ex.aiId) return
            if (r.text) ex.text = r.text
            ex.ms = r.ms !== undefined ? r.ms : Date.now() - ex.started
            ex.modelName = r.modelName || ""
            ex.done = true
            if (r.stopped && ex.text === "") ex.error = qsTr("Stopped before it said anything.")
        }
        function onFailed(id, why) {
            if (id !== ex.aiId) return
            ex.error = /org\.freedesktop|DBus|not provided/i.test(why) ? qsTr("The professor didn’t answer. Allow and Block work as always.") : why
        }
    }

    // The explanation as the board lays it out: what it probably is, then
    // what allowing and blocking mean (their first words in bold)
    function parts(t) {
        const clean = String(t).replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/\*\*/g, "").trim()
        const at = clean.search(/\bIf (you )?allow/i)
        const esc = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        if (at < 0) return { what: esc(clean), choices: "" }
        const choices = esc(clean.slice(at).trim()).replace(/(If (you )?(allow|block)( it)?[^:,.;]*[:,])/gi, "<b>$1</b>")
        return { what: esc(clean.slice(0, at).trim()), choices: choices }
    }
}
