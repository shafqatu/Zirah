import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Lockers

// "Doors in its walls" (0.9.7, the board "Doors for Linux boxes"): the three
// ways a box reaches past its walls, each a door with its own switch and what
// went through it lately. Web links out to the person's browser; sign-ins back
// to the app that asked, by a return port open for five minutes at most (the
// strip shows today's) or by the box apps' own kinds of link; and its own
// keyring, which nothing else sees. zirah-box-doors (boxdoors.cpp) keeps the
// doors; Boxes.doors says what it told (boxesdoors.cpp). Under them (0.9.8)
// the Calculator for AI tools: AI apps in the box use Zirah's Calculator,
// outside the box, and the ticks set it up in their own settings (aiapps.h).
Rectangle {
    id: band
    property string name: ""
    property var hero: Look.heroOf("#2563EB")
    readonly property var d: (Boxes.doors.box || "") === name ? Boxes.doors : ({})
    readonly property var links: d.links || ({})
    readonly property var signins: d.signins || ({})
    readonly property var keyring: d.keyring || ({})
    readonly property var calculator: d.calculator || ({})
    readonly property var aiApps: d.aiApps || ({})
    // The ticks as the person changed them (null: as the apps' settings are)
    property var picked: null
    function ticked(k) { return picked !== null && picked[k] !== undefined ? picked[k] === true : aiApps[k] === true }
    function tick(k) { const p = Object.assign({}, picked || {}); p[k] = !ticked(k); picked = p }
    readonly property bool changedTicks: picked !== null && ["claude", "codex", "kiro"].some(k => ticked(k) !== (aiApps[k] === true))
    readonly property color litInk: Look.mono ? Look.ink : (Look.dark ? "#93C5FD" : Look.accent)
    property bool askEmpty: false

    implicitHeight: col.implicitHeight + 28
    height: implicitHeight
    radius: Look.heroR
    border.width: 1; border.color: hero.border
    gradient: Gradient { GradientStop { position: 0; color: band.hero.a } GradientStop { position: 1; color: band.hero.b } }

    Component.onCompleted: Boxes.lookAtDoors()
    onNameChanged: { askEmpty = false; picked = null; Boxes.lookAtDoors() }
    // The page can come before Lockers makes its box the current one, which
    // forgets the doors it knew: ask again then (not 30 s later)
    Connections { target: Boxes; function onCurrentChanged() { if (Boxes.current === band.name) Boxes.lookAtDoors() } }
    // The strip and the times move on while the page is in front
    Timer { interval: 30000; repeat: true; running: band.visible && Qt.application.state === Qt.ApplicationActive; onTriggered: Boxes.lookAtDoors() }

    function when(ms) {
        const at = new Date(ms), now = new Date()
        if (at.toDateString() === now.toDateString()) return Qt.formatTime(at, "HH:mm")
        const y = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)
        if (at.toDateString() === y.toDateString()) return qsTr("yesterday")
        return Qt.formatDate(at, "d MMM")
    }

    // A door in the box's wall: open (a lit edge) or shut, and which way things go
    component DoorArt: Item {
        id: art
        property bool open: true
        property string dir: ""       // out, in, or "" (the keyring's key)
        readonly property color wall: Look.mono ? Look.ink : (Look.classic ? (Look.unix ? "#1F2330" : "#000000") : (Look.dark ? Qt.rgba(1, 1, 1, 0.35) : Look.rgba("#0F172A", 0.25)))
        readonly property color fill: Look.mono ? Look.paper : (Look.classic ? (Look.unix ? "#B4B8C5" : "#DDDDDD") : (Look.dark ? Qt.rgba(1, 1, 1, 0.10) : "#FFFFFF"))
        readonly property color lit: open ? band.litInk : Theme.c.muted
        width: 64; height: 60
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: art.wall; strokeWidth: 1.5; fillColor: art.fill
                PathRectangle { x: 4; y: 6; width: 22; height: 48; radius: Look.square ? 0 : 3 }
            }
            ShapePath {
                strokeColor: art.open ? art.wall : "transparent"; strokeWidth: 1.5
                fillColor: art.open ? (Look.mono ? Look.paper : Look.rgba(band.litInk, 0.25)) : "transparent"
                PathSvg { path: "M26 6 L34 10 L34 50 L26 54 Z" }
            }
            ShapePath {
                strokeColor: "transparent"; fillColor: art.wall
                PathAngleArc { centerX: 21; centerY: 30; radiusX: 1.6; radiusY: 1.6; startAngle: 0; sweepAngle: 360 }
            }
            ShapePath {
                strokeColor: art.dir === "" ? "transparent" : art.lit; strokeWidth: 2.6; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: art.dir === "out" ? "M30 30h22 M46 24l6 6l-6 6" : "M52 30H30 M36 24l-6 6l6 6" }
            }
            ShapePath {
                strokeColor: art.dir === "" ? art.lit : "transparent"; strokeWidth: 2.2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M44 34a4 4 0 1 1 0-8a4 4 0 0 1 0 8z M48 30h9 M54 30v3 M57 30v2" }
            }
        }
    }

    // One door's card: its picture, its name, its switch, and what went through it
    component Door: Rectangle {
        id: door
        property bool on: true
        property string dir: ""
        property string title: ""
        property string sub: ""
        property string doorKey: ""
        default property alias content: inner.data
        readonly property real natural: doorCol.implicitHeight + 24
        width: (doorsRow.width - doorsRow.spacing * 2) / 3
        height: doorsRow.tallest
        radius: Look.ir
        color: Look.cardSolid
        border.width: 1; border.color: Look.cardBorder
        Column {
            id: doorCol
            x: 14; y: 12; width: parent.width - 28
            spacing: 8
            Item {
                width: parent.width; height: 60
                DoorArt { id: pic; open: door.on; dir: door.dir; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.left: pic.right; anchors.leftMargin: 8; anchors.right: sw.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: door.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: door.sub; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Toggle {
                    id: sw
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    checked: door.on; name: door.title
                    onToggled: (on) => Boxes.setDoor(door.doorKey, on)
                }
            }
            Column { id: inner; width: parent.width; spacing: 6 }
        }
        Accessible.role: Accessible.Grouping; Accessible.name: door.title
    }

    component Line: Item {
        property string said: ""
        property string aside: ""
        property string icon: ""
        property bool dotted: true
        width: parent ? parent.width : 0; height: 22
        Rectangle {
            id: dot
            visible: parent.icon === "" && parent.dotted
            width: 7; height: 7; radius: Look.square ? 0 : 3.5
            anchors.verticalCenter: parent.verticalCenter
            color: Look.tone("ok").fill
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
        }
        PathIcon { id: ic; visible: parent.icon !== ""; path: Look.icons[parent.icon] || ""; size: 14; lineWidth: 2; color: band.litInk; anchors.verticalCenter: parent.verticalCenter }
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
        readonly property bool on: band.ticked(appKey)
        width: parent ? parent.width : 0; height: 30
        radius: Look.rowR
        color: tickMouse.containsMouse || appTick.activeFocus ? Look.accentSoft : "transparent"
        activeFocusOnTab: true
        Keys.onSpacePressed: band.tick(appKey)
        Rectangle {
            x: 6; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: Look.square ? 0 : 4
            color: appTick.on ? Look.accentFill : "transparent"
            border.width: appTick.on && !Look.mono ? 0 : 1.5; border.color: Look.mono ? Look.ink : Look.cardBorder
            PathIcon { anchors.centerIn: parent; visible: appTick.on; path: Look.icons.ok; size: 11; lineWidth: 3.5; color: Look.mono ? Look.paper : "#FFFFFF" }
        }
        Text { textFormat: Text.PlainText; x: 32; anchors.verticalCenter: parent.verticalCenter; text: appTick.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        MouseArea { id: tickMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: band.tick(appTick.appKey) }
        Accessible.role: Accessible.CheckBox; Accessible.name: appTick.label; Accessible.checked: appTick.on
        Accessible.onToggleAction: band.tick(appKey); Accessible.onPressAction: band.tick(appKey)
    }

    component Note: Text {
        textFormat: Text.PlainText
        width: parent ? parent.width : 0; wrapMode: Text.Wrap
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
    }

    Column {
        id: col
        x: 16; y: 14; width: parent.width - 32
        spacing: 8
        Row {
            spacing: 8
            Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("DOORS IN ITS WALLS"); color: band.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: newText.implicitWidth + 12; height: newText.implicitHeight + 4
                radius: Look.square ? 0 : 4
                color: Look.mono ? Look.ink : (Look.classic ? Theme.c.accent : Look.rgba(band.litInk, 0.18))
                Text { textFormat: Text.PlainText; id: newText; anchors.centerIn: parent; text: qsTr("NEW", "a label: something new in this version"); color: Look.mono || Look.classic ? "#FFFFFF" : band.litInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
            }
        }
        Row {
            id: doorsRow
            width: parent.width
            spacing: 10
            // (the three as tall as the tallest)
            readonly property real tallest: Math.max(linksDoor.natural, signinsDoor.natural, keyringDoor.natural)

            Door {
                id: linksDoor
                on: band.links.on !== false
                dir: "out"; doorKey: "links"
                title: qsTr("Web links go out")
                sub: band.d.browser ? qsTr("to %1, outside the box").arg(band.d.browser) : qsTr("to your browser, outside the box")
                Repeater {
                    model: (band.links.recent || []).slice(0, 3)
                    delegate: Line { required property var modelData; said: modelData.host; aside: band.when(modelData.at) }
                }
                Note { visible: (band.links.recent || []).length === 0; text: linksDoor.on ? qsTr("None yet. A link from one of its apps opens in your browser.") : "" }
                Note { text: linksDoor.on ? qsTr("Only http and https. Never your files, folders or other kinds of link.") : qsTr("Shut: links from its apps don’t open.") }
            }

            Door {
                id: signinsDoor
                on: band.signins.on !== false
                dir: "in"; doorKey: "signins"
                title: qsTr("Sign-ins come back")
                sub: qsTr("to the app that asked")
                Flow {
                    width: parent.width; spacing: 6
                    visible: (band.signins.schemes || []).length > 0
                    Repeater {
                        model: band.signins.schemes || []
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
                Note { text: signinsDoor.on ? qsTr("A return port opens only after it opened a sign-in page, for 5 minutes at most. Today:") : qsTr("Shut: sign-ins can’t come back to its apps.") }
                // Today, hour by hour: when a return port was open
                Item {
                    visible: signinsDoor.on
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
                        model: (band.signins.today || []).concat((band.signins.open || []).map(o => ({ from: o.until - 5 * 60 * 1000, to: Date.now(), live: true })))
                        delegate: Rectangle {
                            required property var modelData
                            readonly property real from: Math.max(0, (modelData.from - parent.midnight) / parent.day)
                            readonly property real to: Math.min(1, (modelData.to - parent.midnight) / parent.day)
                            x: from * track.width - 2; y: 4
                            width: Math.max(5, (to - from) * track.width); height: 16
                            radius: Look.square ? 0 : 2
                            color: modelData.live ? Look.tone("warn").fill : band.litInk
                        }
                    }
                    Repeater {
                        model: [0, 6, 12, 18, 24]
                        delegate: Text {
                            textFormat: Text.PlainText
                            required property int modelData
                            x: modelData / 24 * track.width - implicitWidth / 2; y: 26
                            text: (modelData < 10 ? "0" : "") + modelData
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5)
                        }
                    }
                }
            }

            Door {
                id: keyringDoor
                on: band.keyring.on !== false
                dir: ""; doorKey: "keyring"
                title: qsTr("Its own keyring")
                sub: qsTr("opened when you log in")
                readonly property var items: band.keyring.items || []
                Repeater {
                    model: keyringDoor.on ? keyringDoor.items.slice(0, 3) : []
                    delegate: Line { required property var modelData; icon: "key"; said: modelData.label || qsTr("(no name)"); aside: modelData.program || "" }
                }
                Note { visible: keyringDoor.on && keyringDoor.items.length > 3; text: qsTr("and %n more", "", keyringDoor.items.length - 3) }
                Note {
                    visible: keyringDoor.on && keyringDoor.items.length === 0
                    text: band.keyring.locked ? qsTr("Your keyring is locked. It opens when you log in.") : qsTr("Nothing kept yet. Its apps keep their sign-ins here.")
                }
                Item {
                    width: parent.width; height: Math.max(emptyNote.implicitHeight, emptyButton.implicitHeight)
                    visible: !band.askEmpty
                    Note {
                        id: emptyNote
                        anchors.left: parent.left; anchors.right: emptyButton.left; anchors.rightMargin: 8
                        text: keyringDoor.on ? qsTr("Only this box’s apps see these, and they see nothing else in your keyring.") : qsTr("Shut: its apps keep their sign-ins in files of their own.")
                    }
                    PushButton {
                        id: emptyButton
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        visible: keyringDoor.on
                        enabled: keyringDoor.items.length > 0
                        text: qsTr("Empty…"); fontSize: 12; padding: 10
                        onClicked: band.askEmpty = true
                    }
                }
                // "Empty…" asks first: its apps sign in again afterwards
                Column {
                    visible: band.askEmpty
                    width: parent.width; spacing: 6
                    Note { text: qsTr("Everything its apps kept goes. They ask you to sign in again.") }
                    Row {
                        spacing: 8
                        PushButton { text: qsTr("Cancel"); fontSize: 12; padding: 10; onClicked: band.askEmpty = false }
                        PushButton { text: qsTr("Empty it"); danger: true; fontSize: 12; padding: 10; onClicked: { band.askEmpty = false; Boxes.emptyKeyring() } }
                    }
                }
            }
        }

        // ---- the Calculator for AI tools (0.9.8) ----
        Rectangle {
            id: calcDoor
            objectName: "calculatorDoor"
            readonly property bool on: band.calculator.on !== false
            width: Math.min(parent.width, 560)
            height: calcCol.implicitHeight + 24
            radius: Look.ir
            color: Look.cardSolid
            border.width: 1; border.color: Look.cardBorder
            Accessible.role: Accessible.Grouping; Accessible.name: calcTitle.text
            Column {
                id: calcCol
                x: 14; y: 12; width: parent.width - 28
                spacing: 8
                Item {
                    width: parent.width; height: Math.max(calcWords.implicitHeight, calcSwitch.height)
                    Column {
                        id: calcWords
                        anchors.left: parent.left; anchors.right: calcSwitch.left; anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { id: calcTitle; textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: qsTr("Calculator for AI tools"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: qsTr("Sums, units, solving and programs. No internet, no files."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Toggle {
                        id: calcSwitch
                        objectName: "calculatorSwitch"
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        checked: calcDoor.on; name: calcTitle.text
                        onToggled: (on) => Boxes.setDoor("calculator", on)
                    }
                }
                Rectangle { width: parent.width; height: 1; color: Look.line }
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: qsTr("Set up in the box’s AI apps:"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Column {
                    width: parent.width; spacing: 0
                    AppTick { objectName: "tickClaude"; appKey: "claude"; label: qsTr("Claude (app and Claude Code)") }
                    AppTick { objectName: "tickCodex"; appKey: "codex"; label: qsTr("ChatGPT and Codex") }
                    AppTick { objectName: "tickKiro"; appKey: "kiro"; label: qsTr("Kiro") }
                }
                PushButton {
                    objectName: "addToApps"
                    primary: true
                    enabled: band.changedTicks || (band.picked === null && ["claude", "codex", "kiro"].some(k => band.ticked(k)))
                    text: qsTr("Add it to the ticked apps"); fontSize: 12; padding: 12
                    onClicked: { Boxes.setAiApps({ claude: band.ticked("claude"), codex: band.ticked("codex"), kiro: band.ticked("kiro") }); band.picked = null }
                }
            }
        }
        Note {
            width: calcDoor.width
            text: qsTr("Each app gets the Calculator’s MCP entry and its skill, written into that app’s own settings inside the box. Untick to take them out again.")
        }
    }
}
