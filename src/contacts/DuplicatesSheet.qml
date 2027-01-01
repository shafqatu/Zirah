import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Contacts

// The same person twice (board "Duplicates"): the two cards side by side and
// how they'd show as one. Link them (one card here; each account keeps its own
// copy, unchanged; undo any time), or merge into one account (everything
// copied into one, the other deleted there, which can't be undone on the
// server). Zirah suggests pairs by the same e-mail address or phone number,
// never by name alone.
Sheet {
    id: sheet
    cardWidth: 900; cardHeight: 500
    property var pairs: []
    property int at: 0
    property var a: ({})
    property var b: ({})
    property string how: "link"
    property string into: ""
    property var books: []
    property bool busy: false
    signal changedSomething(string words)
    readonly property var t: Theme.t
    readonly property var pair: pairs[at] || null

    function openWith(list) {
        pairs = list || []
        at = 0
        how = "link"
        load()
        show()
    }
    function load() {
        a = ({}); b = ({})
        if (!pair) return
        into = pair.a.uid
        Pim.ask("card", { uid: pair.a.uid }, (r) => { if (r.card) sheet.a = r.card })
        Pim.ask("card", { uid: pair.b.uid }, (r) => { if (r.card) sheet.b = r.card })
    }
    function next() {
        if (at + 1 < pairs.length) { at++; how = "link"; load() }
        else close()
    }
    function bookWords(id) {
        const bk = books.find(x => x.id === id)
        if (!bk) return ""
        const acct = bk.group === "local" ? qsTr("this computer") : (bk.groupWords || "").split(" · ").pop()
        return bk.name + " · " + acct
    }
    function act(kind) {
        if (!pair || busy) return
        busy = true
        const done = (words) => { sheet.busy = false; sheet.changedSomething(words); sheet.pairs = sheet.pairs.filter((p, i) => i !== sheet.at); if (sheet.at >= sheet.pairs.length) sheet.at = Math.max(0, sheet.pairs.length - 1); if (sheet.pairs.length) { sheet.how = "link"; sheet.load() } else sheet.close() }
        if (kind === "notSame") Pim.ask("notSame", { a: pair.a.uid, b: pair.b.uid }, () => done(qsTr("They stay two people.")))
        else Pim.ask("mergeCards", { a: pair.a.uid, b: pair.b.uid, how: how, into: into }, (r) => {
            if (r.error) { sheet.busy = false; sheet.changedSomething(r.error); return }
            done(how === "link" ? qsTr("Linked: %1 shows once.").arg(pair.a.name) : qsTr("Merged into %1.").arg(bookWords(into === pair.a.uid ? pair.a.book : pair.b.book)))
        })
    }
    // What showing as one looks like: every address and number once
    readonly property var merged: {
        const out = []
        const seen = {}
        for (const c of [a, b]) {
            for (const e of (c.emails || [])) if (!seen["e" + e.value.toLowerCase()]) { seen["e" + e.value.toLowerCase()] = 1; out.push({ label: e.label || qsTr("email"), value: e.value }) }
            for (const p of (c.phones || [])) { const k = "p" + p.value.replace(/\D/g, "").slice(-9); if (!seen[k]) { seen[k] = 1; out.push({ label: p.label || qsTr("phone"), value: p.value }) } }
        }
        const job = [a, b].map(c => [c.title, c.org].filter(x => x).join(", ")).filter(x => x)[0]
        if (job) out.push({ label: qsTr("job"), value: job })
        const bday = [a, b].map(c => c.birthday).filter(x => x)[0]
        if (bday) out.push({ label: qsTr("birthday"), value: Look.birthdayText(bday) })
        return out.slice(0, 6)
    }
    function rowsOf(c) {
        const out = []
        for (const e of (c.emails || [])) out.push({ label: e.label || qsTr("email"), value: e.value })
        for (const p of (c.phones || [])) out.push({ label: p.label || qsTr("phone"), value: p.value })
        if (c.title || c.org) out.push({ label: qsTr("job"), value: [c.title, c.org].filter(x => x).join(", ") })
        if (c.birthday) out.push({ label: qsTr("birthday"), value: Look.birthdayText(c.birthday) })
        for (const ad of (c.addresses || [])) out.push({ label: ad.label || qsTr("address"), value: ad.value })
        return out.slice(0, 6)
    }

    Column {
        width: parent.width
        spacing: 4
        Text { text: qsTr("Is this the same person?"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        Text {
            text: (sheet.pair ? sheet.pair.why : "") + (sheet.pairs.length > 1 ? " " + Look.plural(sheet.pairs.length - 1, qsTr("1 more pair is waiting."), qsTr("%1 more pairs are waiting.")) : "")
            color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // The two cards and the one they'd make
    Row {
        id: cards
        y: 52
        width: parent.width
        spacing: 12
        Repeater {
            model: 3
            delegate: Rectangle {
                id: pc
                required property int index
                readonly property bool together: index === 2
                readonly property var c: index === 0 ? sheet.a : (index === 1 ? sheet.b : sheet.a)
                readonly property var bk: sheet.books.find(x => x.id === c.book) || {}
                width: (cards.width - 24) / 3
                height: 236
                radius: Look.ir
                color: together ? Look.accentSoft : Look.card
                border.width: together ? 2 : 1
                border.color: together ? Look.accent : Look.cardBorder
                Row {
                    x: 12; y: 12
                    spacing: 10
                    Face { size: 34; uid: pc.c.uid || ""; hasPhoto: pc.c.hasPhoto === true; initials: pc.c.initials || "?"; tint: pc.c.tint || "#DB2777" }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: pc.c.name || ""; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            text: pc.together ? (sheet.how === "link" ? qsTr("SHOWN AS ONE") : qsTr("MERGED")) : sheet.bookWords(pc.c.book).toUpperCase()
                            color: pc.together ? Look.accent : (Look.mono ? Look.ink : Look.heroOf(pc.bk.color || "#64748B").ink)
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold; font.letterSpacing: 0.3
                        }
                    }
                }
                Column {
                    x: 12; y: 58
                    width: parent.width - 24
                    spacing: 6
                    Repeater {
                        model: pc.together ? sheet.merged : sheet.rowsOf(pc.c)
                        delegate: Column {
                            required property var modelData
                            width: parent.width
                            Text { text: modelData.label; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10) }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.value; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
                        }
                    }
                }
            }
        }
    }

    // Link or merge
    Row {
        id: hows
        anchors.top: cards.bottom; anchors.topMargin: 14
        width: parent.width
        spacing: 12
        // (both choices grow together when either's words need a third line, as in German)
        readonly property real tallest: {
            let m = 66
            for (let i = 0; i < children.length; i++)
                if (children[i].needs !== undefined) m = Math.max(m, children[i].needs)
            return m
        }
        Repeater {
            model: [{ k: "link", l: qsTr("Link them"), s: qsTr("One card here; each account keeps its own copy, unchanged. Undo any time.") },
                    { k: "merge", l: qsTr("Merge into one account"),
                      s: qsTr("Copies everything into %1 and deletes the %2 card there. Can’t be undone on the server.")
                            .arg(sheet.bookWords(sheet.into === (sheet.pair ? sheet.pair.a.uid : "") ? (sheet.pair ? sheet.pair.a.book : "") : (sheet.pair ? sheet.pair.b.book : "")).split(" · ")[0])
                            .arg(sheet.bookWords(sheet.into === (sheet.pair ? sheet.pair.a.uid : "") ? (sheet.pair ? sheet.pair.b.book : "") : (sheet.pair ? sheet.pair.a.book : "")).split(" · ")[0]) }]
            delegate: Rectangle {
                id: hw
                required property var modelData
                readonly property bool on: sheet.how === modelData.k
                readonly property real needs: hwCol.implicitHeight + 22
                width: (hows.width - 12) / 2; height: hows.tallest
                radius: Look.ir
                color: on ? Look.accentSoft : (hm.containsMouse ? Theme.c.hover : Look.card)
                border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
                Rectangle {
                    x: 14; y: 14
                    width: 14; height: 14; radius: 7
                    color: hw.on ? Look.accentFill : (Look.mono ? Look.paper : Theme.c.fieldBg)
                    border.width: hw.on ? 0 : 1.5; border.color: Look.cardBorder
                    Rectangle { visible: hw.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Look.mono ? Look.paper : "#FFFFFF" }
                }
                Column {
                    id: hwCol
                    x: 38; y: 11
                    width: parent.width - 50
                    spacing: 3
                    Text { text: hw.modelData.l; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: hw.modelData.s; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                }
                MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.how = hw.modelData.k }
                Accessible.role: Accessible.RadioButton
                Accessible.name: hw.modelData.l
                Accessible.checked: hw.on
            }
        }
    }
    Row {
        anchors.top: hows.bottom; anchors.topMargin: 8
        visible: sheet.how === "merge"
        spacing: 8
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Keep it in"); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
        Repeater {
            model: sheet.pair ? [sheet.pair.a, sheet.pair.b] : []
            delegate: ChoiceBox {
                required property var modelData
                width: 210
                label: sheet.bookWords(modelData.book)
                on: sheet.into === modelData.uid
                onPicked: sheet.into = modelData.uid
            }
        }
    }

    Row {
        anchors.right: parent.right; anchors.bottom: parent.bottom
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Not the same person")
            color: Look.accent; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: sheet.act("notSame") }
            Accessible.role: Accessible.Button
            Accessible.name: text
        }
        Item { width: 6; height: 1 }
        IconBtn { text: qsTr("Later"); onClicked: sheet.next() }
        IconBtn { primary: true; enabled: !sheet.busy && !!sheet.pair; text: sheet.how === "link" ? qsTr("Link them") : qsTr("Merge"); onClicked: sheet.act("go") }
    }
}
