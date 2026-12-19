import QtQuick
import QtQuick.Window
import Ferrix.Ui
import Ferrix.Shell

// The on-screen keyboard (canvas board AccessibilityMore, step "On-screen
// keyboard"; typing.h): drawn by Ferrix in the desktop's look, at the bottom
// of the main screen. In a text box its keys go through Fcitx (Ferrix's
// add-on), so every way of typing works from it as from a real keyboard,
// with Fcitx's candidates on its own strip; elsewhere they go through the
// shell's virtual keyboard. It never takes the keyboard's focus, so the app
// keeps its text box while you tap.
//
// When it comes up (Accessibility › On-screen keyboard, prefs a11y.osk,
// a11y.oskWhen): on a computer with a touch screen when a text box gets the
// focus, or ("always") whenever one does; and at any time from the top bar's
// typing menu. Shift tapped once is for one key, twice stays on; Ctrl, Alt
// and Super hold for the next key.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property bool shown: Typing.keyboardShown
    readonly property string size: Shell.prefs["a11y.oskSize"] || "M"
    readonly property int keyH: size === "S" ? 34 : size === "L" ? 50 : 41
    readonly property int gap: 6
    readonly property int pad: 10
    readonly property int stripH: 40
    width: Math.min(Screen.width - 24, size === "S" ? 860 : size === "L" ? 1180 : 1000) + 24
    height: pad * 2 + stripH + 5 * keyH + 5 * gap + 8 + 12

    // Automatic showing (the typing menu's switch is "manual" and stays)
    property bool manual: false
    readonly property bool autoOn: Shell.prefs["a11y.osk"] === true
                                   && (Shell.prefs["a11y.oskWhen"] === "always" || Typing.touchScreen)
    Connections {
        target: Typing
        function onFocusChanged() { follow.restart() }
        function onKeyboardChanged() { if (!Typing.keyboardShown) { win.manual = false; win.clearMods() } }
    }
    Timer {
        id: follow
        interval: 250
        onTriggered: {
            if (!win.autoOn || win.manual) return
            Typing.keyboardShown = Typing.textFocus
        }
    }
    onAutoOnChanged: if (!autoOn && !manual) Typing.keyboardShown = false

    Component.onCompleted: {
        Layer.setup(win, Layer.Top, Layer.AnchorBottom, 0, Layer.KeyboardNone, "ferrix-keyboard", 0, 0, 6, 0)
        updateInput()
        presence.ready = true
    }
    // Made when first shown or set to come up by itself (MainParts.qml), on the screen while shown
    Presence { id: presence; window: win; shown: win.shown }
    function updateInput() {
        if (shown) Layer.setInputRect(win, 0, 0, width, height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        // Windows make room for it while it's up
        Layer.setExclusiveZone(win, shown ? height + 6 : 0)
    }
    onShownChanged: { updateInput(); repaint.kick() }
    onWidthChanged: Qt.callLater(updateInput)
    onHeightChanged: Qt.callLater(updateInput)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // ---- What's held -----------------------------------------------------------
    property int shift: 0          // 0 off, 1 the next key, 2 stays
    property bool caps: false
    property var held: ({ ctrl: false, alt: false, super: false })
    function clearMods() { if (shift === 1) shift = 0; held = { ctrl: false, alt: false, super: false } }
    function mods() {
        const m = []
        if (held.ctrl) m.push("ctrl")
        if (held.alt) m.push("alt")
        if (held.super) m.push("super")
        return m
    }
    readonly property bool upper: (shift > 0) !== caps
    // X keysym names for the characters that aren't letters or digits
    readonly property var symNames: ({
        "`": "grave", "~": "asciitilde", "!": "exclam", "@": "at", "#": "numbersign", "$": "dollar", "%": "percent",
        "^": "asciicircum", "&": "ampersand", "*": "asterisk", "(": "parenleft", ")": "parenright", "-": "minus",
        "_": "underscore", "=": "equal", "+": "plus", "[": "bracketleft", "]": "bracketright", "{": "braceleft",
        "}": "braceright", "\\": "backslash", "|": "bar", ";": "semicolon", ":": "colon", "'": "apostrophe",
        "\"": "quotedbl", ",": "comma", "<": "less", ".": "period", ">": "greater", "/": "slash", "?": "question", " ": "space"
    })
    function typeChar(base, shifted) {
        const isLetter = base.length === 1 && base.toLowerCase() !== base.toUpperCase()
        const ch = isLetter ? (upper ? base.toUpperCase() : base) : ((shift > 0) ? shifted : base)
        Typing.key(symNames[ch] || ch, mods())
        clearMods()
    }
    function special(name) {
        Typing.key(name, mods())
        clearMods()
    }

    // Each row: [label, base, shifted, width in keys, kind]; kind "char", or a
    // key name, or "shift"/"caps"/"ctrl"/"alt"/"super"
    readonly property var rows: [
        [["`", "`", "~"], ["1", "1", "!"], ["2", "2", "@"], ["3", "3", "#"], ["4", "4", "$"], ["5", "5", "%"], ["6", "6", "^"],
         ["7", "7", "&"], ["8", "8", "*"], ["9", "9", "("], ["0", "0", ")"], ["-", "-", "_"], ["=", "=", "+"], ["⌫", "BackSpace", "", 1.9, "key"]],
        [["Tab", "Tab", "", 1.4, "key"], ["q", "q"], ["w", "w"], ["e", "e"], ["r", "r"], ["t", "t"], ["y", "y"], ["u", "u"], ["i", "i"],
         ["o", "o"], ["p", "p"], ["[", "[", "{"], ["]", "]", "}"], ["\\", "\\", "|", 1.5]],
        [["Caps", "", "", 1.75, "caps"], ["a", "a"], ["s", "s"], ["d", "d"], ["f", "f"], ["g", "g"], ["h", "h"], ["j", "j"], ["k", "k"],
         ["l", "l"], [";", ";", ":"], ["'", "'", "\""], ["↵ Enter", "Return", "", 2.15, "key"]],
        [["⇧ Shift", "", "", 2.3, "shift"], ["z", "z"], ["x", "x"], ["c", "c"], ["v", "v"], ["b", "b"], ["n", "n"], ["m", "m"],
         [",", ",", "<"], [".", ".", ">"], ["/", "/", "?"], ["⇧ Shift", "", "", 2.6, "shift"]],
        [["Ctrl", "", "", 1.4, "ctrl"], ["Super", "", "", 1.4, "super"], ["Alt", "", "", 1.4, "alt"], ["", "space", "", 6.6, "space"],
         ["Alt", "", "", 1.4, "alt"], ["←", "Left", "", 1.1, "key"], ["↑↓", "Up", "", 1.1, "updown"], ["→", "Right", "", 1.1, "key"]]
    ]
    function rowUnits(row) { let u = 0; for (const k of row) u += (k[3] || 1); return u }

    Item {
        anchors.fill: parent
        anchors.topMargin: 12; anchors.leftMargin: 12; anchors.rightMargin: 12
        opacity: win.shown ? 1 : 0
        Behavior on opacity { enabled: !Shell.reduceMotion; NumberAnimation { duration: Theme.durFast } }

        Glass { kind: "pop"; anchors.fill: parent }
        // A shade under the keys, so the light keys stand out on light glass
        Rectangle {
            visible: !win.mono
            anchors.fill: parent; anchors.margins: 1
            radius: win.square ? 0 : Math.max(0, win.t.popRadius - 1)
            color: win.t.dark ? Qt.rgba(0, 0, 0, 0.22) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07)
        }

        // ---- The strip: the way to type, what's being composed, candidates ----
        Item {
            id: strip
            x: win.pad; y: win.pad
            width: parent.width - 2 * win.pad; height: win.stripH
            Rectangle {
                id: imBadge
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 26; radius: win.square ? 0 : 6
                color: win.mono ? win.t.text : win.t.accent
                Text { anchors.centerIn: parent; text: Typing.currentShort || "EN"; color: win.t.onAccent
                       font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Typing.next() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Next way to type")
            }
            Text {
                id: pre
                anchors.left: imBadge.right; anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: Typing.purpose === "password" ? "" : Typing.preedit
                color: win.t.text; font.family: win.t.monoFont || win.t.font; font.pixelSize: Theme.fs(13)
            }
            ListView {
                id: cands
                anchors.left: pre.right; anchors.leftMargin: Typing.preedit !== "" ? 12 : 0
                anchors.right: tools.left; anchors.rightMargin: 8
                height: parent.height
                orientation: ListView.Horizontal
                spacing: 4
                clip: true
                interactive: false
                model: Typing.purpose === "password" ? [] : Typing.candidates
                delegate: Rectangle {
                    required property string modelData
                    required property int index
                    height: 30; anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                    y: 5
                    width: candText.implicitWidth + 22
                    radius: win.square ? 0 : 6
                    color: index === 0 ? (win.mono ? win.t.text : win.t.accent) : candArea.containsMouse ? win.t.hover : "transparent"
                    Text { id: candText; anchors.centerIn: parent; text: (index + 1) + " " + modelData
                           color: index === 0 ? win.t.onAccent : win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15) }
                    MouseArea { id: candArea; anchors.fill: parent; hoverEnabled: true; onClicked: Typing.pick(index) }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData
                }
            }
            Row {
                id: tools
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                component Tool: Rectangle {
                    property string glyph
                    property string name
                    signal hit()
                    width: 32; height: 28; radius: win.square ? 0 : 6
                    color: toolArea.containsMouse ? win.t.hover : "transparent"
                    Text { anchors.centerIn: parent; text: parent.glyph; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15) }
                    MouseArea { id: toolArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.hit() }
                    Accessible.role: Accessible.Button
                    Accessible.name: name
                }
                Tool { visible: Typing.hasPrev; glyph: "‹"; name: qsTr("Earlier candidates"); onHit: Typing.page(-1) }
                Tool { visible: Typing.hasNext; glyph: "›"; name: qsTr("More candidates"); onHit: Typing.page(1) }
                Tool { glyph: "☺"; name: qsTr("Emoji and symbols"); onHit: Shell.openEmoji() }
                Tool { glyph: "⌄"; name: qsTr("Hide the keyboard"); onHit: { win.manual = false; Typing.keyboardShown = false } }
            }
        }

        // ---- The keys --------------------------------------------------------------
        Column {
            property bool upright: true      // (Q on the left, in every language)
            x: win.pad; y: win.pad + win.stripH + 6
            width: parent.width - 2 * win.pad
            spacing: win.gap
            Repeater {
                model: win.rows
                delegate: Row {
                    id: keyRow
                    required property var modelData
                    readonly property real unit: (width - (modelData.length - 1) * win.gap) / win.rowUnits(modelData)
                    width: parent.width
                    spacing: win.gap
                    Repeater {
                        model: keyRow.modelData
                        delegate: Rectangle {
                            id: key
                            required property var modelData
                            readonly property string kind: modelData[4] || "char"
                            readonly property bool modKey: kind === "shift" || kind === "caps" || kind === "ctrl" || kind === "alt" || kind === "super"
                            readonly property bool on: kind === "shift" ? win.shift > 0 : kind === "caps" ? win.caps
                                                     : kind === "ctrl" ? win.held.ctrl : kind === "alt" ? win.held.alt
                                                     : kind === "super" ? win.held.super : false
                            readonly property bool plain: kind === "char"
                            width: keyRow.unit * (modelData[3] || 1)
                            height: win.keyH
                            radius: win.square ? 0 : 6
                            color: on ? (win.mono ? win.t.text : win.t.accent)
                                 : keyArea.pressed ? win.t.press
                                 : plain || kind === "space" ? (win.t.dark ? Qt.rgba(1, 1, 1, 0.14) : win.t.sBg)
                                 : (win.t.dark ? Qt.rgba(1, 1, 1, 0.07) : win.t.segBg)
                            border.width: win.square || win.mono ? 1 : 0
                            border.color: win.mono ? win.t.text : win.t.popBorder
                            // A soft edge under each key on the glassy looks
                            Rectangle {
                                visible: !win.square && !key.on
                                anchors.bottom: parent.bottom; width: parent.width; height: 2; radius: parent.radius
                                color: Qt.rgba(0, 0, 0, win.t.dark ? 0.35 : 0.1); z: -1; anchors.bottomMargin: -1
                            }
                            readonly property string label: kind === "space" ? (Typing.methods.length > 1 ? currentName() : "")
                                                          : kind === "char" && modelData[0].length === 1
                                                            && modelData[0].toLowerCase() !== modelData[0].toUpperCase()
                                                            ? (win.upper ? modelData[0].toUpperCase() : modelData[0])
                                                          : kind === "char" && win.shift > 0 && modelData[2] ? modelData[2] : modelData[0]
                            function currentName() {
                                for (const m of Typing.methods) if (m.id === Typing.current) return m.sub + " · " + m.name.split(" (")[0]
                                return ""
                            }
                            Text {
                                anchors.centerIn: parent
                                text: key.label
                                color: key.on ? win.t.onAccent : key.plain ? win.t.text : win.t.muted
                                font.family: win.t.font
                                font.pixelSize: key.plain ? Theme.fs(win.keyH > 40 ? 17 : 15) : Theme.fs(12)
                                font.weight: key.plain ? Font.Normal : Font.DemiBold
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: kind === "space" ? qsTr("Space") : key.label
                            MouseArea {
                                id: keyArea
                                anchors.fill: parent
                                // Held down: the key repeats (letters, Backspace, arrows)
                                property bool repeated: false
                                Timer { id: rep; interval: 450; repeat: true
                                        onTriggered: { interval = 70; keyArea.repeated = true; keyArea.fire() } }
                                function fire() {
                                    const k = key.modelData
                                    if (key.kind === "char") win.typeChar(k[1], k[2] || k[1])
                                    else if (key.kind === "space") win.typeChar(" ", " ")
                                    else if (key.kind === "key") win.special(k[1])
                                    else if (key.kind === "updown") win.special(win.shift > 0 ? "Up" : "Down")
                                }
                                onPressed: {
                                    repeated = false
                                    if (key.modKey) return
                                    if (key.kind === "char" || key.kind === "key" || key.kind === "space") { rep.interval = 450; rep.start() }
                                }
                                onReleased: {
                                    rep.stop()
                                    if (key.kind === "shift") win.shift = win.shift === 0 ? 1 : win.shift === 1 ? 2 : 0
                                    else if (key.kind === "caps") win.caps = !win.caps
                                    else if (key.kind === "ctrl" || key.kind === "alt" || key.kind === "super") {
                                        const h = Object.assign({}, win.held); h[key.kind] = !h[key.kind]; win.held = h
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
}
