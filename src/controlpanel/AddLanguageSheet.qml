import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Language & Region › Add a language (the canvas board
// "SpellingAround", step 3): the languages to pick from, each saying what its
// pack brings (spelling, Firefox and Office in it) and how big it is. The
// spelling list rides in the language's pack, so only the languages someone
// uses are downloaded. picked(code) says which one was added.
// "Can check spelling" (0.9.7, board SpellingPacks) shows only the languages
// Zirah can check, the spelling-only ones first (Russian, Greek…: a small
// pack brings the list; Zirah's menus stay as they are), with a sample of
// what the picked one's list does.
NetSheet {
    id: sheet
    cardWidth: 640
    property var choices: []          // Region.languageChoices(), less the person's own
    property var kinds: ({})          // code → {kind, pack}: the spelling service's answer
    property var sizes: ({})          // lang-xx → {size, installed}: zirah-updated's
    property var packs: ({})          // code → its pack's name ("" none)
    property var listOnly: ({})       // code → its pack brings the spelling list alone
    property string find: ""
    property string chosen: ""
    property string filter: "all"      // "all" | "spelling": only the ones Zirah can check
    property string menusIn: ""        // the person's first language Zirah speaks, by name ("English")
    signal picked(string code)
    function spellingOnly(l) { return !!listOnly[l.value] && !l.speaks }
    function canCheck(l) { const k = kindOf(l.value); return k === "ok" || k === "apps" }
    readonly property var matching: choices.filter((l) => (find === ""
        || l.label.toLowerCase().indexOf(find.toLowerCase()) >= 0 || (l.sub || "").toLowerCase().indexOf(find.toLowerCase()) >= 0)
        && (filter === "all" || canCheck(l)))
    // In order (the spelling-only ones first when only those Zirah checks are shown)
    readonly property var shown: filter === "all" ? matching
        : matching.filter((l) => spellingOnly(l)).concat(matching.filter((l) => !spellingOnly(l)))
    // The rows: shown, with the two groups' titles when only those Zirah checks are shown
    readonly property var rows: {
        if (filter === "all") return shown
        const only = shown.filter((l) => spellingOnly(l)), rest = shown.filter((l) => !spellingOnly(l))
        let out = []
        if (only.length > 0) out = out.concat([{ header: qsTr("Spelling only"), about: qsTr("Words are checked; Zirah’s menus stay in your first language") }], only)
        if (rest.length > 0) out = out.concat([{ header: qsTr("Zirah speaks these"), about: qsTr("Spelling, and Zirah’s menus if you put it first") }], rest)
        return out
    }
    readonly property var chosenOne: { for (const l of choices) if (l.value === chosen) return l; return null }

    // list: Region.languageChoices() less the person's own; show: "all" or
    // "spelling"; pick: a language to have chosen ("ru": an app's "Check
    // Russian spelling too…")
    function openWith(list, show, pick) {
        choices = list
        find = ""
        filter = show === "spelling" ? "spelling" : "all"
        chosen = pick ? bestFor(list, pick) : ""
        search.text = ""
        listView.positionViewAtBeginning()
        const p = {}, only = {}
        for (const l of list) { p[l.value] = TypingSettings.languagePack(l.value); only[l.value] = TypingSettings.spellingOnlyPack(l.value) }
        packs = p
        listOnly = only
        Spelling.askKinds(list.map((l) => l.value))
        TypingSettings.askPackSizes()
        open = true
        Qt.callLater(() => { search.input.forceActiveFocus(); sheet.showChosen() })
    }
    // "ru" → ru_RU (the language's own country first), "" when it isn't there to add
    function bestFor(list, lang) {
        const own = { ru: "ru_RU", uk: "uk_UA", el: "el_GR", he: "he_IL", eu: "eu_ES", gl: "gl_ES", sw: "sw_KE" }[lang]
        for (const l of list) if (l.value === own) return l.value
        for (const l of list) if (l.value.split("_")[0] === lang) return l.value
        return ""
    }
    function showChosen() {
        for (let i = 0; i < rows.length; ++i) if (rows[i].value === chosen) { listView.positionViewAtIndex(i, ListView.Center); return }
    }
    // The rows come again when the spelling service's answer does (a new
    // model starts at the top): the picked one back in view, unless a search
    // is being typed
    onRowsChanged: if (open && chosen !== "" && search.text === "") Qt.callLater(showChosen)
    // The spelling-only languages in the words of Zirah's menus
    function nameOf(code) {
        const lang = String(code).split("_")[0]
        const names = { ru: qsTr("Russian"), uk: qsTr("Ukrainian"), el: qsTr("Greek"), he: qsTr("Hebrew"),
                        eu: qsTr("Basque"), gl: qsTr("Galician"), sw: qsTr("Swahili") }
        if (names[lang]) return names[lang]
        for (const l of choices) if (l.value === code) return l.label
        return code
    }
    // A line written with a mistake, and what the list makes of it (checked
    // against Debian's lists: docs/design.md, "Spelling-only packs")
    readonly property var samples: ({
        ru: { before: "Завтра будет\u00a0", wrong: "дошдь", after: ", возьми зонтик.", right: "дождь" },
        uk: { before: "Завтра буде\u00a0", wrong: "дощь", after: ", візьми парасольку.", right: "дощ" },
        el: { before: "Αύριο θα\u00a0", wrong: "βρεχει", after: "\u00a0στην Αθήνα.", right: "βρέχει" },
        he: { before: "מחר יהיה\u00a0", wrong: "גשמ", after: "\u00a0בבוקר.", right: "גשם", rtl: true },
        eu: { before: "Bihar\u00a0", wrong: "eruia", after: "\u00a0egingo du.", right: "euria" },
        gl: { before: "Mañá vai\u00a0", wrong: "chobér", after: "\u00a0na cidade.", right: "chover" },
        sw: { before: "Kesho\u00a0", wrong: "itanyesa", after: "\u00a0mvua.", right: "itanyesha" }
    })
    readonly property var sample: chosenOne && spellingOnly(chosenOne) ? (samples[chosenOne.value.split("_")[0]] || null) : null
    Connections { target: Spelling; function onKindsArrived(k) { sheet.kinds = k } }
    Connections { target: TypingSettings; function onPackSizes(s) { sheet.sizes = s } }

    function english(code) { return String(code || "").split("_")[0] === "en" }
    // ok: spelling everywhere; apps: in Zirah's apps; none: no list (or none needed)
    function kindOf(code) {
        if (english(code)) return "ok"
        const k = kinds[code]
        return !k ? "none" : k.kind === "unneeded" ? "none" : k.kind
    }
    function megabytes(code) {
        const s = sizes[packs[code] || ""]
        return s && s.size > 0 ? s.size / 1e6 : 0
    }
    function sizeText(code) {
        const mb = megabytes(code)
        return mb > 0 ? qsTr("%1 MB").arg(mb < 10 ? mb.toFixed(1) : Math.round(mb)) : ""
    }
    function whatItBrings(l) {
        const code = l.value, kind = kindOf(code), pack = packs[code] || ""
        // (Swahili's and the spelling-only languages' packs are their word list alone)
        const apps = pack !== "" && !listOnly[code]
        if (english(code)) return qsTr("Spelling comes with Zirah")
        if (kind === "apps") return qsTr("Spelling in Zirah apps only; Office and Firefox can’t check it yet")
        // (not "Spelling only" for one Zirah speaks: that's the heading of those it doesn't)
        if (kind === "ok" && !apps) return l.speaks ? qsTr("Word list only: Firefox and Office stay in English") : qsTr("Spelling only: Zirah isn’t in this language yet")
        if (kind === "ok" && megabytes(code) >= 10) return qsTr("Spelling, Firefox and Office; its word list is big")
        if (kind === "ok") return qsTr("Spelling, and Firefox and Office in this language")
        if (kinds[code] && kinds[code].kind === "unneeded") return qsTr("Firefox and Office in this language; it needs no spelling list")
        if (apps) return qsTr("Firefox and Office in this language; no good free spelling list yet, so words are left alone")
        // (a language without a pack: Zirah has no list for it, whether or not a good one exists)
        return qsTr("Its dates and numbers; Zirah has no spelling list for it yet")
    }
    function tone(kind) { return kind === "ok" ? sheet.c.ok : kind === "apps" ? sheet.c.warn : sheet.c.muted }
    function chipText(kind) { return kind === "ok" ? qsTr("Spelling") : kind === "apps" ? qsTr("Zirah apps") : qsTr("No spelling") }
    function add() {
        if (chosen === "") return
        const code = chosen
        close()
        picked(code)
    }

    Text { text: qsTr("Add a language"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
    Row {
        width: parent.width
        spacing: 10
        Field {
            id: search
            width: parent.width - show.width - 10; height: 34
            placeholder: qsTr("Type a language")
            name: qsTr("Type a language")
            onEdited: { sheet.find = text.trim(); if (sheet.shown.length === 1) sheet.chosen = sheet.shown[0].value }
            onAccepted: if (sheet.shown.length > 0) { if (sheet.chosen === "") sheet.chosen = sheet.shown[0].value; sheet.add() }
        }
        // Every language, or only those Zirah can check (the spelling-only ones first)
        Segmented {
            id: show
            anchors.verticalCenter: parent.verticalCenter
            itemHeight: 26; fontSize: 12.5
            options: [{ label: qsTr("All languages"), value: "all" }, { label: qsTr("Can check spelling"), value: "spelling" }]
            current: sheet.filter
            onPicked: (v) => { sheet.filter = v; listView.positionViewAtBeginning() }
            Accessible.name: qsTr("Show")
        }
    }
    Item {
    width: parent.width
    height: listView.height
    ListView {
        id: listView
        width: parent.width
        height: Math.min(contentHeight, (sheet.sample ? 5 : 6) * 58)
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: sheet.rows
        delegate: Item {
            id: slot
            required property var modelData
            width: listView.width
            height: modelData.header ? 26 : row.height
            // A group's title (only those Zirah checks: spelling only, then the rest)
            Row {
                visible: !!slot.modelData.header
                x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                spacing: 8
                Text { id: groupTitle; text: slot.modelData.header || ""; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                Text { anchors.baseline: groupTitle.baseline; text: slot.modelData.about || ""; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                Accessible.role: Accessible.Heading
                Accessible.name: (slot.modelData.header || "") + ". " + (slot.modelData.about || "")
            }
        Rectangle {
            id: row
            visible: !slot.modelData.header
            readonly property var modelData: slot.modelData
            readonly property string kind: sheet.kindOf(modelData.value)
            readonly property bool on: sheet.chosen === modelData.value
            readonly property bool strong: on && (sheet.c.mono || sheet.t.dark || sheet.c.square || sheet.t.style === "gel")
            readonly property color ink: strong ? sheet.c.selText : sheet.c.text
            readonly property color quiet: strong ? sheet.c.selText : sheet.c.muted
            width: listView.width
            height: Math.max(56, rowCol.implicitHeight + 12)
            // (spelling only, among those Zirah checks: its hello, not what it brings)
            readonly property bool hello: sheet.filter === "spelling" && sheet.spellingOnly(modelData)
            readonly property bool rtl: !!modelData.value && Qt.locale(modelData.value).textDirection === Qt.RightToLeft
            radius: sheet.c.square ? 0 : 7
            color: on ? (strong ? sheet.c.selBg : Paint.alpha(sheet.c.accent, 0.12)) : hover.hovered ? sheet.c.hover : "transparent"
            HoverHandler { id: hover }
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.label + ", " + sheet.whatItBrings(modelData)
            Accessible.selected: on
            Rectangle {
                id: dot
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: 9; height: 9; radius: sheet.c.square ? 0 : 4.5
                color: row.strong ? sheet.c.selText : sheet.tone(row.kind)
                border.width: sheet.c.mono && row.kind !== "ok" ? 1 : 0; border.color: sheet.c.text
            }
            Column {
                id: rowCol
                anchors.left: dot.right; anchors.leftMargin: 12
                anchors.right: chip.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Row {
                    spacing: 8
                    Text { id: label; text: row.modelData.label || ""; color: row.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text { anchors.baseline: label.baseline; visible: (row.modelData.english || "") !== row.modelData.label
                           text: (row.modelData.english || "") + (row.rtl ? qsTr(", right to left") : "")
                           color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: row.hello && row.modelData.hello ? row.modelData.hello : sheet.whatItBrings(row.modelData)
                       color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
            Rectangle {
                id: chip
                anchors.right: size.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                height: 22; width: chipText.implicitWidth + 18
                radius: sheet.c.square ? 0 : 11
                color: row.strong ? Qt.rgba(1, 1, 1, 0.2) : sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.tone(row.kind), sheet.t.dark ? 0.2 : 0.13)
                border.width: sheet.c.mono ? 1 : 0; border.color: row.on ? sheet.c.selText : sheet.c.text
                Text { id: chipText; anchors.centerIn: parent; text: sheet.chipText(row.kind); color: row.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            }
            Text {
                id: size
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                width: 62; horizontalAlignment: Text.AlignRight
                text: sheet.sizeText(row.modelData.value)
                color: row.quiet; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: sheet.chosen = row.modelData.value
                onDoubleClicked: { sheet.chosen = row.modelData.value; sheet.add() }
            }
        }
        }
    }
    ScrollBar { visible: listView.contentHeight > listView.height; flickable: listView; anchors.right: parent.right; height: listView.height }
    }
    // What the picked spelling-only language's list does, live as in an app
    Rectangle {
        visible: sheet.sample !== null
        width: parent.width
        height: visible ? sampleCol.implicitHeight + 20 : 0
        radius: sheet.c.square ? 0 : 8
        color: sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.c.text, sheet.t.dark ? 0.05 : 0.04)
        border.width: 1; border.color: sheet.c.divider
        Column {
            id: sampleCol
            x: 12; y: 10
            width: parent.width - 24
            spacing: 7
            Text {
                text: sheet.chosenOne ? qsTr("With the %1 list, in any Zirah app").arg(sheet.nameOf(sheet.chosenOne.value)) : ""
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Row {
                spacing: 12
                Row {
                    id: line
                    anchors.verticalCenter: parent.verticalCenter
                    layoutDirection: sheet.sample && sheet.sample.rtl ? Qt.RightToLeft : Qt.LeftToRight
                    Text { text: sheet.sample ? sheet.sample.before : ""; textFormat: Text.PlainText; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15) }
                    Text {
                        id: wrongWord
                        text: sheet.sample ? sheet.sample.wrong : ""
                        textFormat: Text.PlainText
                        color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15)
                        // The same wave as in an app
                        Canvas {
                            y: parent.height - 1
                            width: parent.paintedWidth; height: 4
                            // (a Canvas takes a colour as text: a color value stops the painting)
                            readonly property string key: String(sheet.c.bad) + width
                            onKeyChanged: requestPaint()
                            onPaint: {
                                const g = getContext("2d")
                                g.reset()
                                g.strokeStyle = String(sheet.c.bad)
                                g.lineWidth = 1.4
                                g.beginPath()
                                for (let x = 0; x <= width; x += 0.5) {
                                    const y = 2 - 1.1 * Math.sin(2 * Math.PI * x / 4)
                                    if (x === 0) g.moveTo(x, y)
                                    else g.lineTo(x, y)
                                }
                                g.stroke()
                            }
                        }
                    }
                    Text { text: sheet.sample ? sheet.sample.after : ""; textFormat: Text.PlainText; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15) }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: sheet.sample ? sheet.sample.before + sheet.sample.wrong + sheet.sample.after : ""
                }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: "M2 12h18 M14 6l6 6-6 6"; color: sheet.c.muted }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    height: 24; width: fix.implicitWidth + 20
                    radius: sheet.c.square ? 0 : 12
                    color: sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.c.accent, sheet.t.dark ? 0.2 : 0.12)
                    border.width: sheet.c.mono ? 1 : 0; border.color: sheet.c.text
                    Text { id: fix; anchors.centerIn: parent; text: sheet.sample ? sheet.sample.right : ""; textFormat: Text.PlainText
                           color: sheet.c.mono || sheet.t.style === "unix" ? sheet.c.text : sheet.c.accent
                           font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("and Office and Firefox use it too"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    // The dots, in words
    Column {
        width: parent.width
        spacing: 8
        Rectangle { width: parent.width; height: 1; color: sheet.c.divider }
        Flow {
            width: parent.width
            spacing: 18
            Repeater {
                model: [{ kind: "ok", label: qsTr("Spelling everywhere") }, { kind: "apps", label: qsTr("Spelling in Zirah apps") }, { kind: "none", label: qsTr("No word list yet") }]
                delegate: Row {
                    required property var modelData
                    spacing: 7
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: sheet.c.square ? 0 : 4; color: sheet.tone(parent.modelData.kind) }
                    Text { text: parent.modelData.label; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }
    Row {
        width: parent.width
        spacing: 10
        Text {
            width: parent.width - cancel.width - ok.width - 20
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            text: {
                const l = sheet.chosenOne
                if (!l) return ""
                const size = sheet.sizeText(l.value)
                const now = l.speaks ? qsTr("%1 works in new windows at once; Zirah speaks it from your next sign-in if you make it first.").arg(l.label)
                          : sheet.spellingOnly(l) && sheet.menusIn !== ""
                          ? qsTr("%1 words are checked in new windows at once; Zirah’s menus stay in %2.").arg(sheet.nameOf(l.value)).arg(sheet.menusIn)
                          : sheet.spellingOnly(l) ? qsTr("%1 words are checked in new windows at once.").arg(sheet.nameOf(l.value))
                          : qsTr("%1 works in new windows at once.").arg(l.label)
                return size !== "" ? qsTr("Downloads %1, signed by Zirah.").arg(size) + " " + now : now
            }
        }
        PushButton { id: cancel; text: qsTr("Cancel"); onClicked: sheet.close() }
        PushButton { id: ok; primary: true; enabled: sheet.chosenOne !== null
                     text: sheet.chosenOne ? qsTr("Add %1").arg(sheet.chosenOne.label) : qsTr("Add"); onClicked: sheet.add() }
    }
}
