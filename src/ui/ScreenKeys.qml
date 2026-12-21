import QtQuick
import Zirah.Ui

// The keys of a screen keyboard in any layout (0.9.6, the board
// "ScreenKeyboard"): the shell's (src/shell/OnScreenKeyboard.qml) and the
// lock screen's. Each key is a place on the keyboard (TLDE, AD01…, as xkb
// names them) whose letters come from the layout (KeyFaces): the big one is
// what it types now, the small one in its corner what it types with Shift
// (on the right for Arabic letters). The keys keep their places in a
// right-to-left layout, as on a real keyboard. A dead key (de, fr) waits for
// the next letter and joins its accent to it.
//
// typed(text, place) for a key that types; special(name) for BackSpace, Tab,
// Return, Left, Up, Down, Right, space; the owner sends them on.
Item {
    id: keys
    property var faces: ({})            // KeyFaces.faces(…).keys
    property bool rtl: false
    property bool showMods: true        // Ctrl, Super, Alt (not on the lock screen)
    property string spaceLabel: ""
    property int keyH: 41
    property int gap: 6
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    // Arabic script in the face the image has for it, the rest in the theme's
    readonly property string arabicFont: "Noto Naskh Arabic"

    property int shift: 0               // 0 off, 1 the next key, 2 stays
    property bool caps: false
    property var held: ({ ctrl: false, alt: false, super: false })
    property int dead: 0                // a dead key's keysym, waiting for its letter
    readonly property bool upper: (shift > 0) !== caps
    signal typed(string text, string place)
    signal special(string name)

    function clearMods() { if (shift === 1) shift = 0; held = { ctrl: false, alt: false, super: false } }
    function mods() {
        const m = []
        if (held.ctrl) m.push("ctrl")
        if (held.alt) m.push("alt")
        if (held.super) m.push("super")
        return m
    }
    // The face a key shows now and the one in its corner
    function cased(text) { return text.length === 1 && text.toLowerCase() !== text.toUpperCase() }
    function bigOf(f) {
        if (!f) return ""
        // Caps Lock works on letters that have capitals; Shift on everything
        if (cased(f.base) && f.shift === f.base.toUpperCase()) return upper ? f.shift : f.base
        return shift > 0 ? f.shift : f.base
    }
    function smallOf(f) {
        if (!f) return ""
        const big = bigOf(f), other = big === f.base ? f.shift : f.base
        if (!other || other === big || other.toUpperCase() === big.toUpperCase()) return ""
        return other
    }
    function hit(place) {
        const f = faces[place]
        if (!f) return
        const shifted = bigOf(f) === f.shift && f.shift !== f.base
        const sym = shifted ? f.shiftSym : f.baseSym
        const isDead = shifted ? f.shiftDead : f.baseDead
        if (isDead && mods().length === 0) {
            // A second accent types the first one
            if (dead) typed(KeyFaces.compose(dead, ""), place)
            dead = sym
            clearMods()
            return
        }
        let text = bigOf(f)
        if (dead) { text = KeyFaces.compose(dead, text); dead = 0 }
        typed(text, place)
        clearMods()
    }
    // What a key shows of what it types: a mark that sits on a letter
    // (Arabic's fatha, an accent) on a dotted circle; the invisible joiners
    // and direction marks by their short names; a private-use sign no font
    // draws (Pashto's Shift+4) not at all. What's typed stays the same.
    readonly property var unseen: ({ "\u200C": "ZWNJ", "\u200D": "ZWJ", "\u200E": "LRM", "\u200F": "RLM" })
    function drawn(text) {
        if (unseen[text] !== undefined) return unseen[text]
        if (/^[\uE000-\uF8FF]$/.test(text)) return ""
        return /^[\u0300-\u036F\u0610-\u061A\u064B-\u065F\u0670\u06D6-\u06ED]$/.test(text) ? "\u25CC" + text : text
    }
    function press(name) {
        if (name === "space" && dead) { typed(KeyFaces.compose(dead, " "), ""); dead = 0; clearMods(); return }
        special(name)
        clearMods()
    }

    // Each row: a place (a string) or [label, name, width in keys, kind]
    readonly property var rows: [
        ["TLDE", "AE01", "AE02", "AE03", "AE04", "AE05", "AE06", "AE07", "AE08", "AE09", "AE10", "AE11", "AE12", ["⌫", "BackSpace", 1.9, "key"]],
        [["Tab", "Tab", 1.4, "key"], "AD01", "AD02", "AD03", "AD04", "AD05", "AD06", "AD07", "AD08", "AD09", "AD10", "AD11", "AD12", ["BKSL", "", 1.5, "place"]],
        [["Caps", "", 1.75, "caps"], "AC01", "AC02", "AC03", "AC04", "AC05", "AC06", "AC07", "AC08", "AC09", "AC10", "AC11", ["↵ Enter", "Return", 2.15, "key"]],
        [["⇧ Shift", "", 2.3, "shift"], "AB01", "AB02", "AB03", "AB04", "AB05", "AB06", "AB07", "AB08", "AB09", "AB10", ["⇧ Shift", "", 2.6, "shift"]],
        showMods
            ? [["Ctrl", "", 1.4, "ctrl"], ["Super", "", 1.4, "super"], ["Alt", "", 1.4, "alt"], ["", "space", 6.6, "space"],
               ["Alt", "", 1.4, "alt"], ["←", "Left", 1.1, "key"], ["↑↓", "Up", 1.1, "updown"], ["→", "Right", 1.1, "key"]]
            : [["", "space", 11.4, "space"], ["←", "Left", 1.1, "key"], ["→", "Right", 1.1, "key"]]
    ]
    function units(k) { return typeof k === "string" ? 1 : k[2] }
    function rowUnits(row) { let u = 0; for (const k of row) u += units(k); return u }

    implicitHeight: 5 * keyH + 4 * gap

    Column {
        width: parent.width
        spacing: keys.gap
        Repeater {
            model: keys.rows
            delegate: Row {
                id: keyRow
                required property var modelData
                readonly property real unit: (width - (modelData.length - 1) * keys.gap) / keys.rowUnits(modelData)
                width: parent.width
                spacing: keys.gap
                // (Q's key on the left in every language, as on the keyboard itself)
                LayoutMirroring.enabled: false
                LayoutMirroring.childrenInherit: true
                Repeater {
                    model: keyRow.modelData
                    delegate: Rectangle {
                        id: key
                        required property var modelData
                        readonly property bool isPlace: typeof modelData === "string" || modelData[3] === "place"
                        readonly property string place: typeof modelData === "string" ? modelData : modelData[3] === "place" ? modelData[0] : ""
                        readonly property var face: isPlace ? keys.faces[place] : null
                        readonly property string kind: isPlace ? "char" : modelData[3]
                        readonly property bool modKey: kind === "shift" || kind === "caps" || kind === "ctrl" || kind === "alt" || kind === "super"
                        readonly property bool waiting: isPlace && keys.dead !== 0 && !!face && (face.baseSym === keys.dead || face.shiftSym === keys.dead)
                        readonly property bool on: kind === "shift" ? keys.shift > 0 : kind === "caps" ? keys.caps
                                                 : kind === "ctrl" ? keys.held.ctrl : kind === "alt" ? keys.held.alt
                                                 : kind === "super" ? keys.held.super : waiting
                        readonly property bool plain: kind === "char"
                        readonly property string big: isPlace ? keys.bigOf(face) : kind === "space" ? keys.spaceLabel : modelData[0]
                        readonly property string small: isPlace ? keys.smallOf(face) : ""
                        readonly property bool arabic: isPlace && /[\u0600-\u06FF\u0750-\u077F\uFB50-\uFDFF\uFE70-\uFEFF]/.test(big + small)
                        width: keyRow.unit * keys.units(modelData)
                        height: keys.keyH
                        radius: keys.square ? 0 : 6
                        color: on ? (keys.mono ? keys.t.text : keys.t.accent)
                             : keyArea.pressed ? keys.t.press
                             : plain || kind === "space" ? (keys.t.dark ? Qt.rgba(1, 1, 1, 0.14) : keys.t.sBg)
                             : (keys.t.dark ? Qt.rgba(1, 1, 1, 0.07) : keys.t.segBg)
                        border.width: keys.square || keys.mono ? 1 : 0
                        border.color: keys.mono ? keys.t.text : keys.t.popBorder
                        // A soft edge under each key on the glassy looks
                        Rectangle {
                            visible: !keys.square && !key.on
                            anchors.bottom: parent.bottom; width: parent.width; height: 2; radius: parent.radius
                            color: Qt.rgba(0, 0, 0, keys.t.dark ? 0.35 : 0.1); z: -1; anchors.bottomMargin: -1
                        }
                        Text {
                            anchors.centerIn: parent
                            text: keys.drawn(key.big)
                            color: key.on ? keys.t.onAccent : key.plain ? keys.t.text : keys.t.muted
                            font.family: key.arabic ? keys.arabicFont : keys.t.font
                            // (ZWNJ and the like: a name, smaller)
                            font.pixelSize: key.plain && text.length <= 2 ? Theme.fs((keys.keyH > 40 ? 17 : 15) + (key.arabic ? 3 : 0)) : Theme.fs(12)
                            font.weight: key.plain ? Font.Normal : Font.DemiBold
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, key.width - 8)
                            horizontalAlignment: Text.AlignHCenter
                        }
                        // What Shift types, in the corner
                        Text {
                            visible: key.small !== ""
                            x: key.arabic ? key.width - width - 5 : 5
                            y: 2
                            text: keys.drawn(key.small)
                            color: key.on ? keys.t.onAccent : keys.t.muted
                            opacity: 0.75
                            font.family: key.arabic ? keys.arabicFont : keys.t.font
                            font.pixelSize: Theme.fs(text.length > 2 ? 8 : key.arabic ? 12 : 10.5)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: kind === "space" ? qsTr("Space") : key.big
                        MouseArea {
                            id: keyArea
                            anchors.fill: parent
                            // Held down: the key repeats (letters, Backspace, arrows)
                            property bool repeated: false
                            Timer { id: rep; interval: 450; repeat: true
                                    onTriggered: { interval = 70; keyArea.repeated = true; keyArea.fire() } }
                            function fire() {
                                if (key.kind === "char") keys.hit(key.place)
                                else if (key.kind === "space") keys.press("space")
                                else if (key.kind === "key") keys.press(key.modelData[1])
                                else if (key.kind === "updown") keys.press(keys.shift > 0 ? "Up" : "Down")
                            }
                            onPressed: {
                                repeated = false
                                if (key.modKey) return
                                rep.interval = 450
                                rep.start()
                            }
                            onReleased: {
                                rep.stop()
                                if (key.kind === "shift") keys.shift = keys.shift === 0 ? 1 : keys.shift === 1 ? 2 : 0
                                else if (key.kind === "caps") keys.caps = !keys.caps
                                else if (key.kind === "ctrl" || key.kind === "alt" || key.kind === "super") {
                                    const h = Object.assign({}, keys.held); h[key.kind] = !h[key.kind]; keys.held = h
                                } else if (!repeated) fire()
                            }
                            onCanceled: rep.stop()
                        }
                    }
                }
            }
        }
    }
}
