import QtQuick
import Zirah.Ui

// Spell check for a writing field (the canvas board "SpellCheck"): put it
// inside the TextEdit or TextInput.
//
//   TextEdit { SpellCheck { field: "mail/body"; place: qsTr("Mail’s message text"); app: "Mail" } }
//
// Words the person's languages don't know get a wavy line once they're
// written. A right-click on one (or Shift+F10, or the Menu key) opens the
// field's menu with the suggestions first, then add, ignore, "Don't check
// spelling here", Cut, Copy, Paste and the spelling languages. F7 goes from
// one marked word to the next with a card (Change, Change all, Add to my
// words, Skip).
//
// An app with a menu of its own sets ownMenu: false and puts entriesAt(pos)
// and languagesEntry() in it, then hands what's chosen to choose(id).
//
// The menu also has "Start voice typing" and "Read aloud" (0.9.8, the canvas
// "Voice typing & read aloud"): read aloud reads the selection, or the text
// from the cursor, tinting the sentence and marking the word being said and
// keeping it in sight (speechlink.h). Apps with their own menu put
// speechEntries() in it.
//
// Words in letters none of the person's lists is for (Russian beside English
// and German) are never marked; a right-click on one, and F7 with nothing
// marked, offer the spelling-only pack that fits their letters (0.9.7, the
// canvas board "SpellingPacks"), through Control Panel's Add a language.
SpellWatcher {
    id: spell
    anchors.fill: parent
    clip: true
    color: Theme.c.bad
    property bool ownMenu: true
    // "Ignore it here"; Mail says "Ignore it in this message"
    property string ignoreLabel: qsTr("Ignore it here")
    menuKeys: ownMenu
    readonly property Item edit: target

    property var menu: null
    property var card: null
    // The menu is open: a field that finishes when it loses the keyboard waits (Paint, Whiteboard)
    readonly property bool menuOpen: menu !== null && menu.visible
    property var menuMark: ({})
    property var menuWords: []

    Component.onDestruction: {
        if (menu) menu.destroy()
        if (card) card.destroy()
    }

    // ---- the menu ----
    MouseArea {
        anchors.fill: parent
        enabled: spell.ownMenu && !!spell.edit
        acceptedButtons: Qt.RightButton
        onPressed: (m) => spell.openMenu(m.x, m.y, false)
    }
    // (an app with its own menu that sets menuKeys opens it in its own onMenuWanted)
    onMenuWanted: (x, y, fromKeyboard) => { if (ownMenu) openMenu(x, y, fromKeyboard) }

    readonly property string checkIcon: "M5 12.5l4.5 4.5L19 7"
    readonly property string bookIcon: "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h11 M12 7v5 M9.5 9.5h5"
    readonly property string eyeIcon: "M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6S2 12 2 12z M4 4l16 16"
    readonly property string penIcon: "M4 20l4-1 11-11-3-3L5 16z M14 6l3 3"
    readonly property string listIcon: "M4 6h10 M4 11h10 M4 16h6 M17 13v8 M13 17h8"
    readonly property string globeIcon: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M3 12h18 M12 3c2.5 2.6 3.7 5.6 3.7 9s-1.2 6.4-3.7 9 M12 3c-2.5 2.6-3.7 5.6-3.7 9s1.2 6.4 3.7 9"

    // The spelling-only languages (and one of the person's own whose list is on its way), by name
    function languageName(code) {
        const names = { ru: qsTr("Russian"), uk: qsTr("Ukrainian"), el: qsTr("Greek"), he: qsTr("Hebrew"),
                        eu: qsTr("Basque"), gl: qsTr("Galician"), sw: qsTr("Swahili") }
        if (names[code]) return names[code]
        const own = ownLanguage(code)
        return own ? own.name : code
    }
    // "Cyrillic", "Greek", "Hebrew": the letters such words are in; with
    // Russian checked, Ukrainian words (і, ї, є, ґ) aren't: "Ukrainian", as
    // "Cyrillic not checked" would be wrong (and the other way round)
    function lettersOf(code) {
        if (code === "ru" || code === "uk") {
            if (ownLanguage(code === "ru" ? "uk" : "ru")) return code === "uk" ? qsTr("Ukrainian", "letters") : qsTr("Russian", "letters")
            return qsTr("Cyrillic", "letters")
        }
        return code === "el" ? qsTr("Greek", "letters") : code === "he" ? qsTr("Hebrew", "letters") : ""
    }
    // One of the person's languages ("uk" for uk_UA), or null
    function ownLanguage(code) {
        for (const l of languages) if (l.code === code || l.code.split("_")[0] === code) return l
        return null
    }
    /** Notes' status line: "Cyrillic not checked", or "" */
    readonly property string uncheckedNote: unchecked.count > 0 && lettersOf(unchecked.lang) !== ""
        ? qsTr("%1 not checked", "Cyrillic, Greek or Hebrew letters").arg(lettersOf(unchecked.lang)) : ""
    // The entry for a word no list judges: the pack that fits its letters
    function uncheckedEntry(u) {
        const own = ownLanguage(u.lang)
        const letters = lettersOf(u.lang)
        if (own) return { id: "spell:region", label: qsTr("Get the %1 spelling list…").arg(languageName(u.lang)), icon: listIcon, strong: true,
                          detail: letters !== "" ? qsTr("%1 words here aren’t checked until it comes").arg(letters) : "" }
        return { id: "spell:addlang:" + u.lang, label: qsTr("Check %1 spelling too…").arg(languageName(u.lang)), icon: listIcon, strong: true,
                 detail: letters !== "" ? qsTr("%1 words here aren’t checked yet").arg(letters) : "" }
    }

    /** The spelling entries for a place in the text: the suggestions and what
     *  to do with the word, or none when it isn't marked */
    function entriesAt(pos) {
        menuMark = markAt(pos)
        if (!menuMark.word) {
            const u = uncheckedAt(pos)
            return u.word ? [uncheckedEntry(u)] : []
        }
        menuWords = suggestions(menuMark.word)
        const list = menuWords.length > 0
            ? menuWords.map((w, i) => ({ id: "spell:s:" + i, label: w, bold: i === 0 }))
            : [{ id: "spell:none", label: qsTr("No suggestions"), enabled: false }]
        list.push({ separator: true })
        list.push({ id: "spell:add", label: qsTr("Add “%1” to my words").arg(menuMark.word), icon: bookIcon })
        list.push({ id: "spell:ignore", label: ignoreLabel, icon: eyeIcon })
        list.push({ id: "spell:off", label: qsTr("Don’t check spelling here"), icon: penIcon,
                    detail: place !== "" ? qsTr("%1, until you turn it back on").arg(place) : "" })
        return list
    }
    /** "Spelling languages", for the bottom of a menu */
    function languagesEntry() {
        const list = [{ heading: qsTr("Check words in") }]
        for (const l of languages) {
            if (l.state === "unneeded") continue
            const usable = l.state === "ready" || l.state === "apps"
            list.push({ id: "spell:region", label: l.name, icon: usable ? checkIcon : "", enabled: usable,
                        detail: l.state === "none" ? qsTr("No free word list yet")
                              : l.state === "pack" ? qsTr("Comes with its language pack") : "" })
        }
        list.push({ separator: true })
        list.push({ id: "spell:addlang", label: qsTr("Add a language for spelling…") })
        list.push({ id: "spell:region", label: qsTr("Language & Region…") })
        return { id: "spell:languages", label: qsTr("Spelling languages"), icon: globeIcon, submenu: list }
    }
    /** "Start voice typing" and "Read aloud", for the menu (not in password boxes) */
    readonly property bool secret: !!edit && edit.echoMode !== undefined && edit.echoMode !== TextInput.Normal
    function speechEntries() {
        if (!edit || secret) return []
        return [
            { id: "speech:type", label: qsTr("Start voice typing"), icon: micIcon, enabled: !edit.readOnly },
            { id: "speech:read", label: speech.reading ? qsTr("Stop reading aloud") : qsTr("Read aloud"), icon: speakIcon,
              enabled: speech.reading || edit.length > 0 }
        ]
    }
    readonly property string micIcon: "M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5.5 11a6.5 6.5 0 0 0 13 0 M12 17.5V21"
    readonly property string speakIcon: "M4 9.5h3.5L12 6v12l-4.5-3.5H4z M15.5 9a4 4 0 0 1 0 6 M18 6.5a7.5 7.5 0 0 1 0 11"
    // ---- read aloud: what's read, where it got to ----
    property int readFrom: 0          // where the text read starts in the field
    property var readRects: []
    property rect wordRect: Qt.rect(0, 0, 0, 0)
    property string wordText: ""
    function readAloud() {
        if (speech.reading) { speech.stop(); return }
        const hasSel = edit.selectionStart !== edit.selectionEnd
        // The selection, or everything from the sentence at the cursor
        readFrom = hasSel ? edit.selectionStart : 0
        const text = hasSel ? edit.getText(edit.selectionStart, edit.selectionEnd) : edit.getText(0, edit.length)
        if (!speech.read(text, hasSel ? 0 : edit.cursorPosition)) { if (hasSel) speech.readSelection(); return }
        // The selection would hide the sentence's tint: the cursor goes to where it started
        if (hasSel) edit.cursorPosition = readFrom
    }
    function keepInSight(r) {
        // The field's Flickable, if it scrolls in one
        let f = edit.parent
        while (f && !(f.contentY !== undefined && f.flickableDirection !== undefined)) f = f.parent
        if (!f || !f.contentItem) return
        const p = edit.mapToItem(f.contentItem, r.x, r.y)
        const maxY = Math.max(0, f.contentHeight - f.height)
        if (p.y < f.contentY + 8) f.contentY = Math.max(0, p.y - f.height / 4)
        else if (p.y + r.height > f.contentY + f.height - 8) f.contentY = Math.min(maxY, p.y - f.height / 4)
    }
    SpeechLink {
        id: speech
        onReached: (start, end, wordStart, wordEnd) => {
            if (!spell.edit) return
            const a = spell.readFrom + start, b = spell.readFrom + end
            spell.readRects = spell.rectsOf(a, b)
            if (wordStart >= 0) {
                spell.wordRect = spell.rectOf(spell.readFrom + wordStart, spell.readFrom + wordEnd)
                spell.wordText = spell.edit.getText(spell.readFrom + wordStart, spell.readFrom + wordEnd)
            } else {
                spell.wordText = ""
            }
            if (spell.readRects.length > 0 && (wordStart < 0 || !spell.markWords)) spell.keepInSight(spell.readRects[0])
            else if (wordStart >= 0) spell.keepInSight(spell.wordRect)
        }
        onEnded: { spell.readRects = []; spell.wordText = "" }
        // Super+R: only the text box with the keyboard answers
        onWanted: if (spell.edit && spell.edit.activeFocus && !speech.reading) spell.readAloud()
    }
    // Control Panel › Voice typing & reading: "Mark each word as it's said"
    property bool markWords: true
    // Under the text: the sentence's tint and the word's mark (drawn as on the canvas)
    Item {
        parent: spell.edit
        z: -1
        visible: speech.reading
        Repeater {
            model: spell.readRects
            Rectangle {
                required property var modelData
                x: modelData.x - 3; y: modelData.y
                width: modelData.width + 6; height: modelData.height
                radius: Theme.t.style === "unix" || Theme.t.style === "gray" ? 0 : 3
                color: Theme.t.style === "mono" ? "transparent" : Theme.t.dark === true ? Qt.rgba(0.49, 0.23, 0.93, 0.35) : "#EDE9FE"
                border.width: Theme.t.style === "mono" ? 1 : 0
                border.color: Theme.c.text
            }
        }
        Rectangle {
            visible: spell.markWords && spell.wordText !== ""
            x: spell.wordRect.x - 3; y: spell.wordRect.y
            width: spell.wordRect.width + 6; height: spell.wordRect.height
            radius: Theme.t.style === "unix" || Theme.t.style === "gray" ? 0 : 3
            color: Theme.t.style === "mono" ? Theme.c.text : "#7C3AED"
        }
    }
    // ... and the word itself in white over its mark
    Text {
        parent: spell.edit
        z: 1
        visible: speech.reading && spell.markWords && spell.wordText !== ""
        x: spell.wordRect.x; y: spell.wordRect.y
        height: spell.wordRect.height
        verticalAlignment: Text.AlignVCenter
        text: spell.wordText
        font: spell.edit ? spell.edit.font : Qt.font({})
        color: Theme.t.style === "mono" ? Theme.c.bg : "#FFFFFF"
    }

    /** What a spelling entry does; false for the app's own entries */
    function choose(id) {
        if (id === "speech:type") { speech.startVoiceTyping(); return true }
        if (id === "speech:read") { readAloud(); return true }
        if (!id.startsWith("spell:")) return false
        const m = menuMark
        if (id.startsWith("spell:s:")) {
            const w = menuWords[parseInt(id.substring(8))]
            if (w !== undefined && m.word) replace(m.start, m.end, w)
        } else if (id === "spell:add") {
            if (m.word) addWord(m.word)
        } else if (id === "spell:ignore") {
            if (m.word) ignore(m.word)
        } else if (id === "spell:off") {
            turnOff()
        } else if (id === "spell:region") {
            openSettings()
        } else if (id === "spell:addlang" || id.startsWith("spell:addlang:")) {
            addLanguage(id.length > 14 ? id.substring(14) : "")
        } else if (id === "spell:next") {
            if (edit) edit.forceActiveFocus()
            nextWanted()
        }
        return true
    }
    function openMenu(x, y, fromKeyboard) {
        if (!edit || !Window.contentItem) return
        const pos = fromKeyboard ? edit.cursorPosition : edit.positionAt(x, y)
        // A right-click outside the selection puts the cursor there, as everywhere
        const inSelection = edit.selectionStart !== edit.selectionEnd && pos >= edit.selectionStart && pos <= edit.selectionEnd
        if (!fromKeyboard && !inSelection) edit.cursorPosition = pos
        edit.forceActiveFocus()
        const hasSel = edit.selectionStart !== edit.selectionEnd
        const writable = !edit.readOnly
        let list = entriesAt(pos)
        if (list.length > 0) list.push({ separator: true })
        list = list.concat([
            { id: "cut", label: qsTr("Cut"), shortcut: "Ctrl+X", enabled: hasSel && writable },
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C", enabled: hasSel },
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+V", enabled: writable && edit.canPaste },
            { separator: true }
        ])
        const speaking = speechEntries()
        if (speaking.length > 0) list = list.concat(speaking, [{ separator: true }])
        list.push(languagesEntry())
        if (!menu) menu = menuMaker.createObject(Window.contentItem)
        const p = spell.mapToItem(null, x, y)
        menu.openAt(p.x, p.y + (fromKeyboard ? 4 : 0), list, fromKeyboard)
    }
    Component {
        id: menuMaker
        ContextMenu {
            menuWidth: 280
            submenuWidth: 260   // ("Add a language for spelling…" on one line)
            onChosen: (id) => {
                if (spell.choose(id) || !spell.edit) return
                if (id === "cut") spell.edit.cut()
                else if (id === "copy") spell.edit.copy()
                else if (id === "paste") spell.edit.paste()
            }
            onClosed: if (spell.edit) spell.edit.forceActiveFocus()
        }
    }

    // ---- F7: one marked word after another ----
    property var cardMark: ({})
    property bool moving: false      // (our own selecting: the card stays)
    onNextWanted: {
        if (card && card.visible && cardMark.word) skip()
        else showNext(edit.selectionStart !== edit.selectionEnd ? edit.selectionStart : edit.cursorPosition)
    }
    function showNext(from) {
        const m = next(from)
        moving = true
        if (m.word) edit.select(m.start, m.end)
        moving = false
        cardMark = m
        if (!card) card = cardMaker.createObject(Window.contentItem)
        card.mark = m
        card.words = m.word ? suggestions(m.word) : []
        card.checkedIn = m.word ? checkedIn(m.word) : []
        card.chosen = 0
        // Nothing marked, but words no list judges: the pack that fits them
        const u = unchecked
        const own = !m.word && u.count > 0 ? ownLanguage(u.lang) : null
        card.hint = !m.word && u.count > 0 && lettersOf(u.lang) !== ""
            ? { count: u.of, lang: u.lang, name: languageName(u.lang), letters: lettersOf(u.lang), own: !!own,
                checked: languages.filter((l) => l.state === "ready" || l.state === "apps").map((l) => l.name) } : ({})
        placeCard()
        card.visible = true
        cardOpen = true
    }
    function placeCard() {
        if (!card) return
        const r = cardMark.word ? rectOf(cardMark.start, cardMark.end) : rectOf(edit.cursorPosition, edit.cursorPosition)
        const top = spell.mapToItem(card.parent, r.x, r.y)
        const below = spell.mapToItem(card.parent, r.x, r.y + r.height + 6)
        const room = card.parent.height - card.height - 8
        card.x = Math.max(8, Math.min(below.x, card.parent.width - card.width - 8))
        card.y = below.y <= room ? below.y : Math.max(8, top.y - card.height - 6)
    }
    function closeCard() {
        if (card) card.visible = false
        cardOpen = false
        cardMark = ({})
    }
    function skip() { showNext(cardMark.end + 1) }
    function changeTo(word, all) {
        const m = cardMark
        if (!m.word || word === "") return
        moving = true
        if (all) replaceAll(m.word, word)
        else replace(m.start, m.end, word)
        moving = false
        if (count === 0) closeCard()
        else showNext(m.start + word.length)
    }
    onCardKey: (key) => {
        if (!card) return
        if (key === Qt.Key_Escape || key === 0) closeCard()
        else if (key === Qt.Key_F7) skip()
        else if (key === Qt.Key_Up) card.chosen = Math.max(0, card.chosen - 1)
        else if (key === Qt.Key_Down) card.chosen = Math.min(card.words.length - 1, card.chosen + 1)
        else if (key === Qt.Key_Return || key === Qt.Key_Enter) changeTo(card.words[card.chosen] || "", false)
    }
    Connections {
        target: spell.edit
        enabled: spell.cardOpen
        // The person moved on (a click elsewhere, another field): the card goes
        function onSelectionStartChanged() { if (!spell.moving && spell.edit.selectionStart !== spell.cardMark.start) spell.closeCard() }
        function onActiveFocusChanged() { if (!spell.edit.activeFocus && !(spell.menu && spell.menu.visible)) spell.closeCard() }
    }
    onStateChanged: if (!checking) closeCard()
    Component {
        id: cardMaker
        SpellCard {
            onChange: (word) => spell.changeTo(word, false)
            onChangeAll: (word) => spell.changeTo(word, true)
            onAdd: { const m = spell.cardMark; spell.addWord(m.word); spell.showNext(m.start) }
            onSkipped: spell.skip()
            onClose: spell.closeCard()
            onAddLanguage: (lang) => { spell.closeCard(); if (lang === "own") spell.openSettings(); else spell.addLanguage(lang) }
        }
    }
}
