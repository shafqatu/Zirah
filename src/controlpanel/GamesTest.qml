import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Games › Controllers › Test (the Gaming board, step 4): the
// controller drawn as it is pressed, the triggers, the sticks at rest, the
// last presses, and a buzz. The game service sends the presses only while
// this is open (Games.watch), and only here.
Column {
    id: test
    property var page
    property string padId: ""
    signal back()
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property color hueColor: "#DC2626"
    function tone(name) { return mono ? c.text : name === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35)) : name === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : name === "bad" ? c.bad : c.accent }
    function styleOf(kind) { return kind === "playstation" ? "p" : (kind === "switch" || kind === "valve") ? "n" : "x" }
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var pad: (Games.state.pads || []).find(p => p.id === padId) || ({})
    readonly property bool gone: !pad.id

    // What's held now, and the sticks and triggers (−1…1, 0…1)
    property var held: ({})
    property real lx: 0; property real ly: 0; property real rx: 0; property real ry: 0
    property real lt: 0; property real rt: 0
    property var last: []                // [{ key, at }] newest first
    property real now: Date.now()
    // Where each stick rests: its last moves, to see drift
    property var restL: ({ x: 0, y: 0, still: 0 })
    property var restR: ({ x: 0, y: 0, still: 0 })

    Component.onCompleted: Games.watch(true)
    Component.onDestruction: Games.watch(false)
    onVisibleChanged: Games.watch(visible)

    // Linux's names for a controller's buttons (BTN_SOUTH…, BTN_DPAD_UP…)
    readonly property var keyNames: ({ 304: "south", 305: "east", 307: "north", 308: "west", 310: "lb", 311: "rb", 312: "lt", 313: "rt",
                                       314: "select", 315: "start", 316: "home", 317: "ls", 318: "rs",
                                       544: "up", 545: "down", 546: "left", 547: "right" })
    function shortName(n) {
        return ({ south: qsTr("Bottom", "the bottom one of the four round buttons"), east: qsTr("Right", "the right one of the four round buttons"),
                  north: qsTr("Top", "the top one of the four round buttons"), west: qsTr("Left", "the left one of the four round buttons"),
                  lb: qsTr("LB", "left bumper"), rb: qsTr("RB", "right bumper"), lt: qsTr("LT", "left trigger"), rt: qsTr("RT", "right trigger"),
                  select: qsTr("Select", "a game controller's button"), start: qsTr("Start", "a game controller's button"), home: qsTr("Home", "a game controller's button"), ls: qsTr("L3", "left stick pressed"), rs: qsTr("R3", "right stick pressed"),
                  up: "↑", down: "↓", left: "←", right: "→" })[n] || n
    }
    function longName(n) {
        return ({ south: qsTr("Bottom button"), east: qsTr("Right button"), north: qsTr("Top button"), west: qsTr("Left button"),
                  lb: qsTr("Left bumper"), rb: qsTr("Right bumper"), lt: qsTr("Left trigger"), rt: qsTr("Right trigger"),
                  select: qsTr("Select", "a game controller's button"), start: qsTr("Start", "a game controller's button"), home: qsTr("Home button"), ls: qsTr("Left stick pressed"), rs: qsTr("Right stick pressed"),
                  up: qsTr("Up", "the cross-shaped pad of a game controller"), down: qsTr("Down", "the cross-shaped pad of a game controller"), left: qsTr("Left", "the cross-shaped pad of a game controller"), right: qsTr("Right", "the cross-shaped pad of a game controller") })[n] || n
    }
    function press(name, down) {
        const h = Object.assign({}, held)
        if (down) h[name] = true; else delete h[name]
        held = h
        if (down) last = [{ key: name, at: Date.now() }].concat(last).slice(0, 10)
    }
    function stick(which, axis, v) {
        const s = Math.max(-1, Math.min(1, (v - 500) / 500))
        if (which === "l") { if (axis === "x") lx = s; else ly = s }
        else { if (axis === "x") rx = s; else ry = s }
        const r = Object.assign({}, which === "l" ? restL : restR)
        r[axis] = s
        r.still = Date.now()
        if (which === "l") restL = r; else restR = r
    }
    function restWords(r) {
        if (!r.still) return { tone: "none", text: qsTr("move it, then let go") }
        const off = Math.max(Math.abs(r.x), Math.abs(r.y))
        if (off > 0.35) return { tone: "none", text: qsTr("moving") }
        return off > 0.08 ? { tone: "warn", text: qsTr("a little drift") } : { tone: "ok", text: qsTr("steady") }
    }
    function agoWords(at) {
        const s = Math.round((test.now - at) / 1000)
        return s < 1 ? qsTr("now") : qsTr("%1 s").arg(s)
    }

    Connections {
        target: Games
        function onPadEvent(id, kind, code, value) {
            if (id !== test.padId) return
            if (kind === "key") {
                const n = test.keyNames[code]
                if (n) test.press(n, value !== 0)
            } else if (kind === "abs") {
                if (code === 0) test.stick("l", "x", value)
                else if (code === 1) test.stick("l", "y", value)
                else if (code === 3) test.stick("r", "x", value)
                else if (code === 4) test.stick("r", "y", value)
                else if (code === 2) test.lt = value / 1000
                else if (code === 5) test.rt = value / 1000
                else if (code === 16) { test.press("left", value < 400); test.press("right", value > 600); if (value >= 400 && value <= 600) { test.press("left", false); test.press("right", false) } }
                else if (code === 17) { test.press("up", value < 400); test.press("down", value > 600); if (value >= 400 && value <= 600) { test.press("up", false); test.press("down", false) } }
            }
        }
        function onBuzzed(id, ok) { if (id === test.padId) buzzNote.text = ok ? qsTr("It buzzed.") : qsTr("It didn’t buzz. Some controllers can’t over Bluetooth.") }
    }
    Timer { interval: 1000; repeat: true; running: test.visible; onTriggered: test.now = Date.now() }

    Row {
        spacing: 8
        PushButton { text: qsTr("‹ Controllers"); onClicked: test.back() }
    }

    Row {
        width: parent.width; spacing: 14
        // ---- the controller ----
        PageHero {
            width: parent.width - side.width - 14
            hue: test.hueColor
            Column {
                width: parent.width; spacing: 10
                Item {
                    width: parent.width; height: 24
                    Row {
                        spacing: 8
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: test.pad.name || qsTr("Game controller"); color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    }
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: test.gone ? qsTr("It isn’t connected any more") : qsTr("Press anything: it lights up here")
                        color: test.gone ? test.tone("warn") : test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                GamesPadArt {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(440, parent.width - 20)
                    style: test.styleOf(test.pad.kind)
                    hue: test.hueColor
                    lit: Object.assign({}, test.held, { lb: test.held.lb || test.lt > 0.2, rb: test.held.rb || test.rt > 0.2 })
                    lx: test.lx; ly: test.ly; rx: test.rx; ry: test.ry
                }
                // The triggers, how far down
                Row {
                    width: parent.width; spacing: 12
                    Repeater {
                        model: [{ label: qsTr("Left trigger"), v: test.lt }, { label: qsTr("Right trigger"), v: test.rt }]
                        Row {
                            required property var modelData
                            width: (parent.width - 12) / 2; spacing: 8
                            Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData.label; color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 100; height: 12; radius: test.c.square ? 0 : 6
                                color: test.mono ? test.c.bg : Paint.alpha(test.c.text, 0.1); border.width: test.mono ? 1 : 0; border.color: test.c.text
                                clip: true
                                Rectangle { width: parent.width * parent.parent.modelData.v; height: parent.height; color: test.mono ? test.c.text : test.hue.mid }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1%").arg(Math.round(parent.modelData.v * 100)); color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        }
                    }
                }
                // What's held now
                Flow {
                    width: parent.width; spacing: 8
                    Repeater {
                        model: Object.keys(test.held)
                        Rectangle {
                            required property string modelData
                            height: 22; width: heldText.implicitWidth + 30
                            radius: test.c.square ? 0 : 11
                            color: test.mono ? test.c.bg : Paint.alpha(test.c.ok, 0.15); border.width: test.mono ? 1 : 0; border.color: test.c.text
                            PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; color: test.tone("ok"); path: "M5 12.5l4.5 4.5L19 7.5" }
                            Text { id: heldText; x: 22; anchors.verticalCenter: parent.verticalCenter; text: test.longName(parent.modelData); color: test.tone("ok"); font.family: test.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                    }
                    Text { visible: Object.keys(test.held).length === 0; text: qsTr("Nothing held"); color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(12) }
                }
                Rectangle { width: parent.width; height: 1; color: test.c.divider }
                Item {
                    width: parent.width; height: 18
                    Row {
                        spacing: 8; anchors.verticalCenter: parent.verticalCenter
                        Text { text: qsTr("Last presses"); color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                        Text { text: qsTr("newest first"); color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    PushButton { visible: test.last.length > 0; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Clear"); onClicked: test.last = [] }
                }
                Row {
                    spacing: 6; height: 46
                    Repeater {
                        model: test.last
                        Column {
                            required property var modelData
                            required property int index
                            spacing: 2
                            readonly property bool fresh: test.now - modelData.at < 1500
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.max(30, capText.implicitWidth + 14); height: 30
                                radius: test.c.square ? 0 : 6
                                color: parent.fresh ? (test.mono ? test.c.text : test.hue.mid) : test.c.card
                                border.width: 1; border.color: parent.fresh ? (test.mono ? test.c.text : test.hue.mid) : test.c.cardBorder
                                Text { id: capText; anchors.centerIn: parent; text: test.shortName(parent.parent.modelData.key); color: parent.parent.fresh ? (test.mono ? test.c.bg : "#FFFFFF") : test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: test.agoWords(parent.modelData.at); color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                    Text { visible: test.last.length === 0; anchors.verticalCenter: parent.verticalCenter; text: qsTr("None yet"); color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }

        // ---- buzz and the sticks ----
        Column {
            id: side
            width: 250; spacing: 10
            Card {
                width: parent.width; padding: 14
                Column {
                    width: parent.width; spacing: 8
                    Text { text: qsTr("Buzz"); color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                    PushButton { visible: !!test.pad.rumble; text: qsTr("Buzz it"); onClicked: Games.rumble(test.padId) }
                    Text {
                        id: buzzNote
                        width: parent.width; wrapMode: Text.Wrap
                        text: test.pad.rumble ? qsTr("A short buzz, so you know it works.") : qsTr("This controller doesn’t say it can buzz.")
                        color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            Card {
                width: parent.width; padding: 14
                Column {
                    width: parent.width; spacing: 7
                    Text { text: qsTr("Sticks at rest"); color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                    Repeater {
                        model: [{ label: qsTr("Left", "a game controller's left stick"), w: test.restWords(test.restL) }, { label: qsTr("Right", "a game controller's right stick"), w: test.restWords(test.restR) }]
                        Item {
                            required property var modelData
                            width: parent.width; height: 22
                            Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData.label; color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Rectangle {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                height: 20; width: restText.implicitWidth + 16
                                radius: test.c.square ? 0 : 10
                                readonly property string tone: parent.modelData.w.tone
                                color: test.mono ? test.c.bg : Paint.alpha(tone === "ok" ? test.c.ok : tone === "warn" ? test.c.warn : test.c.text, 0.13)
                                border.width: test.mono ? 1 : 0; border.color: test.c.text
                                Text { id: restText; anchors.centerIn: parent; text: parent.parent.modelData.w.text; color: parent.tone === "none" ? test.c.muted : test.tone(parent.tone); font.family: test.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Zirah watches where a stick rests after you let go. A little drift is usual on older controllers; games ignore that much.")
                        color: test.c.muted; font.family: test.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
    }

    // Made-up pads never type into passwords (G5 on the board)
    Rectangle {
        width: parent.width; height: shieldText.implicitHeight + 20
        radius: test.c.radius
        color: test.mono ? "transparent" : Paint.alpha(test.c.ok, 0.09)
        border.width: 1; border.color: test.mono ? test.c.text : Paint.alpha(test.c.ok, 0.35)
        PathIcon { x: 12; y: 10; size: 16; lineWidth: 2; color: test.tone("ok"); path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4" }
        Text {
            id: shieldText
            x: 38; y: 10; width: parent.width - 50; wrapMode: Text.Wrap
            text: qsTr("What you press shows only here. Made-up controllers (Steam’s remapping) can act as a keyboard too, so their keys never reach password cards, the lock screen or Zirah’s security questions.")
            color: test.c.text; font.family: test.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
