import QtQuick
import Zirah.Ui
import Zirah.Dictionary

// The word: its name, syllables and how it's said (eSpeak NG's IPA, or
// Webster's marks), a speaker; then Meanings (WordNet's, then Webster's
// 1913), Similar words (and opposites) or Word family. A word not found
// here shows near spellings and, unless switched off, Wiktionary's meanings.
// Every word is a link. A language add-on's word shows its translations;
// Zirah's Urdu, Pashto and English shows the word in all three, then each
// language's meanings with examples, and the words matched through English.
Item {
    id: view
    signal openSettings()
    property string tab: "meanings"
    readonly property var t: Theme.t
    readonly property var e: Dictionary.entry
    readonly property var web: Dictionary.web
    readonly property bool english: Dictionary.language === ""
    // Zirah's Urdu, Pashto and English (engine.cpp's zirahPair, entryThree)
    readonly property bool zirah: e.kind === "zirah"
    readonly property bool three: Dictionary.language === "zirah-three"
    readonly property var fb: zirah && found ? ((e.sections || [])[0] || {}).blocks[0] || {} : ({})
    readonly property string headFont: zirah ? Look.scriptFont(e.code === "urd" || e.code === "pus" ? e.code : (((e.sections || [])[0] || {}).code || "")) : Look.serif
    readonly property bool found: e.found === true
    readonly property bool started: (e.word || "") !== ""
    readonly property var groups: e.groups || []
    readonly property var webster: e.webster || []
    readonly property int senseCount: groups.reduce((n, g) => n + g.senses.length, 0)
    property string eText: e.word || ""
    onETextChanged: { flick.contentY = 0; showAllWebster = false }
    property bool showAllWebster: false

    function go(w) { if (!w) return; Dictionary.query = ""; Dictionary.open(w) }
    // The word said aloud: the headword, or a FreeDict entry's first head
    function sayIt() { Dictionary.say(english || zirah ? e.word : (e.blocks && e.blocks.length ? e.blocks[0].head : e.word)) }
    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    // A word as a link without an underline (it cuts through Nastaliq's letters)
    // English inside an Urdu or Pashto line (and the other way round) keeps its own order and full stops
    function iso(t) { return t ? "\u2068" + t + "\u2069" : "" }
    function link(w, colour) { return "<a href=\"" + esc(w) + "\" style=\"text-decoration:none; color:" + colour + "\">" + esc(w) + "</a>" }
    function links(words) { return words.map(w => "<a href=\"" + esc(w) + "\">" + esc(w) + "</a>").join(", ") }
    function copyAll() {
        if (!started) return
        let out = (e.word || "") + (e.syllables ? "  (" + e.syllables + ")" : "") + "\n"
        if (english) {
            for (const g of groups) {
                out += "\n" + g.pos + "\n"
                g.senses.forEach((s, i) => { out += (i + 1) + ". " + s.definition + (s.examples.length ? " — “" + s.examples[0] + "”" : "") + "\n" })
            }
            if (!groups.length)
                for (const b of webster) {
                    out += "\n" + b.pos + "\n"
                    b.senses.forEach((s, i) => { out += (s.number || (i + 1)) + ". " + Dictionary.plain(s.html) + "\n" })
                }
        } else if (zirah) {
            for (const s of (e.sections || []))
                for (const b of s.blocks) {
                    out += "\n" + b.head + (b.rom ? "  " + b.rom : "") + (b.pos ? " (" + b.pos + ")" : "") + "\n"
                    b.senses.forEach((m, i) => { out += (i + 1) + ". " + m.text + "\n" })
                    for (const m of b.matches) out += "• " + m.word + (m.rom ? " (" + m.rom + ")" : "") + (m.gloss ? " — " + m.gloss : "") + "\n"
                }
        } else {
            for (const b of (e.blocks || [])) out += "\n" + b.head + (b.pos ? " (" + b.pos + ")" : "") + "\n" + b.lines.join("\n") + "\n"
        }
        Dictionary.copy(out.trim())
        Dictionary.message(qsTr("Copied “%1”.").arg(e.word))
    }

    component Small: Text { color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12); wrapMode: Text.Wrap }
    component Head: Text { color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    component Reading: Text {
        color: Theme.c.text
        font.family: Look.serif; font.pixelSize: Theme.fs(15.5)
        wrapMode: Text.Wrap
        lineHeight: 1.2
        linkColor: Look.link
        onLinkActivated: (l) => view.go(l)
        HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
    component Chip: Rectangle {
        id: chip
        property string word
        property string tag: ""
        property bool strong: false
        width: chipRow.implicitWidth + 20; height: 28
        radius: Look.square ? 0 : 14
        color: chipMouse.containsMouse ? Theme.c.hover : (strong ? Look.accentSoft : Look.chip)
        border.width: 1; border.color: Look.chipBorder
        Accessible.role: Accessible.Button
        Accessible.name: word + (tag ? ", " + tag : "")
        activeFocusOnTab: true
        Keys.onReturnPressed: view.go(word)
        Keys.onSpacePressed: view.go(word)
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            Text { text: chip.word; color: Theme.c.text; font.family: /[\u0600-\u06FF]/.test(chip.word) ? Look.scriptFont(/[ټډړښږګڼېۍ]/.test(chip.word) ? "pus" : "urd") : view.t.font; font.pixelSize: Theme.fs(12.5) }
            Text { visible: chip.tag !== ""; anchors.verticalCenter: parent.verticalCenter; text: chip.tag; color: Look.pos; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.italic: true }
        }
        Rectangle { visible: chip.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: Theme.c.accent }
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.go(chip.word) }
    }
    component Rule: Rectangle { width: parent ? parent.width : 0; height: 1; color: Look.line }

    // ---- The bar: back, forward; copy, settings ----
    Item {
        id: bar
        x: 16; y: 12
        width: parent.width - 32; height: 32
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            IconBtn { command: "back"; icon: "back"; tip: qsTr("Back (Alt+Left)"); enabled: Dictionary.canBack; onClicked: Dictionary.back() }
            IconBtn { command: "forward"; icon: "forward"; tip: qsTr("Forward (Alt+Right)"); enabled: Dictionary.canForward; onClicked: Dictionary.forward() }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !Dictionary.online && view.english
                text: qsTr("Offline only")
                color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
            }
            IconBtn { command: "copyAll"; icon: "copy"; tip: qsTr("Copy the meanings (Ctrl+Shift+C)"); enabled: view.found; onClicked: view.copyAll() }
            IconBtn { command: "preferences"; icon: "gear"; tip: qsTr("Dictionary settings (Ctrl+,)"); onClicked: view.openSettings() }
        }
    }

    Flickable {
        id: flick
        anchors.top: bar.bottom; anchors.topMargin: 4
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        visible: view.started
        clip: true
        contentHeight: body.implicitHeight + 40
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: body
            x: Math.max(28, (flick.width - 760) / 2); y: 10
            width: Math.min(760, flick.width - 56)
            spacing: 16

            // ---- The word ----
            Column {
                width: parent.width
                spacing: 6
                Row {
                    spacing: 14
                    Text {
                        id: headword
                        text: view.e.word || ""
                        color: Theme.c.text
                        font.family: view.headFont; font.pixelSize: Theme.fs(40)
                        font.weight: view.headFont === Look.serif ? Font.DemiBold : Font.Normal
                        width: Math.min(implicitWidth, body.width - 200)
                        elide: Text.ElideRight
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    IconBtn {
                        anchors.verticalCenter: headword.verticalCenter
                        visible: view.found
                        icon: "speaker"
                        primary: Dictionary.saying !== ""
                        text: Dictionary.speechState === "getting" ? (Dictionary.speechProgress > 0 ? qsTr("Getting speech… %1%").arg(Dictionary.speechProgress) : qsTr("Getting speech…")) : ""
                        tip: Dictionary.speech ? qsTr("Say “%1”").arg(view.e.word) : qsTr("Say it (speech comes as an add-on, about 11 MB, the first time)")
                        enabled: Dictionary.speechState !== "getting"
                        onClicked: view.sayIt()
                    }
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: {
                        const bits = []
                        if (view.e.syllables && view.e.syllables !== view.e.word) bits.push(view.esc(view.e.syllables))
                        // (Webster's marks only when they're the whole word's, not "-fȧst")
                        const wp = view.webster.length ? String(view.webster[0].pronunciation || "") : ""
                        const pron = Dictionary.ipa || (wp && !wp.startsWith("-") && !wp.endsWith("-") ? wp : "")
                        if (pron) bits.push(view.esc(pron))
                        if (view.english) {
                            const pos = view.groups.map(g => g.pos)
                            if (!pos.length && view.webster.length) pos.push(view.webster[0].pos)
                            if (pos.length) bits.push("<i>" + view.esc(pos.join(", ")) + "</i>")
                        } else if (view.zirah) {
                            const b = view.fb
                            if (b.rom) bits.push(view.esc(b.rom))
                            if (b.ipa) bits.push("/" + view.esc(b.ipa) + "/")
                            if (b.pos) bits.push("<i>" + view.esc(b.pos) + "</i>")
                            // (last: written with its vowel marks, and the line stays left to right)
                            if (b.voc && b.voc !== view.e.word) bits.push(view.esc(b.voc))
                        } else if (view.e.blocks && view.e.blocks.length) {
                            if (view.e.blocks[0].pron) bits.push("/" + view.esc(view.e.blocks[0].pron) + "/")
                            if (view.e.blocks[0].pos) bits.push("<i>" + view.esc(view.e.blocks[0].pos) + "</i>")
                        }
                        return bits.join("  ·  ")
                    }
                    color: Look.quote
                    font.family: Look.serif; font.pixelSize: Theme.fs(17)
                }
                Small {
                    width: parent.width
                    visible: (view.e.shownFor || "") !== ""
                    textFormat: Text.StyledText
                    text: qsTr("Shown for “%1”, a form of <b>%2</b>.").arg(view.esc(view.e.shownFor || "")).arg(view.esc(view.e.word || ""))
                }
                Reading {
                    width: parent.width
                    visible: view.english && (view.e.origin || "") !== ""
                    textFormat: Text.StyledText
                    font.pixelSize: Theme.fs(13.5)
                    color: Look.quote
                    text: "<b>" + qsTr("Origin") + "</b>  " + view.iso(view.e.origin || "")
                }
            }

            Segmented {
                visible: view.english && view.found && view.groups.length > 0
                options: [{ label: qsTr("Meanings %1").arg(view.senseCount), value: "meanings" },
                          { label: qsTr("Similar words %1").arg((view.e.similar || []).length + (view.e.opposites || []).length), value: "similar" },
                          { label: qsTr("Word family %1").arg((view.e.family || []).length), value: "family" }]
                current: view.tab
                fontSize: 12.5
                itemHeight: 28
                onPicked: (v) => view.tab = v
            }

            // ---- Meanings (WordNet) ----
            Repeater {
                model: view.english && (view.tab === "meanings" || view.groups.length === 0) ? view.groups : []
                delegate: Column {
                    id: group
                    required property var modelData
                    width: body.width
                    spacing: 10
                    Row {
                        spacing: 10
                        Text { text: group.modelData.pos; color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(19); font.italic: true; font.weight: Font.DemiBold }
                        Small {
                            anchors.baseline: parent.children[0].baseline
                            text: group.modelData.senses.length === 1 ? qsTr("1 meaning") : qsTr("%1 meanings").arg(group.modelData.senses.length)
                        }
                    }
                    Repeater {
                        model: group.modelData.senses
                        delegate: Item {
                            id: sense
                            required property var modelData
                            required property int index
                            width: body.width
                            height: senseCol.implicitHeight
                            Text {
                                width: 26
                                text: (sense.index + 1)
                                horizontalAlignment: Text.AlignRight
                                color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold
                            }
                            Column {
                                id: senseCol
                                x: 38; width: parent.width - 38
                                spacing: 4
                                Reading { width: parent.width; text: sense.modelData.definition; textFormat: Text.PlainText }
                                Reading {
                                    width: parent.width
                                    visible: sense.modelData.examples.length > 0
                                    textFormat: Text.PlainText
                                    text: sense.modelData.examples.slice(0, 3).map(x => "“" + x + "”").join("  ·  ")
                                    color: Look.quote; font.italic: true; font.pixelSize: Theme.fs(14.5)
                                }
                                Reading {
                                    width: parent.width
                                    visible: sense.modelData.synonyms.length > 0
                                    textFormat: Text.StyledText
                                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                                    text: "<font color=\"" + Theme.c.muted + "\">" + qsTr("Similar:") + "</font> " + view.links(sense.modelData.synonyms)
                                }
                                Reading {
                                    width: parent.width
                                    visible: sense.modelData.opposites.length > 0
                                    textFormat: Text.StyledText
                                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                                    text: "<font color=\"" + Theme.c.muted + "\">" + qsTr("Opposite:") + "</font> " + view.links(sense.modelData.opposites)
                                }
                                Reading {
                                    width: parent.width
                                    visible: (sense.modelData.kindOf || "") !== "" && sense.modelData.synonyms.length === 0
                                    textFormat: Text.StyledText
                                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                                    text: "<font color=\"" + Theme.c.muted + "\">" + qsTr("A kind of") + "</font> " + view.links([sense.modelData.kindOf || ""])
                                }
                            }
                        }
                    }
                }
            }

            // ---- Webster's 1913 (GCIDE) ----
            Column {
                visible: view.english && (view.tab === "meanings" || view.groups.length === 0) && view.webster.length > 0
                width: body.width
                spacing: 12
                Rule { visible: view.groups.length > 0 }
                Row {
                    spacing: 10
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.book; size: 16; lineWidth: 2; color: Look.pos }
                    Text { text: qsTr("Webster’s 1913"); color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold }
                    Small { anchors.verticalCenter: parent.verticalCenter; text: view.groups.length ? qsTr("older meanings, phrases and notes") : qsTr("only Webster’s has this word") }
                }
                Repeater {
                    model: view.showAllWebster ? view.webster : view.webster.slice(0, 3)
                    delegate: Column {
                        id: block
                        required property var modelData
                        property bool all: false
                        readonly property var senses: modelData.senses || []
                        width: body.width
                        spacing: 6
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            // Webster's shortens a sound already given ("-fȧst" after stead): left out
                            readonly property string pron: String(block.modelData.pronunciation || "")
                            readonly property bool wholePron: pron !== "" && !pron.startsWith("-") && !pron.endsWith("-")
                            text: "<b>" + view.esc(block.modelData.syllables || block.modelData.headword) + "</b>"
                                  + (wholePron ? "  <font color=\"" + Look.quote + "\">" + view.esc(pron) + "</font>" : "")
                                  + (block.modelData.pos ? "  <i><font color=\"" + Look.pos + "\">" + view.esc(block.modelData.pos) + "</font></i>" : "")
                            color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(16.5)
                        }
                        Reading {
                            width: parent.width
                            visible: (block.modelData.origin || "") !== "" && block.modelData.origin !== view.e.origin
                            textFormat: Text.StyledText
                            font.pixelSize: Theme.fs(13.5); color: Look.quote
                            text: "<b>" + qsTr("Origin") + "</b>  " + view.iso(block.modelData.origin || "")
                        }
                        Repeater {
                            model: block.all ? block.senses : block.senses.slice(0, 6)
                            delegate: Item {
                                id: ws
                                required property var modelData
                                required property int index
                                width: body.width
                                height: wsText.implicitHeight
                                Text {
                                    width: 26
                                    text: ws.modelData.number || (block.senses.length > 1 ? String(ws.index + 1) : "•")
                                    horizontalAlignment: Text.AlignRight
                                    color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold
                                }
                                Reading {
                                    id: wsText
                                    x: 38; width: parent.width - 38
                                    textFormat: Text.StyledText
                                    font.pixelSize: Theme.fs(14.5)
                                    text: (ws.modelData.label ? "<i><font color=\"" + Theme.c.muted + "\">" + view.esc(ws.modelData.label) + "</font></i>  " : "") + ws.modelData.html
                                }
                            }
                        }
                        Text {
                            visible: block.senses.length > 6
                            x: 38
                            text: block.all ? qsTr("Fewer") : qsTr("All %1 meanings").arg(block.senses.length)
                            color: Look.link; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: block.all = !block.all }
                        }
                        Repeater {
                            model: block.all || block.senses.length <= 6 ? (block.modelData.phrases || []).slice(0, 12) : []
                            delegate: Reading {
                                required property string modelData
                                x: 38; width: body.width - 38
                                textFormat: Text.StyledText
                                font.pixelSize: Theme.fs(13.5)
                                text: modelData
                            }
                        }
                        Repeater {
                            model: block.modelData.synonyms || []
                            delegate: Reading {
                                required property string modelData
                                x: 38; width: body.width - 38
                                textFormat: Text.StyledText
                                font.pixelSize: Theme.fs(13.5)
                                text: "<b>" + qsTr("Synonyms") + "</b>  " + modelData
                            }
                        }
                        Repeater {
                            model: block.modelData.notes || []
                            delegate: Reading {
                                required property string modelData
                                x: 38; width: body.width - 38
                                textFormat: Text.StyledText
                                font.pixelSize: Theme.fs(13.5); color: Look.quote
                                text: "<b>" + qsTr("Note") + "</b>  " + modelData
                            }
                        }
                    }
                }
                IconBtn {
                    visible: view.webster.length > 3 && !view.showAllWebster
                    text: qsTr("All %1 of Webster’s entries").arg(view.webster.length)
                    icon: "down"
                    onClicked: view.showAllWebster = true
                }
            }

            // ---- Similar words and opposites ----
            Column {
                visible: view.english && view.found && view.tab === "similar"
                width: body.width
                spacing: 10
                Head { text: qsTr("Similar words") }
                Small { visible: (view.e.similar || []).length === 0; text: qsTr("WordNet has no similar words for “%1”.").arg(view.e.word || "") }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater { model: view.tab === "similar" ? (view.e.similar || []) : []; delegate: Chip { required property string modelData; word: modelData } }
                }
                Head { visible: (view.e.opposites || []).length > 0; topPadding: 6; text: qsTr("Opposites") }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater { model: view.tab === "similar" ? (view.e.opposites || []) : []; delegate: Chip { required property string modelData; word: modelData; strong: true } }
                }
                Rule {}
                Head { text: qsTr("By meaning") }
                Repeater {
                    model: {
                        if (view.tab !== "similar") return []
                        const out = []
                        for (const g of view.groups)
                            for (const s of g.senses)
                                if (s.synonyms.length || s.opposites.length || s.similar.length) out.push({ pos: g.pos, s: s })
                        return out.slice(0, 24)
                    }
                    delegate: Column {
                        id: bm
                        required property var modelData
                        width: body.width
                        spacing: 5
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            textFormat: Text.StyledText
                            text: "<i><font color=\"" + Look.pos + "\">" + view.esc(bm.modelData.pos) + "</font></i>  " + view.esc(bm.modelData.s.definition)
                            color: Look.quote; font.family: Look.serif; font.pixelSize: Theme.fs(14)
                        }
                        Flow {
                            width: parent.width; spacing: 6
                            Repeater { model: bm.modelData.s.synonyms.concat(bm.modelData.s.similar); delegate: Chip { required property string modelData; word: modelData } }
                            Repeater { model: bm.modelData.s.opposites; delegate: Chip { required property string modelData; word: modelData; tag: qsTr("opposite"); strong: true } }
                        }
                    }
                }
            }

            // ---- Word family ----
            Column {
                visible: view.english && view.found && view.tab === "family"
                width: body.width
                spacing: 10
                Head { text: qsTr("Word family") }
                Small {
                    width: parent.width
                    text: (view.e.family || []).length ? qsTr("Words made from “%1”, or that it’s made from.").arg(view.e.word || "")
                                                       : qsTr("WordNet links no other words to “%1”.").arg(view.e.word || "")
                }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater { model: view.tab === "family" ? (view.e.family || []) : []; delegate: Chip { required property var modelData; word: modelData.word; tag: modelData.pos } }
                }
            }

            // ---- Zirah's Urdu, Pashto and English: the word in all three ----
            Grid {
                id: strip
                visible: view.zirah && view.found && (view.e.strip || []).length > 0
                width: body.width
                columns: width > 520 ? 3 : 1
                columnSpacing: 8; rowSpacing: 8
                // Side by side, the three cards are as tall as the tallest
                property real tallest: 74
                function measure() {
                    let t = 74
                    for (let i = 0; i < stripCards.count; i++) { const c = stripCards.itemAt(i); if (c) t = Math.max(t, c.own) }
                    tallest = t
                }
                Repeater {
                    id: stripCards
                    model: strip.visible ? view.e.strip : []
                    delegate: Rectangle {
                        id: card
                        required property var modelData
                        readonly property string code: modelData.code
                        readonly property bool rtl: code !== "eng"
                        readonly property color ink: Look.langInk(code)
                        width: strip.columns === 3 ? (strip.width - 16) / 3 : strip.width
                        readonly property real own: cardCol.implicitHeight + 18
                        height: strip.columns === 3 ? strip.tallest : own
                        onOwnChanged: strip.measure()
                        Component.onCompleted: strip.measure()
                        radius: Look.ir
                        color: Look.langTint(code)
                        border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                        Column {
                            id: cardCol
                            x: 11; y: 9; width: parent.width - 22
                            spacing: 2
                            Text {
                                width: parent.width
                                horizontalAlignment: card.rtl ? Text.AlignRight : Text.AlignLeft
                                text: card.modelData.name
                                color: card.ink; opacity: 0.85
                                font.family: card.rtl ? Look.scriptFont("pus") : view.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: card.rtl ? Text.AlignRight : Text.AlignLeft
                                visible: card.modelData.words.length > 0
                                wrapMode: Text.Wrap
                                textFormat: Text.RichText
                                text: card.modelData.words.map(w => view.link(w.word, card.ink)).join(card.rtl ? "، " : ", ")
                                color: card.ink
                                font.family: Look.scriptFont(card.code)
                                font.pixelSize: Theme.fs(card.code === "urd" ? 18 : 19)
                                font.weight: card.rtl ? Font.Normal : Font.DemiBold
                                onLinkActivated: (w) => view.go(w)
                                HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: card.rtl ? Text.AlignRight : Text.AlignLeft
                                visible: text !== ""
                                wrapMode: Text.Wrap
                                text: card.rtl ? card.modelData.words.map(w => w.rom || "").filter(r => r).join(", ")
                                               : (card.modelData.words.length ? (card.modelData.words[0].gloss || "") : "")
                                color: card.ink; opacity: 0.8
                                font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.italic: card.rtl
                                maximumLineCount: 3; elide: Text.ElideRight
                            }
                            Text {
                                visible: card.modelData.words.length === 0
                                width: parent.width
                                horizontalAlignment: card.rtl ? Text.AlignRight : Text.AlignLeft
                                text: "—"
                                color: card.ink; opacity: 0.6
                                font.pixelSize: Theme.fs(17)
                            }
                        }
                    }
                }
            }

            // ---- Zirah's Urdu, Pashto and English: each language's part ----
            Repeater {
                model: view.zirah && view.found ? (view.e.sections || []) : []
                delegate: Column {
                    id: sec
                    required property var modelData
                    required property int index
                    readonly property string from: modelData.code
                    readonly property string to: modelData.to
                    readonly property bool through: from !== "eng" && to !== "eng"
                    width: body.width
                    spacing: 8
                    Rule {}
                    Row {
                        spacing: 10
                        Text {
                            text: sec.from === "eng" ? (sec.to === "urd" ? qsTr("In Urdu") : qsTr("In Pashto"))
                                : sec.to === "eng" ? (sec.from === "urd" ? qsTr("As an Urdu word") : qsTr("As a Pashto word"))
                                : (sec.to === "pus" ? qsTr("Pashto words with the same meaning") : qsTr("Urdu words with the same meaning"))
                            color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: pill.implicitWidth + 14; height: pill.implicitHeight + 2
                            radius: height / 2
                            readonly property string code: sec.from === "eng" || sec.through ? sec.to : sec.from
                            color: Look.langTint(code)
                            Text {
                                id: pill
                                anchors.centerIn: parent
                                text: parent.code === "urd" ? "اردو" : "پښتو"
                                color: Look.langInk(parent.code)
                                font.family: Look.scriptFont("pus"); font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                    Small {
                        visible: sec.through
                        width: body.width
                        text: qsTr("Matched through their English meanings: check a word before you rely on it.")
                    }
                    Repeater {
                        model: sec.modelData.blocks
                        delegate: Column {
                            id: fbl
                            required property var modelData
                            required property int index
                            readonly property var b: modelData
                            width: body.width
                            spacing: 6
                            // A second word written the same way, or the word in another section
                            Text {
                                visible: !sec.through && sec.from !== "eng" && (fbl.index > 0 || sec.index > 0)
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.RichText   // (StyledText can't change the font)
                                // (a left-to-right mark first: the line reads as the page does)
                                text: "&#x200E;<span style=\"font-family:'" + Look.scriptFont(sec.from) + "'; font-size:" + Math.round(Theme.fs(22)) + "px\">" + view.esc(fbl.b.head) + "</span>"
                                      + [fbl.b.voc && fbl.b.voc !== fbl.b.head ? view.esc(fbl.b.voc) : "", fbl.b.rom ? view.esc(fbl.b.rom) : "",
                                         fbl.b.ipa ? "/" + view.esc(fbl.b.ipa) + "/" : "", fbl.b.pos ? "<i>" + view.esc(fbl.b.pos) + "</i>" : ""]
                                        .filter(x => x).map(x => "  ·  " + x).join("")
                                color: Look.quote; font.family: Look.serif; font.pixelSize: Theme.fs(15)
                            }
                            Small {
                                width: parent.width
                                visible: text !== ""
                                textFormat: Text.StyledText
                                text: [fbl.b.note ? "<i>" + view.esc(fbl.b.note) + "</i>" : "",
                                       fbl.b.forms ? "<b>" + qsTr("Forms") + "</b>  " + view.iso(view.esc(fbl.b.forms)) : ""].filter(x => x).join("  ·  ")
                            }
                            // Meanings, with their examples
                            Repeater {
                                model: fbl.b.senses
                                delegate: Row {
                                    id: fs
                                    required property var modelData
                                    required property int index
                                    width: body.width
                                    spacing: 8
                                    Text {
                                        width: 22; horizontalAlignment: Text.AlignRight
                                        text: fs.index + 1
                                        color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold
                                    }
                                    Column {
                                        id: fsCol
                                        width: body.width - 30
                                        spacing: 3
                                        Reading { width: fsCol.width; textFormat: Text.PlainText; text: fs.modelData.text; color: Theme.c.text }
                                        Repeater {
                                            model: fs.modelData.examples.slice(0, 4)
                                            delegate: Column {
                                                required property var modelData
                                                width: fsCol.width
                                                leftPadding: 10
                                                Text {
                                                    width: fsCol.width - 10
                                                    wrapMode: Text.Wrap
                                                    text: modelData.text
                                                    color: Theme.c.text
                                                    font.family: Look.scriptFont(sec.from); font.pixelSize: Theme.fs(sec.from === "urd" ? 15.5 : 16.5)
                                                }
                                                Text {
                                                    width: fsCol.width - 10
                                                    wrapMode: Text.Wrap
                                                    text: (modelData.rom ? modelData.rom + "  ·  " : "") + modelData.translation
                                                    color: Look.quote; font.family: Look.serif; font.italic: true; font.pixelSize: Theme.fs(13.5)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            // The other language's words (English → Urdu, Urdu → Pashto …)
                            Repeater {
                                model: fbl.b.matches
                                delegate: Rectangle {
                                    id: mrow
                                    required property var modelData
                                    readonly property string code: sec.to
                                    width: body.width
                                    height: mcol.implicitHeight + 12
                                    radius: Look.rowR
                                    color: mmouse.containsMouse ? Theme.c.hover : "transparent"
                                    Row {
                                        x: 6; y: 6
                                        spacing: 14
                                        Text {
                                            id: mword
                                            width: Math.min(implicitWidth, body.width * 0.4)
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: mrow.modelData.word
                                            elide: Text.ElideRight
                                            color: Look.langInk(mrow.code)
                                            font.family: Look.scriptFont(mrow.code); font.pixelSize: Theme.fs(mrow.code === "urd" ? 19 : 20)
                                        }
                                        Column {
                                            id: mcol
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: body.width - mword.width - 30
                                            Text {
                                                width: parent.width
                                                visible: text !== ""
                                                elide: Text.ElideRight
                                                textFormat: Text.StyledText
                                                text: [mrow.modelData.rom ? view.esc(mrow.modelData.rom) : "", mrow.modelData.pos ? "<i>" + view.esc(mrow.modelData.pos) + "</i>" : ""].filter(x => x).join("  ·  ")
                                                color: Look.quote; font.family: Look.serif; font.pixelSize: Theme.fs(13)
                                            }
                                            Text {
                                                width: parent.width
                                                visible: text !== ""
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 2; elide: Text.ElideRight
                                                text: sec.through ? qsTr("both mean “%1”").arg(mrow.modelData.gloss) : mrow.modelData.gloss
                                                color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(14)
                                            }
                                        }
                                    }
                                    MouseArea {
                                        id: mmouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        Accessible.role: Accessible.Link
                                        Accessible.name: mrow.modelData.word
                                        onClicked: view.go(mrow.modelData.word)
                                    }
                                }
                            }
                            // Words like it, and where it comes from
                            Text {
                                visible: (fbl.b.also || []).length > 0
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.RichText
                                linkColor: Look.link
                                text: "<b>" + qsTr("Similar words") + "</b>  <span style=\"font-family:'" + Look.scriptFont(sec.from) + "'\">"
                                      + (fbl.b.also || []).map(w => view.link(w, Look.link)).join("، ") + "</span>"
                                color: Look.quote; font.family: view.t.font; font.pixelSize: Theme.fs(13.5)
                                onLinkActivated: (w) => view.go(w)
                                HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                            }
                            Reading {
                                visible: (fbl.b.origin || "") !== ""
                                width: parent.width
                                textFormat: Text.StyledText
                                font.pixelSize: Theme.fs(13)
                                color: Look.quote
                                text: "<b>" + qsTr("Origin") + "</b>  " + view.iso(view.esc(fbl.b.origin || ""))
                            }
                        }
                    }
                }
            }
            Small {
                visible: view.zirah && view.found
                width: body.width
                topPadding: 6
                text: qsTr("From Wiktionary (CC BY-SA) and OPED, the Austrian Academy of Sciences’ Pashto–English dictionary (CC BY).")
            }

            // ---- A language add-on's word ----
            Repeater {
                model: !view.english && !view.zirah && view.found ? (view.e.blocks || []) : []
                delegate: Column {
                    id: lb
                    required property var modelData
                    required property int index
                    width: body.width
                    spacing: 6
                    Rule { visible: lb.index > 0 }
                    Text {
                        visible: lb.index > 0 || lb.modelData.head.toLowerCase() !== String(view.e.word).toLowerCase()
                        text: lb.modelData.head + (lb.modelData.pos ? "  " : "")
                        color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: lb.modelData.lines.slice(0, 60)
                        delegate: Reading {
                            required property string modelData
                            required property int index
                            width: body.width
                            textFormat: Text.PlainText
                            text: modelData
                            font.pixelSize: Theme.fs(index === 0 ? 16.5 : 14.5)
                            color: index === 0 ? Theme.c.text : Look.quote
                        }
                    }
                }
            }

            // ---- Not found ----
            Column {
                visible: view.started && !view.found
                width: body.width
                spacing: 10
                Reading {
                    width: parent.width
                    textFormat: Text.StyledText
                    text: view.english ? qsTr("“%1” isn’t in the dictionaries on this computer.").arg(view.esc(view.e.query || view.e.word || ""))
                                       : qsTr("“%1” isn’t in %2.").arg(view.esc(view.e.query || view.e.word || "")).arg(view.esc(Dictionary.languageTitle))
                }
                Head { visible: (view.e.suggestions || []).length > 0; text: qsTr("Did you mean") }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater { model: view.e.suggestions || []; delegate: Chip { required property string modelData; word: modelData; strong: true } }
                }
            }

            // ---- Wiktionary ----
            Rectangle {
                visible: view.english && view.started && (view.web.state || "") !== "" || (view.english && view.started && !view.found && !Dictionary.online)
                width: body.width
                height: webCol.implicitHeight + 28
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Column {
                    id: webCol
                    x: 16; y: 14; width: parent.width - 32
                    spacing: 8
                    Row {
                        spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.globe; size: 15; lineWidth: 2; color: Theme.c.text }
                        Head { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Wiktionary") }
                        Small { anchors.verticalCenter: parent.verticalCenter; visible: view.web.state === "done"; text: qsTr("online · CC BY-SA 4.0") }
                    }
                    Small {
                        width: parent.width
                        visible: text !== ""
                        text: !Dictionary.online && (view.web.state || "") === "" ? qsTr("Looking online is off, so Wiktionary wasn’t asked.")
                              : view.web.state === "asking" ? qsTr("Asking Wiktionary about “%1”…").arg(view.web.word)
                              : view.web.state === "notfound" ? qsTr("Wiktionary doesn’t have “%1” either.").arg(view.web.word)
                              : view.web.state === "offline" ? qsTr("This computer is offline, so Wiktionary couldn’t be asked.")
                              : view.web.state === "failed" ? qsTr("Wiktionary couldn’t be asked: %1").arg(view.web.detail || qsTr("no answer"))
                              : ""
                    }
                    Row {
                        visible: !Dictionary.online && (view.web.state || "") === ""
                        spacing: 8
                        IconBtn { command: "lookOnline"; icon: "globe"; text: qsTr("Ask Wiktionary this once"); onClicked: Dictionary.lookOnline() }
                        IconBtn { icon: "gear"; text: qsTr("Settings"); onClicked: view.openSettings() }
                    }
                    Repeater {
                        model: view.web.state === "done" ? (view.web.entries || []) : []
                        delegate: Column {
                            id: we
                            required property var modelData
                            width: webCol.width
                            spacing: 5
                            Text { text: we.modelData.pos; color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(16); font.italic: true; font.weight: Font.DemiBold }
                            Repeater {
                                model: we.modelData.definitions
                                delegate: Item {
                                    id: wd
                                    required property var modelData
                                    required property int index
                                    width: webCol.width
                                    height: wdCol.implicitHeight
                                    Text { width: 22; horizontalAlignment: Text.AlignRight; text: wd.index + 1; color: Look.pos; font.family: Look.serif; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                                    Column {
                                        id: wdCol
                                        x: 32; width: parent.width - 32
                                        spacing: 3
                                        Reading { width: parent.width; textFormat: Text.PlainText; font.pixelSize: Theme.fs(14.5); text: wd.modelData.text }
                                        Repeater {
                                            model: wd.modelData.examples || []
                                            delegate: Reading { required property string modelData; width: wdCol.width; textFormat: Text.PlainText; font.italic: true; font.pixelSize: Theme.fs(13.5); color: Look.quote; text: "“" + modelData + "”" }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        visible: view.web.state === "done" && (view.web.url || "") !== ""
                        text: qsTr("Open the page on Wiktionary")
                        color: Look.link; font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: Qt.openUrlExternally(view.web.url) }
                    }
                }
            }

            // ---- Where this comes from ----
            Column {
                visible: view.started && (view.found || !view.english)
                width: body.width
                spacing: 6
                Rule {}
                // (Also ask Wiktionary goes under the sources when they're long)
                Flow {
                    width: parent.width
                    spacing: 14
                    TextMetrics { id: fromWords; text: fromText.text; font: fromText.font }
                    Small {
                        id: fromText
                        width: Math.min(Math.ceil(fromWords.advanceWidth) + 1, parent.width)
                        text: view.english ? ((view.e.sources || []).length ? qsTr("From %1, on this computer.").arg(view.e.sources.join(qsTr(" and "))) : "")
                                           : view.zirah ? ""
                                           : qsTr("From FreeDict: %1, on this computer.").arg(view.e.source || view.e.title || "")
                    }
                    Text {
                        visible: view.english && view.found && Dictionary.online && (view.web.state || "") === ""
                        text: qsTr("Also ask Wiktionary")
                        color: Look.link; font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: Dictionary.lookOnline() }
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom; visible: view.started }

    // ---- Before the first word ----
    Column {
        visible: !view.started
        anchors.centerIn: parent
        width: Math.min(480, parent.width - 60)
        spacing: 12
        FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "dictionary"; size: 80 }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: Dictionary.hasData ? qsTr("Look up a word") : qsTr("The dictionaries aren’t here")
            color: Theme.c.text; font.family: Look.serif; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: !Dictionary.hasData ? qsTr("Zirah Dictionary reads WordNet and Webster’s 1913 from /usr/share/zirah/dictionary, and they’re missing.")
                : view.three ? qsTr("Type a word in Urdu, Pashto or English. Its meanings come in all three, from Wiktionary and the Austrian Academy of Sciences’ Pashto dictionary, all on this computer.")
                : qsTr("Type in the search on the left. Meanings, similar words and word families come from WordNet, older meanings and origins from Webster’s 1913, all on this computer.")
            color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.2
        }
        Flow {
            visible: Dictionary.hasData
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 360)
            spacing: 6
            Repeater { model: view.three ? ["پانی", "کتاب", "دوست", "کور", "ښار", "water", "friend"] : ["serendipity", "steadfast", "ephemeral", "vault", "candour"]
                       delegate: Chip { required property string modelData; word: modelData } }
        }
    }
}
