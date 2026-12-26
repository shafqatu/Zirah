import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The on-screen keyboard (canvas board AccessibilityMore, step "On-screen
// keyboard"; typing.h): drawn by Zirah in the desktop's look, at the bottom
// of the main screen. In a text box its keys go through Fcitx (Zirah's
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
        Layer.setup(win, Layer.Top, Layer.AnchorBottom, 0, Layer.KeyboardNone, "zirah-keyboard", 0, 0, 6, 0)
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

    // ---- The layout's letters (0.9.6, the board "ScreenKeyboard") ----------------
    // A keyboard way (keyboard-ara, keyboard-pk-urd-crulp…) shows its own
    // letters, read from the layout (KeyFaces), and types them into the text
    // box as they are; other ways (Pinyin, Hangul…) type through US keys, as
    // their engines expect
    readonly property var way: KeyFaces.layoutOf(Typing.current)
    readonly property var layoutFaces: KeyFaces.faces(way.layout, way.variant)
    readonly property var usFaces: KeyFaces.faces("us")
    readonly property var entry: {
        for (const m of Typing.methods) if (m.id === Typing.current) return m
        return ({})
    }
    // The space bar: a keyboard layout's language in its own words (اردو,
    // Deutsch, العربية: Fcitx's "native" there is the layout's long name);
    // an engine's own name (拼音)
    readonly property string spaceName: {
        if (!(Typing.current || "").startsWith("keyboard-")) return entry.native || entry.name || ""
        const l = (entry.lang || "").split(/[_-]/)[0]
        if (l === "en") return "English"
        const loc = l ? Qt.locale(l) : null
        const n = loc && loc.name !== "C" ? loc.nativeLanguageName : ""
        return n ? n.charAt(0).toUpperCase() + n.slice(1) : (entry.name || "")
    }
    function clearMods() { keyGrid.shift = 0; keyGrid.caps = false; keyGrid.dead = 0; keyGrid.clearMods() }
    // X keysym names for the characters that aren't letters or digits
    readonly property var symNames: ({
        "`": "grave", "~": "asciitilde", "!": "exclam", "@": "at", "#": "numbersign", "$": "dollar", "%": "percent",
        "^": "asciicircum", "&": "ampersand", "*": "asterisk", "(": "parenleft", ")": "parenright", "-": "minus",
        "_": "underscore", "=": "equal", "+": "plus", "[": "bracketleft", "]": "bracketright", "{": "braceleft",
        "}": "braceright", "\\": "backslash", "|": "bar", ";": "semicolon", ":": "colon", "'": "apostrophe",
        "\"": "quotedbl", ",": "comma", "<": "less", ".": "period", ">": "greater", "/": "slash", "?": "question", " ": "space"
    })
    function typed(text, place) {
        const mods = keyGrid.mods()
        if (way.own && mods.length === 0 && Typing.textFocus && text !== "") { Typing.keyText(text); return }
        // Shortcuts (Ctrl+C) and other ways: the US key in the same place
        const us = (usFaces.keys || {})[place]
        const ch = us ? (mods.length > 0 ? us.base : keyGrid.bigOf(us)) : text
        if (ch) Typing.key(symNames[ch] || ch, mods)
    }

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
            // The way to type: its flag and name, as the top bar shows it (its
            // FlagPicture, when the top bar has one and the way has a flag)
            Rectangle {
                id: imBadge
                anchors.verticalCenter: parent.verticalCenter
                width: badgeRow.implicitWidth + 14; height: 28; radius: win.square ? 0 : 6
                color: win.mono ? win.t.text : win.t.accent
                Row {
                    id: badgeRow
                    anchors.centerIn: parent
                    spacing: 6
                    Item {
                        id: flagSlot
                        width: flagPic ? flagPic.width : 0; height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        property var flagPic: null
                        readonly property string code: win.entry.flag || ""
                        function make() {
                            if (flagPic) { flagPic.destroy(); flagPic = null }
                            if (code === "" || Shell.topBar && Shell.topBar.keyboard === "letters") return
                            try {
                                flagPic = Qt.createQmlObject('import QtQuick; import Zirah.Ui; FlagPicture { height: 16; width: Math.round(height * aspect) }', flagSlot)
                                flagPic.code = code
                                flagPic.mono = win.mono
                                if (flagPic.ready === false) { flagPic.destroy(); flagPic = null }
                            } catch (e) { flagPic = null }
                        }
                        onCodeChanged: make()
                        Component.onCompleted: make()
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.entry.native || Typing.currentShort || "EN"
                        color: win.t.onAccent
                        font.family: /[\u0600-\u06FF]/.test(text) ? "Noto Naskh Arabic" : win.t.font
                        font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                    }
                }
                MouseArea { id: badgeMouse; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; hoverEnabled: true; onClicked: Typing.next() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Next way to type")
                HoverTip { target: imBadge; hovered: badgeMouse.containsMouse; text: qsTr("Next way to type") + " (Ctrl+Space)" }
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
                    id: tool
                    property string glyph
                    property string name
                    signal hit()
                    width: 32; height: 28; radius: win.square ? 0 : 6
                    color: toolArea.containsMouse ? win.t.hover : "transparent"
                    property string path: ""
                    property bool lit: false
                    Text { visible: parent.path === ""; anchors.centerIn: parent; text: parent.glyph; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15) }
                    // A drawn picture (the microphone), blue while it listens
                    Shape {
                        visible: parent.path !== ""
                        anchors.centerIn: parent; width: 18; height: 18
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: parent.parent.lit ? (win.mono ? win.t.text : "#2563EB") : win.t.text
                            strokeWidth: 1.6; fillColor: "transparent"
                            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                            scale: Qt.size(18 / 24, 18 / 24)
                            PathSvg { path: parent.parent.parent.path || "M0 0" }
                        }
                    }
                    MouseArea { id: toolArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.hit() }
                    Accessible.role: Accessible.Button
                    Accessible.name: name
                    HoverTip { target: tool; hovered: toolArea.containsMouse; text: tool.name }
                }
                Tool { visible: Typing.hasPrev; glyph: "‹"; name: qsTr("Earlier candidates"); onHit: Typing.page(-1) }
                Tool { visible: Typing.hasNext; glyph: "›"; name: qsTr("More candidates"); onHit: Typing.page(1) }
                // Voice typing into the text box in use (voicetyping.h): never for a password
                Tool {
                    visible: Typing.purpose !== "password" && Typing.purpose !== "pin"
                    path: "M9 6a3 3 0 0 1 6 0v5a3 3 0 0 1 -6 0zM6 11a6 6 0 0 0 12 0M12 17v3.5"
                    lit: VoiceTyping.state === "listening" || VoiceTyping.state === "starting"
                    name: lit ? qsTr("Stop voice typing") : qsTr("Voice typing")
                    onHit: VoiceTyping.toggle()
                }
                Tool { glyph: "☺"; name: qsTr("Emoji and symbols"); onHit: Shell.openEmoji() }
                Tool { glyph: "⌄"; name: qsTr("Hide the keyboard"); onHit: { win.manual = false; Typing.keyboardShown = false } }
            }
        }

        // ---- The keys --------------------------------------------------------------
        ScreenKeys {
            id: keyGrid
            x: win.pad; y: win.pad + win.stripH + 6
            width: parent.width - 2 * win.pad
            keyH: win.keyH
            gap: win.gap
            faces: win.way.own ? (win.layoutFaces.keys || {}) : (win.usFaces.keys || {})
            rtl: win.way.own && win.layoutFaces.rtl === true
            spaceLabel: Typing.methods.length > 1 ? win.spaceName : ""
            onTyped: (text, place) => win.typed(text, place)
            onSpecial: (name) => Typing.key(name, keyGrid.mods())
        }
    }
}
