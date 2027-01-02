import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Language & Region (the canvas board "Control Panel:
// Everyday"): your languages as cards that say hello in their own words, in
// order; the formats shown as the real thing (a calendar page, the clock, a
// date, a number, a price); the time zone on a map that shows where it's
// night now, and a picker that finds a place by city. Languages and formats
// go to apps opened from now on (the shell hands them over), the top bar's
// clock at once.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#22C55E", t, c)
    readonly property var langs: Region.languages
    readonly property var sm: Region.samples
    readonly property var clk: Region.clock
    // The person's choice, else their formats' language's (Region.samples)
    readonly property bool h24: page.sm.h24 !== false
    readonly property bool weekOn: Appearance.prefs["clock.week"] !== false
    // ISO 8601 week (Monday first; week 1 holds the year's first Thursday), as the shell counts it
    function isoWeek(d) {
        const t = new Date(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()))
        t.setUTCDate(t.getUTCDate() + 4 - (t.getUTCDay() || 7))
        return Math.ceil(((t - new Date(Date.UTC(t.getUTCFullYear(), 0, 1))) / 86400000 + 1) / 7)
    }
    property bool tzOpen: false

    Connections { target: Appearance; function onChanged() { Region.refresh() } }
    // "language/fonts" (zirah-open language: Zirah Reader's book needs the
    // CJK fonts): the Typing card, where "Get the fonts" is
    onHostChanged: {
        if (host && host.subPage === "fonts") fontsLater.start()
        if (host && host.subPage === "spelling") spellingLater.start()
        if (host && host.subPage.startsWith("add-spelling")) addLater.ask(host.subPage)
    }
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "language/fonts") fontsLater.start()
            if (p === "language/spelling") spellingLater.start()
            if (p.startsWith("language/add-spelling")) addLater.ask(p.substring(9))
        }
    }
    // "language/add-spelling-ru" (zirah-open add-spelling ru: an app's "Check
    // Russian spelling too…"): Add a language, only those Zirah can check, with
    // Russian picked; the place goes back to the page (so it isn't opened
    // again next time)
    Timer {
        id: addLater
        interval: 200
        property string lang: ""
        function ask(sub) { lang = sub.length > 13 ? sub.substring(13) : ""; restart() }
        onTriggered: {
            if (page.host && page.host.subPage !== "") page.host.open("language", true)
            if (!Region.busy) page.openAdd("spelling", lang)
        }
    }
    Timer { id: fontsLater; interval: 150; onTriggered: if (page.host) page.host.scrollToItem(typingCard) }   // once laid out
    // "language/spelling" (zirah-open spelling: an app's "Language & Region…" in its spelling menu)
    Timer { id: spellingLater; interval: 150; onTriggered: if (page.host) page.host.scrollToItem(spellingCard) }
    // The samples' time and the map's night move on
    Timer { interval: 30000; repeat: true; running: true; onTriggered: Region.refresh() }
    Component.onCompleted: Region.refresh()

    function codes() { return page.langs.map((l) => l.code) }
    function openAdd(show, pick) {
        addLanguage.menusIn = page.menusIn
        addLanguage.openWith(Region.languageChoices().filter((l) => page.codes().indexOf(l.value) < 0), show, pick)
    }
    // Zirah's menus are in the first language it speaks ("English", from "English (UK)")
    readonly property string menusIn: {
        for (const l of page.langs) if (!l.spelling) return String(l.name).replace(/\s*\(.*\)$/, "")
        return ""
    }
    // The last spelling-only language, for the footer: {code, name, getting}
    readonly property var spellingOne: {
        for (let i = page.langs.length - 1; i >= 0; --i) {
            const l = page.langs[i]
            if (!l.spelling) continue
            const pack = TypingSettings.languagePack(l.code)
            const p = TypingSettings.packs[pack]
            // (here: the spelling service has its list; not yet: the Spelling card says why, with Get it)
            const s = Spelling.languages.find((x) => x.code === l.code)
            return { code: l.code, name: addLanguage.nameOf(l.code), getting: !!p && p.state === "getting", first: i === 0,
                     here: !!s && (s.state === "ready" || s.state === "apps") }
        }
        return null
    }
    function moveFirst(code) { Region.setLanguages([code].concat(codes().filter((c) => c !== code))) }
    function remove(code) { Region.setLanguages(codes().filter((c) => c !== code)) }

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Tile: Rectangle {
        radius: page.c.itemRadius
        color: page.c.mono ? page.c.bg : page.c.card
        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
    }

    Text {
        visible: Region.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Region.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- Languages -----------------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 10
            Text { id: langTitle; text: qsTr("Languages"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Small { anchors.baseline: langTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - langTitle.width - 10)); wrapMode: Text.NoWrap; elide: Text.ElideRight; text: qsTr("Apps use the first one they have, in this order.") }
        }
        Flow {
            width: parent.width
            spacing: 10
            Repeater {
                model: page.langs
                delegate: Tile {
                    id: lang
                    required property var modelData
                    required property int index
                    width: 210; height: 62
                    Rectangle {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        width: 24; height: 24; radius: page.c.square ? 0 : 12
                        color: lang.index === 0 ? page.hue.mid : "transparent"
                        border.width: lang.index === 0 ? 0 : 1.5; border.color: page.hue.mid
                        Text { anchors.centerIn: parent; text: lang.index + 1; color: lang.index === 0 ? (page.c.mono ? page.c.bg : "#FFFFFF") : page.hue.ink
                               font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    }
                    Column {
                        x: 46; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 46 - 34 - (lang.modelData.spelling ? 30 : 0)
                        Text { width: parent.width; elide: Text.ElideRight; text: lang.modelData.hello; color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                               // (for spelling only, the language alone: the wave beside it says the rest)
                               text: lang.modelData.spelling ? String(lang.modelData.name).split(" (")[0] : lang.modelData.name }
                    }
                    // For spelling only: the wave, as under a word
                    Rectangle {
                        id: waveBadge
                        visible: !!lang.modelData.spelling
                        anchors.right: parent.right; anchors.rightMargin: 34; anchors.verticalCenter: parent.verticalCenter
                        width: 24; height: 20
                        radius: page.c.square ? 0 : 5
                        color: page.c.mono ? "#FFFFFF" : page.t.dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.12) : Paint.alpha(page.c.bad, 0.08)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: "M1 14 q2.5 -4 5 0 t5 0 t5 0 t5 0"; color: page.c.bad }
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("Spelling only")
                        HoverHandler { id: waveHover }
                        HoverTip { target: waveBadge; hovered: waveHover.hovered; text: qsTr("Spelling only") }
                    }
                    // Order and removal: a small menu
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        visible: page.langs.length > 1
                        text: "⋯"; color: page.c.muted; font.pixelSize: 18
                        MouseArea {
                            id: langMore
                            anchors.fill: parent; anchors.margins: -8
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("More for %1").arg(lang.modelData.name)
                            onClicked: {
                                if (!page.host) return
                                const p = mapToItem(page.host.menu, mouseX, mouseY)
                                const items = []
                                if (lang.index > 0) items.push({ id: "first", label: qsTr("Make it the first") })
                                items.push({ id: "remove", label: qsTr("Remove") })
                                page.menuTarget = lang.modelData.code
                                page.menuAwaiting = true
                                page.host.menu.openAt(p.x, p.y, items)
                            }
                        }
                        HoverTip { target: langMore; hovered: langMore.containsMouse; text: qsTr("More") }
                    }
                }
            }
            Rectangle {
                width: 170; height: 62
                radius: page.c.itemRadius
                color: "transparent"
                border.width: 1.5; border.color: page.c.divider
                Text { anchors.centerIn: parent; text: "+  " + qsTr("Add a language…"); color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    enabled: !Region.busy
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Add a language")
                    // What each language's pack brings, and its size (spell check: AddLanguageSheet)
                    onClicked: page.openAdd("all", "")
                }
            }
        }
        Small { width: parent.width
                text: Region.busy ? qsTr("Adding it to this computer…")
                    : TypingSettings.fontsState === "getting" ? qsTr("The fonts for Chinese, Japanese and Korean are on their way; Typing below shows how far.")
                    : page.newFirst && page.spellingOne && page.spellingOne.first
                    ? qsTr("Zirah isn’t in %1 yet: its menus stay in %2, and dates and numbers follow %1 from your next sign-in.").arg(page.spellingOne.name).arg(page.menusIn || qsTr("English"))
                    : page.newFirst ? qsTr("Zirah speaks it from your next sign-in. An app that isn’t translated yet stays whole in English.")
                    : page.spellingOne && page.spellingOne.getting
                    ? qsTr("%1 is for spelling only: Zirah’s menus stay in %2. Its list is on its way; Spelling below shows how far.").arg(page.spellingOne.name).arg(page.menusIn || qsTr("English"))
                    : page.spellingOne && page.spellingOne.here
                    ? qsTr("%1 is for spelling only: Zirah’s menus stay in %2, and %1 words are checked in every app.").arg(page.spellingOne.name).arg(page.menusIn || qsTr("English"))
                    : page.spellingOne
                    ? qsTr("%1 is for spelling only: Zirah’s menus stay in %2. Its list isn’t here yet; Spelling below says why.").arg(page.spellingOne.name).arg(page.menusIn || qsTr("English"))
                    : qsTr("An app that isn’t translated yet stays whole in English, never half in one language and half in another.") }
        PushButton { visible: page.newFirst && !Region.busy; text: qsTr("Log out now"); onClicked: Region.signOut() }
    }
    AddLanguageSheet {
        id: addLanguage
        host: page.host
        onPicked: (v) => {
            Region.setLanguages(page.codes().concat([v]))
            // Urdu, Pashto, Arabic, Hindi: their keyboard beside the others (Ctrl+Space)
            const kb = { ur: "keyboard-pk-urd-crulp", ps: "m17n_ps_phonetic-pk", ar: "keyboard-ara", hi: "m17n_hi_itrans" }[String(v).split("_")[0]]
            if (kb && TypingSettings.ready) TypingSettings.add(kb)
            // Its fonts (Chinese, Japanese, Korean: the Typing card shows how) and
            // its pack for Firefox, Office and spelling come in the background,
            // after the language's own password if it asks one
            if (Region.busy) page.afterLanguage = v; else page.languageAdded(v)
        }
    }

    // ---- Spelling (spell check everywhere): SpellingCard.qml -----------------
    SpellingCard { id: spellingCard; width: parent.width; host: page.host; onAddForSpelling: page.openAdd("spelling", "") }
    // The first language isn't the one this session started with
    // (C is plain English, and "en" is the session's "en_US": only a first
    // language Zirah would speak differently waits for the next sign-in)
    readonly property bool newFirst: {
        if (page.langs.length === 0 || Region.sessionLanguage === "") return false
        const now = Region.sessionLanguage === "C" || Region.sessionLanguage === "POSIX" ? "en" : Region.sessionLanguage
        const first = String(page.langs[0].code)
        return first !== now && first.split("_")[0] !== now && now.split("_")[0] !== first
    }

    // ---- Urdu and Pashto: their letters, digits and the Islamic date ----------
    // (src/language; the canvas board "Urdu and Pashto"). Arabic and Hindi
    // (14 Dec 2026) get the digits; Arabic the Islamic date too.
    readonly property var scriptLangs: page.langs.map((l) => String(l.code).split("_")[0]).filter((c) => ["ur", "ps", "ar", "fa", "sd", "hi"].indexOf(c) >= 0)
    readonly property string scriptFirst: scriptLangs.length ? scriptLangs[0] : ""
    readonly property string scriptFirstCode: { const l = page.langs.find((l) => String(l.code).split("_")[0] === page.scriptFirst); return l ? String(l.code) : "" }
    function prefOf(key, fallback) { const v = Appearance.prefs[key]; return v === undefined ? fallback : v }
    Card {
        id: scriptCard
        visible: page.scriptFirst !== ""
        width: parent.width
        padding: 16
        spacing: 12
        readonly property string letters: page.prefOf("region.letters", "auto")
        readonly property string shown: letters !== "auto" ? letters : page.scriptFirst === "ur" ? "nastaliq" : "naskh"
        readonly property string digits: page.prefOf("region.digits", "auto")
        // "auto": what the language's own formats use (Pashto and Egypt's
        // Arabic: their own digits; Urdu, Hindi: 123)
        readonly property string digitsShown: digits !== "auto" ? digits : page.scriptFirst === "ps" || (page.scriptFirst === "ar" && Qt.locale(page.scriptFirstCode).zeroDigit !== "0") ? "eastern" : "latin"
        readonly property string easternLabel: page.scriptFirst === "ar" ? "١٢٣" : page.scriptFirst === "hi" ? "१२३" : "۱۲۳"
        readonly property bool hands: page.scriptFirst === "ur" || page.scriptFirst === "ps"
        // A sentence in the reader's own language, written in each hand
        readonly property string sample: page.scriptFirst === "ps" ? "ژبه بدله کړئ، هر څۀ به بدل شي." : "زبان بدلیں، سب کچھ بدل جائے گا۔"
        Text { visible: scriptCard.hands; text: qsTr("Letters"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Small { visible: scriptCard.hands; width: parent.width; text: qsTr("How Urdu and Pashto are written in Zirah’s windows, from the next time an app opens. Web pages and documents keep their own.") }
        Row {
            visible: scriptCard.hands
            width: parent.width
            spacing: 10
            Repeater {
                model: [{ v: "nastaliq", name: qsTr("Nastaliq"), sub: qsTr("The flowing hand of Urdu books and newspapers"), font: "Zirah Nastaliq" },
                        { v: "naskh", name: qsTr("Naskh"), sub: qsTr("Even and upright, the usual print of Pashto; clear when small"), font: "Zirah Naskh" }]
                delegate: Tile {
                    id: hand
                    required property var modelData
                    readonly property bool on: scriptCard.shown === modelData.v
                    width: (parent.width - 10) / 2
                    height: handCol.implicitHeight + 24
                    border.width: on ? 2 : 1
                    border.color: on ? page.c.accent : (page.c.mono ? page.c.text : page.c.cardBorder)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: on
                    Column {
                        id: handCol
                        x: 12; y: 12
                        width: parent.width - 24
                        spacing: 6
                        Text { width: parent.width; text: scriptCard.sample; color: page.c.text; font.family: hand.modelData.font; font.pixelSize: Theme.fs(19); wrapMode: Text.Wrap; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText }
                        Text { text: hand.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Small { width: parent.width; text: hand.modelData.sub }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ControlPanel.setPref("region.letters", hand.modelData.v) }
                }
            }
        }
        Line { visible: scriptCard.hands }
        Item {
            width: parent.width; height: 46
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - numbersSeg.width - 16
                Text { text: qsTr("Numbers"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Small { width: parent.width; text: qsTr("In dates, times, sizes and everything Zirah counts") }
            }
            Segmented {
                id: numbersSeg
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                options: [{ value: "latin", label: "123" }, { value: "eastern", label: scriptCard.easternLabel }]
                current: scriptCard.digitsShown
                onPicked: (v) => ControlPanel.setPref("region.digits", v)
            }
        }
        Line { visible: page.scriptFirst !== "hi" }
        Item {
            visible: page.scriptFirst !== "hi"
            width: parent.width; height: 46
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 70
                Text { text: qsTr("Show the Islamic date too"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Small { width: parent.width; text: qsTr("Beside the day’s date when you click the clock: %1").arg(Say.islamicDate(new Date(), 0)) }
            }
            Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Show the Islamic date too"); checked: page.prefOf("clock.islamic", false) === true; onToggled: (on) => ControlPanel.setPref("clock.islamic", on) }
        }
    }
    // What a new language brings, once it's made: Chinese, Japanese and
    // Korean fonts, and its pack for Firefox and Office (scripts/language-addons.py)
    property string afterLanguage: ""
    function languageAdded(v) {
        if (TypingSettings.needsCjkFonts(v)) TypingSettings.getFonts()
        TypingSettings.getLanguagePack(v)
    }
    Connections {
        target: Region
        enabled: page.afterLanguage !== ""
        function onChanged() {
            if (Region.busy) return
            const added = Region.error === ""   // its locale was made (or the password was refused: then nothing more)
            const v = page.afterLanguage
            page.afterLanguage = ""
            if (added) page.languageAdded(v)
        }
    }
    // The languages' menu (the window's shared one)
    property string menuTarget: ""
    property bool menuAwaiting: false
    Connections {
        target: page.host ? page.host.menu : null
        enabled: page.menuAwaiting
        function onChosen(id) {
            page.menuAwaiting = false
            if (id === "first") page.moveFirst(page.menuTarget)
            else if (id === "remove") page.remove(page.menuTarget)
        }
        function onClosed() { Qt.callLater(() => page.menuAwaiting = false) }
    }

    // ---- Typing: the ways to type (Fcitx 5), TypingCard.qml --------------------
    TypingCard { id: typingCard; width: parent.width; host: page.host }

    // ---- Formats, shown ------------------------------------------------------
    PageHero {
        width: parent.width
        hue: "#22C55E"
        padding: 16
        Row {
            width: parent.width
            spacing: 14
            Column {
                width: 200
                spacing: 8
                Text { text: qsTr("Formats"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Small { width: parent.width; text: qsTr("Dates, times, numbers and money, written the way they are in") }
                Dropdown {
                    width: parent.width; fontSize: 13
                    text: Region.formatsName
                    enabled: !Region.busy
                    onClicked: if (page.host) page.host.picker.open(qsTr("Formats of"), Region.regionChoices(), Region.formats, (v) => Region.setFormats(v))
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Week starts on <b>%1</b>").arg(page.sm.weekStart); textFormat: Text.StyledText; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Measures in <b>%1</b>").arg(page.sm.measures); textFormat: Text.StyledText; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Small { width: parent.width; text: qsTr("The top bar changes at once; other apps when you next open them.") }
            }
            // A calendar page
            Tile {
                id: calendar
                width: 124; height: formatsGrid.height
                clip: true
                Rectangle {
                    width: parent.width; height: 28
                    radius: page.c.itemRadius
                    color: page.hue.mid
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: parent.radius; color: parent.color }
                    Text { anchors.centerIn: parent; text: page.sm.month; color: page.c.mono ? page.c.bg : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 1 }
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 34
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.sm.day; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(46); font.weight: Font.DemiBold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.sm.weekday; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: page.sm.date; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: page.sm.date
            }
            Grid {
                id: formatsGrid
                width: parent.width - 200 - 124 - 28
                columns: 2
                spacing: 10
                Repeater {
                    model: [{ k: qsTr("Time"), v: page.sm.time, sub: page.h24 ? qsTr("24-hour clock") : qsTr("12-hour clock") },
                            { k: qsTr("Short date"), v: page.sm.shortDate, sub: qsTr("As in lists and forms") },
                            { k: qsTr("Numbers"), v: page.sm.number, sub: page.sm.thousands },
                            { k: qsTr("Money"), v: page.sm.money, sub: page.sm.currency }]
                    delegate: Tile {
                        required property var modelData
                        width: (formatsGrid.width - 10) / 2; height: 72
                        Column {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 24
                            Text { text: modelData.k; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.v; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.k + ": " + modelData.v
                    }
                }
            }
        }
    }

    // ---- Date and time -------------------------------------------------------
    Card {
        width: parent.width
        padding: 14
        Row {
            width: parent.width
            spacing: 18
            WorldMapView {
                id: smallMap
                width: 300
                pins: page.clk.x >= 0 ? [{ x: page.clk.x, y: page.clk.y, on: true }] : []
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("%1 on the map; the shaded part is night now").arg(page.clk.city)
            }
            Column {
                width: parent.width - 300 - 18
                anchors.verticalCenter: parent.verticalCenter
                Item {
                    width: parent.width; height: 46
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: qsTr("Time zone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Small { text: [page.clk.city, page.clk.abbreviation, page.clk.time ? qsTr("%1 now").arg(page.clk.time) : ""].filter((x) => x).join(" · ") }
                    }
                    PushButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Change…"); enabled: !Region.busy; onClicked: page.tzOpen = true }
                }
                Line {}
                Item {
                    width: parent.width; height: 46
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: qsTr("Set the time by itself"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Small { text: page.clk.canNtp ? qsTr("From time servers on the internet") : qsTr("Not available on this computer") }
                    }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Set the time by itself"); enabled: page.clk.canNtp === true; checked: page.clk.ntp === true; onToggled: (on) => Region.setNtp(on) }
                }
                Line {}
                Item {
                    width: parent.width; height: 46
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: qsTr("24-hour clock"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Small { text: qsTr("%1 rather than %2").arg(page.sm.time24).arg(page.sm.time12) }
                    }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("24-hour clock"); checked: page.h24; onToggled: (on) => ControlPanel.setPref("clock.hours", on ? "24" : "12") }
                }
                Line {}
                Item {
                    width: parent.width; height: 46
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 70
                        Text { text: qsTr("Week number"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Small { width: parent.width; text: qsTr("“W%1” beside the date in the top bar. Weeks start on Monday; the calendar always shows them.").arg(page.isoWeek(new Date())) }
                    }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Week number in the top bar"); checked: page.weekOn; onToggled: (on) => ControlPanel.setPref("clock.week", on) }
                }
            }
        }
    }

    // ---- The time zone picker ----------------------------------------------
    Item {
        id: tzDialog
        parent: page.host ? page.host.contentItem : page
        anchors.fill: parent
        z: 120
        visible: page.tzOpen
        property string query: ""
        property var found: []
        property string chosen: ""
        onVisibleChanged: if (visible) { query = ""; found = []; chosen = ""; search.text = ""; search.forceActiveFocus() }
        onQueryChanged: { found = Region.findZones(query); chosen = found.length ? found[0].zone : "" }
        readonly property var picked: found.find((z) => z.zone === chosen) || null
        Connections {
            target: Region
            function onZoneDone(ok, why) { if (ok) page.tzOpen = false }
        }
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
        Glass {
            kind: "menu"
            anchors.centerIn: parent
            width: 560
            height: tzCol.implicitHeight + 40
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Time zone")
            Keys.onEscapePressed: page.tzOpen = false
            Column {
                id: tzCol
                x: 22; y: 20
                width: parent.width - 44
                spacing: 12
                Text { text: qsTr("Time zone"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Rectangle {
                    width: parent.width; height: 34
                    radius: page.c.fieldRadius
                    color: page.t.fieldBg
                    border.width: search.activeFocus ? 2 : 1
                    border.color: search.activeFocus ? (page.c.mono ? page.t.text : page.t.accent) : page.t.fieldBorder
                    TextInput {
                        id: search
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: page.t.fieldText; font.family: page.t.font; font.pixelSize: Theme.fs(13)
                        selectionColor: page.t.accent; selectedTextColor: page.t.onAccent
                        onTextChanged: tzDialog.query = text
                        Keys.onReturnPressed: if (tzDialog.chosen) Region.setTimeZone(tzDialog.chosen)
                        Keys.onDownPressed: { const i = tzDialog.found.findIndex((z) => z.zone === tzDialog.chosen); if (i + 1 < tzDialog.found.length) tzDialog.chosen = tzDialog.found[i + 1].zone }
                        Keys.onUpPressed: { const i = tzDialog.found.findIndex((z) => z.zone === tzDialog.chosen); if (i > 0) tzDialog.chosen = tzDialog.found[i - 1].zone }
                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("A city or a country")
                    }
                    Text { visible: search.text === ""; x: 12; width: parent.width - 24; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Type a city or a country"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
                }
                WorldMapView {
                    width: parent.width
                    onDark: page.t.dark === true && !page.c.mono
                    pins: tzDialog.found.map((z) => ({ x: z.x, y: z.y, on: z.zone === tzDialog.chosen }))
                    Rectangle {
                        visible: tzDialog.picked !== null
                        x: tzDialog.picked ? Math.min(parent.width - width - 6, tzDialog.picked.x * parent.k + 12) : 0
                        y: tzDialog.picked ? Math.max(4, tzDialog.picked.y * parent.k - height / 2) : 0
                        width: pickedText.implicitWidth + 16; height: 22; radius: page.c.square ? 0 : 11
                        color: page.c.mono ? page.c.text : page.t.dark ? "#FFFFFF" : page.c.accent
                        Text { id: pickedText; anchors.centerIn: parent; text: tzDialog.picked ? tzDialog.picked.city + " · " + tzDialog.picked.time : ""
                               color: page.c.mono ? page.c.bg : page.t.dark ? "#0F172A" : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                }
                Column {
                    width: parent.width
                    spacing: 1
                    Text {
                        visible: tzDialog.query !== "" && tzDialog.found.length === 0
                        text: qsTr("No place called that. Try the nearest big city.")
                        color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Repeater {
                        model: tzDialog.found
                        delegate: Rectangle {
                            id: zoneRow
                            required property var modelData
                            readonly property bool on: modelData.zone === tzDialog.chosen
                            width: parent.width; height: 38
                            radius: page.c.itemRadius
                            color: on ? (page.c.mono ? page.t.text : Paint.alpha(page.t.accent, page.t.dark ? 0.28 : 0.12)) : "transparent"
                            readonly property color ink: on && page.c.mono ? page.c.bg : page.t.text
                            Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: zoneRow.modelData.day ? "☀" : "☾"; color: zoneRow.ink; opacity: 0.75; font.pixelSize: 14 }
                            Column {
                                x: 34; anchors.verticalCenter: parent.verticalCenter
                                Text { text: zoneRow.modelData.city; color: zoneRow.ink; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: zoneRow.on ? Font.DemiBold : Font.Medium }
                                Text {
                                    text: [zoneRow.modelData.country, zoneRow.modelData.abbreviation, zoneRow.modelData.tomorrow ? qsTr("tomorrow") : zoneRow.modelData.yesterday ? qsTr("yesterday") : ""].filter((x) => x).join(" · ")
                                    color: zoneRow.ink; opacity: 0.75; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: zoneRow.modelData.time; color: zoneRow.ink; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12.5) }
                            MouseArea { anchors.fill: parent; onClicked: tzDialog.chosen = zoneRow.modelData.zone; onDoubleClicked: Region.setTimeZone(zoneRow.modelData.zone) }
                            Accessible.role: Accessible.ListItem
                            Accessible.name: zoneRow.modelData.city + ", " + zoneRow.modelData.country + ", " + zoneRow.modelData.time
                            Accessible.selected: on
                        }
                    }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Changing it for the whole computer asks for an administrator’s password."); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); onClicked: page.tzOpen = false }
                    FButton {
                        primary: true
                        enabled: tzDialog.chosen !== "" && !Region.busy
                        text: tzDialog.picked ? qsTr("Use %1").arg(tzDialog.picked.city) : qsTr("Use it")
                        onClicked: Region.setTimeZone(tzDialog.chosen)
                    }
                }
            }
        }
    }
}
