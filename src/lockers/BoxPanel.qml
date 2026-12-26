import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Lockers

// The box page's side panel (0.9.10, the board "Lockers: the box page, cleaned
// up", way C): all about the box but its apps, one row a thing, each opening
// for its details. The doors in its walls (0.9.7: web links out to the
// person's browser; sign-ins back to the app that asked, by a return port open
// for five minutes at most; its own keyring, which nothing else sees) and the
// Calculator for AI tools (0.9.8), shown only when Claude, Codex or Kiro is in
// the box or it is set up already; what it can reach; and the box's own
// switches. zirah-box-doors (boxdoors.cpp) keeps the doors; Boxes.doors says
// what it told (boxesdoors.cpp). Every row has a height of its own, and the
// page scrolls as one, so nothing is cut off at any window size.
Rectangle {
    id: panel
    property string name: ""
    property var cmds: ({})                 // BoxCommands.of(name), from the page
    readonly property var row: Lockers.totals.all >= 0 ? Lockers.item(name) : ({})
    readonly property bool appsBox: (row.appsBox || "") !== ""

    // ---- the doors ----
    readonly property var d: (Boxes.doors.box || "") === name ? Boxes.doors : ({})
    readonly property var links: d.links || ({})
    readonly property var signins: d.signins || ({})
    readonly property var keyring: d.keyring || ({})
    readonly property var calculator: d.calculator || ({})
    readonly property var aiApps: d.aiApps || ({})
    readonly property var aiFound: d.aiFound || ({})
    readonly property bool linksOn: links.on !== false
    readonly property bool signinsOn: signins.on !== false
    readonly property bool keyringOn: keyring.on !== false
    readonly property bool calcOn: calculator.on !== false
    readonly property var keys: keyring.items || []
    readonly property int signinsToday: (signins.today || []).length + (signins.open || []).length
    // Claude, Codex or Kiro in the box: their own folder in its home, their
    // command, an app of theirs with a window, or the Calculator set up already
    readonly property bool aiHere: {
        if (["claude", "codex", "kiro"].some(k => aiApps[k] === true || aiFound[k] === true || (cmds.ai || []).indexOf(k) >= 0)) return true
        for (let i = 0; i < Boxes.apps.count; ++i)
            if (/^(claude|chatgpt|codex|kiro)\b/i.test(Boxes.apps.get(i).name || "")) return true
        return false
    }
    // The ticks as the person changed them (null: as the apps' settings are)
    property var picked: null
    function ticked(k) { return picked !== null && picked[k] !== undefined ? picked[k] === true : aiApps[k] === true }
    function tick(k) { const p = Object.assign({}, picked || {}); p[k] = !ticked(k); picked = p }
    readonly property bool changedTicks: picked !== null && ["claude", "codex", "kiro"].some(k => ticked(k) !== (aiApps[k] === true))
    readonly property color litInk: Look.mono ? Look.ink : (Look.dark ? "#93C5FD" : Look.accent)
    property bool askEmpty: false

    // ---- what it can reach ----
    property var walls: ({ files: [], online: true, devices: 0 })
    readonly property var shared: (walls.files || []).filter(f => f.kind === "bind" && !f.source.startsWith("Linux files/"))

    // ---- its own switches ----
    readonly property var hw: Boxes.hardware
    readonly property bool devicesOn: (hw.switches || []).indexOf(name) >= 0
    readonly property int devicesIn: (hw.devices || []).filter(v => (v.boxes || []).indexOf(name) >= 0).length
    // "Stop when I'm not using it": its minutes (0: off), and what its agent sees
    readonly property int stopAfter: (Boxes.idle.minutes || {})[name] || 0
    readonly property var use: (Boxes.idle.boxes || {})[name] || null
    readonly property bool x11On: (Boxes.x11Boxes || []).indexOf(name) >= 0
    readonly property bool addingX11: Boxes.addingX11.running === true && Boxes.addingX11.box === name
    readonly property bool micOn: (row.uses || []).indexOf("mic") >= 0

    // Which rows are open, by their keys
    property var opened: ({})
    function flip(key) { const o = Object.assign({}, opened); o[key] = !o[key]; opened = o }

    implicitHeight: col.implicitHeight + 22
    radius: Look.ir + 2
    color: Look.card
    border.width: 1; border.color: Look.cardBorder

    Component.onCompleted: { Boxes.lookAtDoors(); if (name !== "") Lockers.walls(name) }
    onNameChanged: { askEmpty = false; picked = null; opened = ({}); Boxes.lookAtDoors(); if (name !== "") Lockers.walls(name) }
    // The page can come before Lockers makes its box the current one, which
    // forgets the doors it knew: ask again then (not 30 s later)
    Connections { target: Boxes; function onCurrentChanged() { if (Boxes.current === panel.name) Boxes.lookAtDoors() } }
    Connections { target: Lockers; function onWallsReady(n, w) { if (n === panel.name) panel.walls = w } }
    // The doors' times move on while the page is in front
    Timer { interval: 30000; repeat: true; running: panel.visible && Qt.application.state === Qt.ApplicationActive; onTriggered: Boxes.lookAtDoors() }
    // "Stop when I'm not using it" follows what opens and closes
    Timer {
        interval: 4000; repeat: true; triggeredOnStart: true
        running: panel.visible && panel.stopAfter > 0 && panel.row.running === true && Qt.application.state === Qt.ApplicationActive
        onTriggered: Boxes.lookIdle()
    }

    function when(ms) {
        const at = new Date(ms), now = new Date()
        if (at.toDateString() === now.toDateString()) return Qt.formatTime(at, "HH:mm")
        const y = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)
        if (at.toDateString() === y.toDateString()) return qsTr("yesterday")
        return Qt.formatDate(at, "d MMM")
    }

    function idleWords() {
        if (stopAfter === 0) return qsTr("Off: it stays on until you stop it.")
        if (!row.running) {
            const at = (Boxes.idle.stopped || {})[name]
            if (!at) return qsTr("Off now. Opening an app from it starts it.")
            const when = new Date(at), today = when.toDateString() === new Date().toDateString()
            return qsTr("It stopped by itself %1. Opening an app from it starts it again.")
                .arg(today ? qsTr("at %1").arg(Qt.formatTime(when, "HH:mm")) : qsTr("on %1").arg(Qt.formatDate(when, "d MMMM")))
        }
        if (!use) return qsTr("Looking at what runs in it…")
        const on = (use.programs || []).slice(0, 3)
        const more = (use.programs || []).length - on.length
        if (more > 0) on.push(qsTr("%1 more").arg(more))
        if (use.terminals > 0) on.unshift(use.terminals > 1 ? qsTr("%1 open terminals").arg(use.terminals) : qsTr("an open terminal"))
        if (on.length > 0) return qsTr("Staying on for: %1.").arg(on.join(", "))
        return use.minutesLeft > 1 ? qsTr("Nothing of yours runs in it. It stops in %1 minutes.").arg(use.minutesLeft)
                                   : qsTr("Nothing of yours runs in it. It stops within a minute.")
    }

    // A door in the box's wall: open (a lit edge) or shut, and which way things go
    component DoorArt: Item {
        id: art
        property bool open: true
        property string dir: ""       // out, in, or "" (the keyring's key)
        readonly property real s: width / 64
        readonly property color wall: Look.mono ? Look.ink : (Look.classic ? (Look.unix ? "#1F2330" : "#000000") : (Look.dark ? Qt.rgba(1, 1, 1, 0.35) : Look.rgba("#0F172A", 0.25)))
        readonly property color fill: Look.mono ? Look.paper : (Look.classic ? (Look.unix ? "#B4B8C5" : "#DDDDDD") : (Look.dark ? Qt.rgba(1, 1, 1, 0.10) : "#FFFFFF"))
        readonly property color lit: open ? panel.litInk : Theme.c.muted
        width: 36; height: Math.round(width * 60 / 64)
        Shape {
            width: 64; height: 60
            transform: Scale { xScale: art.s; yScale: art.s }
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: art.wall; strokeWidth: 1.3 / art.s; fillColor: art.fill
                PathRectangle { x: 4; y: 6; width: 22; height: 48; radius: Look.square ? 0 : 3 }
            }
            ShapePath {
                strokeColor: art.open ? art.wall : "transparent"; strokeWidth: 1.3 / art.s
                fillColor: art.open ? (Look.mono ? Look.paper : Look.rgba(panel.litInk, 0.25)) : "transparent"
                PathSvg { path: "M26 6 L34 10 L34 50 L26 54 Z" }
            }
            ShapePath {
                strokeColor: "transparent"; fillColor: art.wall
                PathAngleArc { centerX: 21; centerY: 30; radiusX: 2.2; radiusY: 2.2; startAngle: 0; sweepAngle: 360 }
            }
            ShapePath {
                strokeColor: art.dir === "" ? "transparent" : art.lit; strokeWidth: 2 / art.s; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: art.dir === "out" ? "M30 30h22 M46 24l6 6l-6 6" : "M52 30H30 M36 24l-6 6l6 6" }
            }
            ShapePath {
                strokeColor: art.dir === "" ? art.lit : "transparent"; strokeWidth: 1.8 / art.s; fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M44 34a4 4 0 1 1 0-8a4 4 0 0 1 0 8z M48 30h9 M54 30v3 M57 30v2" }
            }
        }
    }

    // A heading over a few rows
    component Cap: Text {
        textFormat: Text.PlainText
        width: parent ? parent.width : 0; elide: Text.ElideRight
        topPadding: 8; bottomPadding: 2
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6
    }

    // One row: its picture, its name and a few words on how it is, its switch;
    // a click opens what's under it
    component SideRow: Column {
        id: sr
        property string key: ""
        property string title: ""
        property string note: ""
        property string icon: ""              // a line icon at the left…
        property string door: "none"          // …or a door's picture: out, in, "" (the key)
        property bool doorOpen: true
        property bool hasSwitch: false
        property bool on: false
        property bool switchEnabled: true
        property bool first: false
        default property alias details: more.data
        readonly property bool open: panel.opened[key] === true
        signal switched(bool on)
        width: parent ? parent.width : 0
        Rectangle { visible: !sr.first; width: parent.width; height: 1; color: Look.line }
        Item {
            id: top
            width: parent.width; height: Math.max(44, words.implicitHeight + 14)
            activeFocusOnTab: true
            Keys.onSpacePressed: panel.flip(sr.key)
            Keys.onReturnPressed: panel.flip(sr.key)
            Accessible.role: Accessible.Button
            Accessible.name: sr.title
            Accessible.description: sr.note
            Accessible.onPressAction: panel.flip(sr.key)
            Rectangle {
                anchors.fill: parent; anchors.leftMargin: -6; anchors.rightMargin: -6; anchors.topMargin: 2; anchors.bottomMargin: 2
                radius: Look.rowR
                visible: hit.containsMouse || top.activeFocus
                color: Look.accentSoft
                border.width: top.activeFocus ? 1.5 : 0; border.color: Look.accent
            }
            MouseArea { id: hit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: panel.flip(sr.key) }
            Item {
                id: lead
                width: 36; height: 34
                anchors.verticalCenter: parent.verticalCenter
                DoorArt { visible: sr.door !== "none"; anchors.centerIn: parent; open: sr.doorOpen; dir: sr.door === "none" ? "" : sr.door }
                PathIcon { visible: sr.door === "none"; anchors.centerIn: parent; path: Look.icons[sr.icon] || ""; size: 17; lineWidth: 2.1; color: Theme.c.text }
            }
            Column {
                id: words
                anchors.left: lead.right; anchors.leftMargin: 9
                anchors.right: sw.visible ? sw.left : parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Item {
                    width: parent.width; height: titleText.height
                    Text {
                        id: titleText
                        textFormat: Text.PlainText
                        width: Math.min(implicitWidth, parent.width - 16)
                        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        text: sr.title
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    PathIcon {
                        x: titleText.width + 5; y: Math.round((Theme.fs(12.5) * 1.3 - 10) / 2)
                        path: Look.icons.chev; size: 10; lineWidth: 2.8; color: Theme.c.muted
                        rotation: sr.open ? 90 : 0
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width; elide: Text.ElideRight
                    visible: text !== ""
                    text: sr.note
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Toggle {
                id: sw
                visible: sr.hasSwitch
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                enabled: sr.switchEnabled
                checked: sr.on; name: sr.title
                onToggled: (on) => sr.switched(on)
            }
        }
        Column {
            id: more
            visible: sr.open
            x: 45; width: parent.width - 45
            spacing: 6
            bottomPadding: 12
        }
    }

    component Line: Item {
        property string said: ""
        property string aside: ""
        property string icon: ""
        width: parent ? parent.width : 0; height: 22
        Rectangle {
            id: dot
            visible: parent.icon === ""
            width: 7; height: 7; radius: Look.square ? 0 : 3.5
            anchors.verticalCenter: parent.verticalCenter
            color: Look.tone("ok").fill
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
        }
        PathIcon { id: ic; visible: parent.icon !== ""; path: Look.icons[parent.icon] || ""; size: 14; lineWidth: 2; color: panel.litInk; anchors.verticalCenter: parent.verticalCenter }
        Text {
            textFormat: Text.PlainText
            anchors.left: parent.icon !== "" ? ic.right : dot.right; anchors.leftMargin: 7
            anchors.right: r.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight; text: parent.said; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Text { textFormat: Text.PlainText; id: r; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: parent.aside; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // One AI app's tick
    component AppTick: Rectangle {
        id: appTick
        property string appKey: ""
        property string label: ""
        readonly property bool on: panel.ticked(appKey)
        width: parent ? parent.width : 0; height: 30
        radius: Look.rowR
        color: tickMouse.containsMouse || appTick.activeFocus ? Look.accentSoft : "transparent"
        activeFocusOnTab: true
        Keys.onSpacePressed: panel.tick(appKey)
        Rectangle {
            x: 6; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: Look.square ? 0 : 4
            color: appTick.on ? Look.accentFill : "transparent"
            border.width: appTick.on && !Look.mono ? 0 : 1.5; border.color: Look.mono ? Look.ink : Look.cardBorder
            PathIcon { anchors.centerIn: parent; visible: appTick.on; path: Look.icons.ok; size: 11; lineWidth: 3.5; color: Look.mono ? Look.paper : "#FFFFFF" }
        }
        Text { textFormat: Text.PlainText; x: 32; width: parent.width - 36; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: appTick.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        MouseArea { id: tickMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: panel.tick(appTick.appKey) }
        Accessible.role: Accessible.CheckBox; Accessible.name: appTick.label; Accessible.checked: appTick.on
        Accessible.onToggleAction: panel.tick(appKey); Accessible.onPressAction: panel.tick(appKey)
    }

    component Note: Text {
        textFormat: Text.PlainText
        width: parent ? parent.width : 0; wrapMode: Text.Wrap
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
    }

    // A word that does something, in the accent colour
    component Link: Text {
        id: link
        signal activated()
        textFormat: Text.PlainText
        color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        Accessible.role: Accessible.Button; Accessible.name: text
        Accessible.onPressAction: link.activated()
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: link.activated() }
    }

    Column {
        id: col
        x: 14; y: 8; width: parent.width - 28

        // ---- the doors in its walls ----
        Cap { topPadding: 4; text: qsTr("DOORS IN ITS WALLS") }
        SideRow {
            id: linksRow
            first: true
            key: "links"; door: "out"; doorOpen: panel.linksOn
            title: qsTr("Web links go out")
            note: !panel.linksOn ? qsTr("Shut")
                : (panel.links.recent || []).length > 0 ? panel.links.recent[0].host + " · " + panel.when(panel.links.recent[0].at)
                : panel.d.browser ? qsTr("to %1, outside the box").arg(panel.d.browser) : qsTr("to your browser, outside the box")
            hasSwitch: true; on: panel.linksOn
            onSwitched: (on) => Boxes.setDoor("links", on)
            Repeater {
                model: panel.linksOn ? (panel.links.recent || []).slice(0, 3) : []
                delegate: Line { required property var modelData; said: modelData.host; aside: panel.when(modelData.at) }
            }
            Note { visible: panel.linksOn && (panel.links.recent || []).length === 0; text: qsTr("None yet. A link from one of its apps opens in your browser.") }
            Note { text: panel.linksOn ? qsTr("Only http and https. Never your files, folders or other kinds of link.") : qsTr("Shut: links from its apps don’t open.") }
        }
        SideRow {
            key: "signins"; door: "in"; doorOpen: panel.signinsOn
            title: qsTr("Sign-ins come back")
            note: !panel.signinsOn ? qsTr("Shut")
                : panel.signinsToday > 0 ? qsTr("%n today", "Lockers: times a sign-in came back to the box's app today", panel.signinsToday)
                : qsTr("None today", "Lockers: no sign-in came back to the box's apps today")
            hasSwitch: true; on: panel.signinsOn
            onSwitched: (on) => Boxes.setDoor("signins", on)
            Flow {
                width: parent.width; spacing: 6
                visible: (panel.signins.schemes || []).length > 0
                Repeater {
                    model: panel.signins.schemes || []
                    delegate: Rectangle {
                        required property string modelData
                        width: chipText.implicitWidth + 14; height: chipText.implicitHeight + 6
                        radius: Look.pillR
                        color: Look.iconBg
                        border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                        Text { textFormat: Text.PlainText; id: chipText; anchors.centerIn: parent; text: modelData + "://"; color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            Note { text: panel.signinsOn ? qsTr("A return port opens only after it opened a sign-in page, for 5 minutes at most. Today:") : qsTr("Shut: sign-ins can’t come back to its apps.") }
            // Today, hour by hour: when a return port was open
            Item {
                visible: panel.signinsOn
                width: parent.width; height: 38
                readonly property real day: 24 * 3600 * 1000
                readonly property real midnight: { const n = new Date(); return new Date(n.getFullYear(), n.getMonth(), n.getDate()).getTime() }
                Rectangle {
                    id: track
                    width: parent.width; height: 24
                    radius: Look.square ? 0 : 6
                    color: Look.track
                    border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                }
                Repeater {
                    model: (panel.signins.today || []).concat((panel.signins.open || []).map(o => ({ from: o.until - 5 * 60 * 1000, to: Date.now(), live: true })))
                    delegate: Rectangle {
                        required property var modelData
                        readonly property real from: Math.max(0, (modelData.from - parent.midnight) / parent.day)
                        readonly property real to: Math.min(1, (modelData.to - parent.midnight) / parent.day)
                        x: from * track.width - 2; y: 4
                        width: Math.max(5, (to - from) * track.width); height: 16
                        radius: Look.square ? 0 : 2
                        color: modelData.live ? Look.tone("warn").fill : panel.litInk
                    }
                }
                Repeater {
                    model: [0, 6, 12, 18, 24]
                    delegate: Text {
                        textFormat: Text.PlainText
                        required property int modelData
                        x: Math.max(0, Math.min(track.width - implicitWidth, modelData / 24 * track.width - implicitWidth / 2)); y: 26
                        text: (modelData < 10 ? "0" : "") + modelData
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5)
                    }
                }
            }
        }
        SideRow {
            key: "keyring"; door: ""; doorOpen: panel.keyringOn
            title: qsTr("Its own keyring")
            note: !panel.keyringOn ? qsTr("Shut")
                : panel.keyring.locked ? qsTr("Locked until you log in")
                : panel.keys.length > 0 ? qsTr("%n kept", "Lockers: sign-ins the box's own keyring holds", panel.keys.length)
                : qsTr("Nothing kept yet", "Lockers: the box's own keyring is empty")
            hasSwitch: true; on: panel.keyringOn
            onSwitched: (on) => Boxes.setDoor("keyring", on)
            Repeater {
                model: panel.keyringOn ? panel.keys.slice(0, 3) : []
                delegate: Line { required property var modelData; icon: "key"; said: modelData.label || qsTr("(no name)"); aside: modelData.program || "" }
            }
            Note { visible: panel.keyringOn && panel.keys.length > 3; text: qsTr("and %n more", "", panel.keys.length - 3) }
            Note {
                visible: panel.keyringOn && panel.keys.length === 0
                text: panel.keyring.locked ? qsTr("Your keyring is locked. It opens when you log in.") : qsTr("Nothing kept yet. Its apps keep their sign-ins here.")
            }
            Note { text: panel.keyringOn ? qsTr("Only this box’s apps see these, and they see nothing else in your keyring.") : qsTr("Shut: its apps keep their sign-ins in files of their own.") }
            PushButton {
                visible: panel.keyringOn && !panel.askEmpty
                enabled: panel.keys.length > 0
                text: qsTr("Empty…"); fontSize: 12; padding: 10
                onClicked: panel.askEmpty = true
            }
            // "Empty…" asks first: its apps sign in again afterwards
            Column {
                visible: panel.askEmpty
                width: parent.width; spacing: 6
                Note { text: qsTr("Everything its apps kept goes. They ask you to sign in again.") }
                Row {
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); fontSize: 12; padding: 10; onClicked: panel.askEmpty = false }
                    PushButton { text: qsTr("Empty it"); danger: true; fontSize: 12; padding: 10; onClicked: { panel.askEmpty = false; Boxes.emptyKeyring() } }
                }
            }
        }
        // The Calculator for AI tools (0.9.8): the box's AI apps use Zirah's
        // Calculator, outside the box; the ticks set it up in their own settings
        SideRow {
            objectName: "calculatorDoor"
            visible: panel.aiHere
            key: "calculator"; icon: "calc"
            title: qsTr("Calculator for AI tools")
            readonly property var setUp: [["claude", qsTr("Claude")], ["codex", qsTr("Codex")], ["kiro", qsTr("Kiro")]].filter(a => panel.aiApps[a[0]] === true).map(a => a[1])
            note: !panel.calcOn ? qsTr("Off") : setUp.length > 0 ? qsTr("Set up in %1").arg(setUp.join(", ")) : qsTr("Not set up in its apps yet")
            hasSwitch: true; on: panel.calcOn
            onSwitched: (on) => Boxes.setDoor("calculator", on)
            Note { text: qsTr("Sums, units, solving and programs. No internet, no files.") }
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; topPadding: 2; text: qsTr("Set up in the box’s AI apps:"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Column {
                width: parent.width; spacing: 0
                AppTick { objectName: "tickClaude"; appKey: "claude"; label: qsTr("Claude (app and Claude Code)") }
                AppTick { objectName: "tickCodex"; appKey: "codex"; label: qsTr("ChatGPT and Codex") }
                AppTick { objectName: "tickKiro"; appKey: "kiro"; label: qsTr("Kiro") }
            }
            PushButton {
                objectName: "addToApps"
                primary: true
                enabled: panel.changedTicks || (panel.picked === null && ["claude", "codex", "kiro"].some(k => panel.ticked(k)))
                text: qsTr("Add it to the ticked apps"); fontSize: 12; padding: 12
                onClicked: { Boxes.setAiApps({ claude: panel.ticked("claude"), codex: panel.ticked("codex"), kiro: panel.ticked("kiro") }); panel.picked = null }
            }
            Note { text: qsTr("Each app gets the Calculator’s MCP entry and its skill, written into that app’s own settings inside the box. Untick to take them out again.") }
        }

        // ---- what it can reach ----
        Cap { text: qsTr("WHAT IT CAN REACH") }
        SideRow {
            id: reachRow
            first: true
            key: "reach"; icon: "shield"
            readonly property bool probes: panel.devicesOn && panel.hw.computer === true
            title: panel.shared.length === 0 ? qsTr("Only its own home") : qsTr("%n of your folders", "Lockers: folders of the person's a box can reach", panel.shared.length)
            note: [panel.walls.online ? qsTr("online", "Lockers: a box can reach the internet (a short word in a list)") : qsTr("offline", "Lockers: a box can't reach the internet (a short word in a list)"),
                   (panel.walls.devices || 0) > 0 ? qsTr("graphics", "Lockers: a box can use the graphics card (a short word in a list)") : qsTr("no devices", "Lockers: a box can use no devices (a short word in a list)"),
                   probes ? qsTr("probes", "Lockers: probes and serial ports reach the box (a short word in a list)") : qsTr("no probes", "Lockers: no probes or serial ports reach the box (a short word in a list)")].join(" · ")
            Note {
                text: panel.shared.length === 0 ? (!panel.appsBox ? qsTr("Only its own home. A folder of yours opens while a command you typed there runs.") : qsTr("None of your folders: only its own home."))
                                                : qsTr("Your folders: %1.").arg(panel.shared.map(f => f.source + (f.write ? "" : qsTr(" (read only)"))).join(", "))
            }
            Flow {
                width: parent.width
                spacing: 5
                Pill { icon: "globe"; tone: panel.walls.online ? "info" : "none"; text: panel.walls.online ? qsTr("Online, through the firewall") : qsTr("Offline") }
                Pill { icon: "chip"; tone: (panel.walls.devices || 0) > 0 ? "info" : "none"; text: (panel.walls.devices || 0) > 0 ? qsTr("Graphics and devices") : qsTr("No devices") }
                Pill { icon: "usb"; tone: reachRow.probes ? "info" : "none"; text: reachRow.probes ? qsTr("Probes and serial ports") : qsTr("No probes or serial ports") }
                Pill { icon: "lock"; tone: "ok"; text: qsTr("Not your passwords") }
                Pill { icon: "shield"; tone: "ok"; text: qsTr("No admin rights on Zirah") }
            }
            // Your folders it has been in through Zirah Terminal, and the one it's in now
            Text { visible: !panel.appsBox; textFormat: Text.PlainText; topPadding: 4; text: qsTr("What it can open"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Column {
                id: openCol
                visible: !panel.appsBox
                width: parent.width
                Repeater {
                    model: [{ icon: "folder", line: "solid", name: qsTr("Its own home"), text: qsTr("Linux files › %1, always").arg(panel.name) }]
                        // a folder shared with it is open always too
                        .concat(panel.shared.map(f => ({ icon: "folder", line: "solid", name: f.source.split("/").pop(), text: "~/" + f.source + (f.write ? "" : qsTr(" (read only)")) })))
                        .concat((panel.cmds.folders || []).filter(f => !panel.shared.some(s => s.source.split("/").pop() === f.name)).sort((a, b) => (b.open ? 1 : 0) - (a.open ? 1 : 0)).slice(0, 3).map(f => ({
                            icon: "folder", line: f.open ? "dash" : "shut", name: f.name,
                            text: f.open ? (f.now ? qsTr("%1, %2 is running").arg(f.shown).arg(f.now) : qsTr("%1, open now").arg(f.shown)) : qsTr("%1, shut now").arg(f.shown) })))
                        .concat([{ icon: "lock", line: "none", name: qsTr("Everything else of yours"), text: qsTr("Stays shut") }])
                    delegate: Item {
                        id: openRow
                        required property var modelData
                        readonly property bool dim: modelData.line === "none" || modelData.line === "shut"
                        width: openCol.width; height: 38
                        Canvas {
                            property bool upright: false   // (src/language) the folder is on its other side there
                            width: 46; height: parent.height
                            readonly property color ink: Look.mono ? Look.ink : openRow.dim ? Theme.c.muted : panel.litInk
                            onInkChanged: requestPaint()
                            onPaint: {
                                const g = getContext("2d"); g.reset()
                                const kind = openRow.modelData.line
                                if (kind === "none" || kind === "shut") return
                                g.strokeStyle = ink; g.lineWidth = 2.4; g.lineCap = "round"
                                if (kind === "dash") g.setLineDash([1.5, 2.2])
                                g.beginPath(); g.moveTo(24, height / 2); g.lineTo(42, height / 2); g.stroke()
                            }
                        }
                        Tile { anchors.verticalCenter: parent.verticalCenter; size: 20; letter: panel.row.letter || "?"; hue: panel.row.hue || "#64748B"; opacity: openRow.dim ? 0.35 : 1 }
                        PathIcon { x: 48; anchors.verticalCenter: parent.verticalCenter; path: Look.icons[openRow.modelData.icon]; size: 17; lineWidth: 2; color: openRow.dim ? Theme.c.muted : Theme.c.text }
                        Column {
                            x: 74; width: parent.width - 74; anchors.verticalCenter: parent.verticalCenter
                            Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: openRow.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideMiddle; text: openRow.modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
            Note { visible: !panel.appsBox; text: qsTr("A dashed line is open only while a command you typed there runs.") }
        }

        // ---- the box's own switches ----
        Cap { text: qsTr("THIS BOX", "Lockers: a heading over a Linux box's own switches") }
        // Stop when I'm not using it: zirah-box-idle (boxidle.cpp)
        SideRow {
            first: true
            key: "idle"; icon: "clock"
            title: qsTr("Stop when I’m not using it")
            note: panel.stopAfter === 0 ? qsTr("Off") : panel.stopAfter >= 60 ? qsTr("After 1 hour") : qsTr("After %1 min").arg(panel.stopAfter)
            hasSwitch: true; on: panel.stopAfter > 0
            onSwitched: (on) => Boxes.setStopIdle(panel.name, on ? 15 : 0)
            Note { text: panel.idleWords() }
            Segmented {
                visible: panel.stopAfter > 0
                options: [{ value: 5, label: qsTr("5 min") }, { value: 15, label: qsTr("15 min") }, { value: 30, label: qsTr("30 min") }, { value: 60, label: qsTr("1 hour") }]
                current: panel.stopAfter
                itemHeight: 24; fontSize: 11.5
                onPicked: (v) => Boxes.setStopIdle(panel.name, v)
            }
            Note { visible: panel.stopAfter > 0; text: qsTr("Apps, open terminals and servers keep it on, also without a window.") }
        }
        // The Debian apps box and the Fedora box: their apps use the
        // microphone and cameras without asking (the top bar's light shows
        // it); this turns that off for the whole box
        SideRow {
            visible: panel.appsBox
            key: "mic"; icon: "mic"
            readonly property bool changing: Boxes.changingWalls.running === true && Boxes.changingWalls.box === panel.name
            title: qsTr("Microphone and cameras")
            note: changing ? qsTr("Changing the box… its apps restart.") : panel.micOn ? qsTr("Its apps use them") : qsTr("Off")
            hasSwitch: true; on: panel.micOn; switchEnabled: !Boxes.changingWalls.running
            onSwitched: (on) => Boxes.setMicAndCamera(panel.name, on)
            Note { text: panel.micOn ? qsTr("Its apps use them without asking each time; the top bar’s light shows when.") : qsTr("Off: its apps can play sound but can’t listen or see.") }
        }
        // USB and serial devices: the switch, and what is plugged in now
        SideRow {
            key: "usb"; icon: "usb"
            title: qsTr("Probes and serial ports")
            note: panel.hw.asking ? qsTr("Waiting for your answer…")
                : !panel.devicesOn ? qsTr("Off")
                : !panel.hw.computer ? qsTr("Off for this computer")
                : panel.devicesIn > 0 ? qsTr("%n in the box", "Lockers: devices passed into the box now", panel.devicesIn) : qsTr("On")
            hasSwitch: true; on: panel.devicesOn; switchEnabled: !panel.hw.asking
            onSwitched: (on) => Boxes.setDevices(panel.name, on)
            Note {
                text: panel.hw.asking ? qsTr("Waiting for your answer…")
                    : !panel.devicesOn ? qsTr("Off: nothing you plug in reaches this box.")
                    : !panel.hw.computer ? (panel.hw.strict ? qsTr("Hardware access is off for this computer. At Strict, an administrator turns it on.")
                                                            : qsTr("Hardware access is off for this computer."))
                    : qsTr("Probes, JTAG cables, programmers, analysers and USB serial ports go in while plugged in, also later. Never keyboards, mice, security keys, cameras or drives.")
            }
            Link {
                visible: panel.devicesOn && !panel.hw.computer && !panel.hw.asking
                text: qsTr("Turn it on")
                onActivated: Boxes.setDevices(panel.name, true)
            }
            Repeater {
                model: panel.devicesOn && panel.hw.computer ? (panel.hw.devices || []) : []
                delegate: Rectangle {
                    id: dev
                    required property var modelData
                    readonly property bool inBox: (modelData.boxes || []).indexOf(panel.name) >= 0
                    readonly property string kindIcon: ({ serial: "term", cable: "plug", analyser: "sliders", instrument: "sliders" })[modelData.kind] || "chip"
                    width: parent.width; height: Math.max(44, devText.implicitHeight + 14)
                    radius: Look.rowR
                    color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.75)))
                    border.width: 1; border.color: Look.cardBorder
                    Rectangle {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        width: 26; height: 26; radius: Look.square ? 0 : 6
                        color: Look.iconBg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; path: Look.icons[dev.kindIcon]; size: 15; lineWidth: 2.2; color: Theme.c.text }
                    }
                    Column {
                        id: devText
                        x: 42; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 42 - devPill.width - 16
                        Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: dev.modelData.name || dev.modelData.usbId; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; textFormat: Text.PlainText
                            text: (dev.modelData.note || "") !== "" ? dev.modelData.note
                                : dev.inBox ? (dev.modelData.nodes || []).map(n => n.replace(/^\/dev\//, "")).join(" · ")
                                : [dev.modelData.maker, dev.modelData.usbId].filter(x => !!x).join(" · ")
                            color: Theme.c.muted; font.family: dev.inBox && (dev.modelData.note || "") === "" ? Theme.t.monoFont : Theme.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                    Pill {
                        id: devPill
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        tone: dev.inBox ? "ok" : (!dev.modelData.allowed ? "warn" : "none")
                        text: dev.inBox ? qsTr("In the box") : (!dev.modelData.allowed ? qsTr("Waiting for USB control") : (panel.row.running ? qsTr("Not in it") : qsTr("When it starts")))
                    }
                }
            }
            Note {
                visible: panel.devicesOn && panel.hw.computer && (panel.hw.devices || []).length === 0
                text: panel.hw.running === false ? qsTr("Looking for devices…") : qsTr("Nothing of that kind is plugged in. Plug in a probe, a JTAG cable or a USB serial adapter.")
            }
            Text {
                visible: panel.hw.computer === true && !panel.hw.asking
                width: parent.width; wrapMode: Text.Wrap
                text: (panel.hw.strict ? qsTr("On for this computer. At Strict, USB control asks about each device.")
                                       : qsTr("On for this computer: at Standard, known probes and boards are let in without USB control’s question; anything else still asks."))
                      + " " + qsTr("<a href=\"off\">Turn off for every box</a>")
                textFormat: Text.StyledText; linkColor: Look.accent
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                onLinkActivated: Boxes.turnOffHardware()
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
            }
        }
        // Apps that need X11: the box's own X server (zirah-box-x11)
        SideRow {
            id: x11Row
            key: "x11"; icon: "layers"
            readonly property string error: !panel.x11On && Boxes.addingX11.box === panel.name && Boxes.addingX11.error ? Boxes.addingX11.error : ""
            title: qsTr("Apps that need X11")
            note: !Boxes.x11Available ? qsTr("Not in this copy of Zirah")
                : panel.addingX11 ? qsTr("Adding Xwayland to the box…")
                : error !== "" ? error
                : panel.x11On ? qsTr("On") : qsTr("Off")
            hasSwitch: true; on: panel.x11On; switchEnabled: !panel.addingX11 && Boxes.x11Available
            onSwitched: (on) => Boxes.setX11(panel.name, on)
            Note {
                text: !Boxes.x11Available ? qsTr("Not in this copy of Zirah: it has no X server for Linux boxes.")
                    : panel.addingX11 ? qsTr("Adding Xwayland to the box…")
                    : x11Row.error !== "" ? x11Row.error
                    : panel.x11On ? qsTr("KiCad, Vivado’s Java GUI, older Quartus and other X11-only apps open here, each in its own window. Their X server runs inside this box: other boxes and Zirah’s own apps can’t reach it.")
                    : qsTr("Off: apps that only draw with X11 (KiCad, Vivado’s Java GUI, older Quartus) don’t open. Zirah itself has no X11.")
            }
        }
        // Licences tied to this computer: what the box shows as its network ID
        SideRow {
            id: licenceRow
            visible: (panel.row.uses || []).indexOf("licence") >= 0
            key: "licence"; icon: "key"
            readonly property var netId: visible ? Boxes.licenceId() : ({})
            title: qsTr("This computer’s network ID")
            note: (netId.mac || "") + " · " + (netId.hostname || "")
            Note { text: qsTr("Inside it, eth0 has %1 and the box is called %2, as licences tied to this computer expect. Only this box shows them.").arg(licenceRow.netId.mac).arg(licenceRow.netId.hostname) }
        }
    }
}
