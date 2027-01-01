import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint

// Control Panel › Security Center (designed on the canvas board "Security"):
// what protects this computer now, read from the system. At the top, a shield
// in the state it's in, the level (Standard or Strict, which needs an
// administrator) as two pictures, and the five guards (firewall, app
// firewall, USB, app isolation, disk encryption) each as a tile with its
// state; then the rest of what protects it, each app's answers about going
// online, the USB devices USBGuard knows, and what happened lately. The
// assistant's engine is a guard too (the board AIRecords): its tile, the
// engine drawn in its walls, what was handed to it lately, and its own page,
// the AI log (security/ailog, AiLogView.qml). Throwaway lockers have one too:
// Just this once (security/once, OncePage.qml), reached by its card. So does
// the check for viruses (security/viruses, VirusesPage.qml).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#15803D"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property bool hasService: Security.level !== ""
    readonly property bool allGood: Security.overall.kind === "ok"
    readonly property color heroColor: c.mono ? c.text : allGood ? c.ok : (Security.overall.kind === "warn" ? c.warn : c.muted)
    readonly property var guardKeys: ["firewall", "appfirewall", "usb", "apparmor", "encryption"]
    readonly property var guards: guardKeys.map((k) => Security.items.find((i) => i.key === k)).filter((x) => !!x)
    readonly property var others: Security.items.filter((i) => guardKeys.indexOf(i.key) < 0)
    // The assistant's engine, as a sixth guard
    readonly property var aiStatus: Ai.status || ({})
    readonly property var aiModel: (aiStatus.models || []).find((m) => m.inUse) || null
    readonly property var aiGuard: !Ai.present ? { key: "ai", title: qsTr("Professor’s AI"), value: qsTr("Not set up"), kind: "none", detail: qsTr("Its service isn’t answering.") }
                                 : !Ai.on ? { key: "ai", title: qsTr("Professor’s AI"), value: qsTr("Off"), kind: "none", detail: qsTr("Nothing is running. Off unless you turn it on.") }
                                 : !aiModel ? { key: "ai", title: qsTr("Professor’s AI"), value: qsTr("Not set up"), kind: "none", detail: qsTr("On, but no model yet.") }
                                 : { key: "ai", title: qsTr("Professor’s AI"), value: qsTr("Walled off"), kind: "ok", detail: qsTr("No internet · %1").arg(aiModel.name) }
    readonly property var allGuards: guards.concat([aiGuard])

    // Security Center's own pages: "" (this one), "ailog" or "once" (and --page security/startpassword
    // opens "Set a start-up password" over this one)
    property string view: ""
    property string virusPart: ""            // Viruses' own page: "away", what's locked away
    property string diaryPart: ""            // the diary's: an app, its day, its ways back, the settings
    // (Lending only for the computer's own people: a borrower never sees it, src/lend)
    readonly property var views: Lend.borrower ? ["ailog", "once", "viruses", "diary", "visits"] : ["ailog", "once", "viruses", "diary", "visits", "lending"]
    function show(v) {
        view = v || ""
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    // To one of them through the window's own places, so Back on the title bar
    // comes back here; "Security Center ›" at its top is Back when that's where
    // we came from
    function go(v) {
        const to = v ? "security/" + v : "security"
        if (!host || host.place === to) show(v)
        else if (!v && host.trail.length > 0 && host.trail[host.trail.length - 1] === to) host.back()
        else host.open(to)
    }
    // The place the window says: "ailog", "once", "once/settings", "once/" and a
    // once-locker's id (its row, opened); "…@600" scrolls down that far
    // (pictures of the lower half)
    function follow(place) {
        let sub = place || ""
        const down = sub.match(/@(\d+)$/)
        if (down) sub = sub.slice(0, down.index)
        const at = sub.split("/")
        show(views.indexOf(at[0]) >= 0 ? at[0] : "")
        if (down) { scrollLater.y = parseInt(down[1]); scrollLater.restart() }
        virusPart = at[0] === "viruses" ? at[1] || "" : ""
        diaryPart = at[0] === "diary" ? at.slice(1).join("/") : ""
        if (at[0] === "once" && at[1]) { oncePart.part = at[1]; oncePart.restart() }
        return sub
    }
    onHostChanged: {
        // The professor's card about a disk that opens without a password
        if (host && follow(host.subPage) === "startpassword") Qt.callLater(() => page.diskAction("setpassword"))
    }
    Connections {
        target: page.host || null
        function onSubPageChanged() { if (page.host.page === "security") page.follow(page.host.subPage) }
    }
    Timer {
        id: scrollLater
        property int y: 0
        interval: 500
        onTriggered: {
            let p = page.parent
            while (p && p.contentY === undefined) p = p.parent
            if (p) p.contentY = Math.max(0, Math.min(p.contentHeight - p.height, y))
        }
    }
    Timer { id: oncePart; property string part; interval: 250; onTriggered: if (onceLoader.item) onceLoader.item.showPart(part) }   // once the page is laid out
    // Asked for again while it's open (the window itself goes to the page: Main.qml)
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "security") page.show("")
            // The professor's card about a disk that opens without a password (the shell)
            else if (p === "security/startpassword") { page.show(""); Qt.callLater(() => page.diskAction("setpassword")) }
        }
    }
    // The disk tile's links
    function diskAction(id) {
        if (id === "recoverykey") keyDialog.show()
        else diskDialog.show(id)
    }
    // The level: on a disk the security chip unlocks, Strict adds a PIN at
    // start and Standard takes it away (the dialog asks for it, then the
    // administrator's password once for both); elsewhere just the level
    function chooseLevel(level) {
        DiskKey.refresh()
        const pin = DiskKey.status.hasPin === true
        if (DiskKey.levelHasPin && level === "strict" && !pin) diskDialog.show("strict")
        else if (DiskKey.levelHasPin && level === "standard" && pin) diskDialog.show("standard")
        else Security.setLevel(level)
    }
    function tone(kind) { return c.mono ? c.text : kind === "ok" ? c.ok : (kind === "warn" || kind === "attention") ? c.warn : kind === "bad" ? c.bad : c.muted }

    readonly property var glyphs: ({
        firewall: "M3 5h18v14H3z M3 9.5h18 M3 14h18 M9 5v4.5 M15 5v4.5 M6 9.5V14 M12 9.5V14 M18 9.5V14 M9 14v5 M15 14v5",
        appfirewall: "M4 6h10v12H4z M4 9h10 M14 12h7 M18 9l3 3-3 3",
        usb: "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z",
        apparmor: "M4 7l8-4 8 4v10l-8 4-8-4z M12 11v10 M4 7l8 4 8-4",
        encryption: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3 M12 15v2",
        service: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
        remote: "M3 4h18v12H3z M8 20h8 M12 16v4 M9 10h6 M13 8l2 2-2 2",
        dns: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
        lock: "M3 4h18v12H3z M8 20h8 M12 16v4 M10 9V8a2 2 0 0 1 4 0v1 M9.5 9h5v4h-5z",
        windows: "M3 5h11v9H3z M10 10h11v9H10z",
        secureboot: "M6 4h12v16H6z M9 12l2 2 4-4",
        mac: "M4 5h16v11H4z M2 19h20 M9 9.5h6 M9 12.5h4",
        verified: "M12 3l2.4 1.8 3-.2.8 2.9 2.5 1.7-1 2.8 1 2.8-2.5 1.7-.8 2.9-3-.2L12 21l-2.4-1.8-3 .2-.8-2.9-2.5-1.7 1-2.8-1-2.8 2.5-1.7.8-2.9 3 .2z M9 12l2 2 4-4",
        dev: "M14.7 6.3a4 4 0 0 0-5.4 5.4L3 18v3h3l6.3-6.3a4 4 0 0 0 5.4-5.4l-2.6 2.6-2.4-.6-.6-2.4z",
        ai: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z" })

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "none"        // ok | warn | attention | bad | none
        property bool dot: true
        readonly property color tone: page.tone(kind)
        width: pillRow.implicitWidth + 16; height: 20
        radius: page.c.square ? 0 : 10
        color: page.c.mono ? page.c.bg : Paint.alpha(tone, kind === "none" ? 0.1 : 0.16)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 5
            Rectangle { visible: pill.dot; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: page.c.square ? 0 : 3; color: pill.tone }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
    }
    component CardHead: Item {
        id: head
        property string title
        property string sub
        property string d
        default property alias trailing: headSlot.data
        width: parent ? parent.width : 0; height: 40
        Rectangle {
            id: headIcon
            anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30; radius: page.c.square ? 0 : 8
            color: page.c.mono ? page.c.bg : page.hue.soft
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            Glyph { anchors.centerIn: parent; px: 17; d: head.d; ink: page.hue.ink }
        }
        Column {
            anchors.left: headIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
            anchors.right: headSlot.left; anchors.rightMargin: 10
            Text { text: head.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { visible: head.sub !== ""; width: parent.width; elide: Text.ElideRight; text: head.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Row { id: headSlot; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 6 }
    }
    // A shield, drawn: filled with the state's colour, a tick or a mark in it
    component Shield: Item {
        id: sh
        property color tint
        property string mark: "tick"         // tick | alert | lock
        property real k: width / 24
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                scale: Qt.size(sh.k, sh.k)
                fillColor: page.c.mono ? page.c.bg : Paint.alpha(sh.tint, 0.16)
                strokeColor: sh.tint; strokeWidth: 1.6; joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M12 2.5l8.5 3.2v6.1c0 5-3.6 9-8.5 10-4.9-1-8.5-5-8.5-10V5.7z" }
            }
            ShapePath {
                scale: Qt.size(sh.k, sh.k)
                fillColor: "transparent"
                strokeColor: sh.tint; strokeWidth: 2; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: sh.mark === "alert" ? "M12 8v5 M12 16h.01" : sh.mark === "lock" ? "M9 12h6v5H9z M10 12v-1.5a2 2 0 0 1 4 0V12" : "M8.5 12.2l2.4 2.4 4.6-4.6" }
            }
        }
    }

    Text {
        visible: Security.error !== "" && page.view === ""
        width: parent.width
        wrapMode: Text.Wrap
        text: Security.error
        color: page.c.warn
        font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- The shield, the level, the five guards ---------------------------------------
    PageHero {
        id: hero
        visible: page.view === ""
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 16
            Item {
                id: heroTop
                readonly property bool narrow: width < 600
                width: parent.width
                height: narrow ? Math.max(bigShield.height, heroTexts.implicitHeight) + 14 + levels.height
                               : Math.max(bigShield.height, heroTexts.implicitHeight, levels.height)
                Shield {
                    id: bigShield
                    y: heroTop.narrow ? 0 : (parent.height - height) / 2
                    width: 76; height: 76
                    tint: page.heroColor
                    mark: page.allGood ? (Security.level === "strict" ? "lock" : "tick") : "alert"
                    Accessible.role: Accessible.Graphic
                    Accessible.name: Security.overall.title || ""
                }
                Column {
                    id: heroTexts
                    anchors.left: bigShield.right; anchors.leftMargin: 16
                    anchors.right: heroTop.narrow ? parent.right : levels.left; anchors.rightMargin: heroTop.narrow ? 0 : 16
                    y: heroTop.narrow ? Math.max(0, (bigShield.height - implicitHeight) / 2) : (parent.height - implicitHeight) / 2
                    spacing: 3
                    Text {
                        text: page.hasService ? (Security.level === "strict" ? qsTr("STRICT") : qsTr("STANDARD")) : qsTr("SECURITY")
                        color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: Security.overall.title || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: Security.overall.sub || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                // The level, as two pictures
                Row {
                    id: levels
                    anchors.right: parent.right
                    y: heroTop.narrow ? parent.height - height : (parent.height - height) / 2
                    spacing: 8
                    opacity: page.hasService ? 1 : 0.5
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Security level")
                    Repeater {
                        model: [{ value: "standard", label: qsTr("Standard"), sub: qsTr("Asks when it matters"), mark: "tick" },
                                { value: "strict", label: qsTr("Strict"), sub: qsTr("Everything asks"), mark: "lock" }]
                        delegate: Rectangle {
                            id: lvl
                            required property var modelData
                            readonly property bool on: (Security.level || "standard") === modelData.value
                            width: 108; height: 104
                            radius: page.c.itemRadius
                            color: page.c.mono ? page.c.bg : on ? page.c.card : "transparent"
                            border.width: on ? 2 : 1
                            border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : (lvlMouse.containsMouse && page.hasService ? page.hue.mid : page.hue.line)
                            Shield {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 10
                                width: 34; height: 34
                                tint: page.c.mono ? page.c.text : lvl.on ? page.hue.mid : page.c.muted
                                mark: lvl.modelData.mark
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; y: 50; text: lvl.modelData.label; color: lvl.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { x: 6; y: 67; width: parent.width - 12; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: lvl.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                            MouseArea {
                                id: lvlMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: page.hasService
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: if (lvl.modelData.value !== Security.level) page.chooseLevel(lvl.modelData.value)
                            }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: lvl.modelData.label
                            Accessible.checked: lvl.on
                        }
                    }
                }
            }
            // The five guards
            Grid {
                id: guardGrid
                width: parent.width
                // One row when each tile has room for its name, else rows of three
                columns: width >= page.allGuards.length * 132 - 8 ? page.allGuards.length : 3
                spacing: 8
                // All as tall as the one that needs most: a narrow tile with two links (a disk
                // that opens without a password) has no room for them in the usual height
                property real need: 0
                function measure() {
                    let most = 0
                    for (let i = 0; i < guardTiles.count; ++i) most = Math.max(most, guardTiles.itemAt(i)?.need ?? 0)
                    need = most
                }
                Repeater {
                    id: guardTiles
                    model: page.allGuards
                    delegate: Rectangle {
                        id: guard
                        required property var modelData
                        readonly property color tone: page.tone(modelData.kind)
                        readonly property bool isAi: modelData.key === "ai"
                        readonly property var aiInk: AiPaint.ai(page.t, page.c)
                        // Six to a row: the state goes under the icon
                        readonly property bool compact: width < 136
                        width: (guardGrid.width - (guardGrid.columns - 1) * guardGrid.spacing) / guardGrid.columns
                        height: Math.max(152, guardGrid.need)
                        // With links: two lines of why above them
                        readonly property real need: guardActions.visible ? guardDetail.y + Theme.fs(10.5) * 2.6 + 12 + guardActions.height : 0
                        onNeedChanged: guardGrid.measure()
                        Component.onCompleted: guardGrid.measure()
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: 1
                        border.color: page.c.mono ? page.c.text : modelData.kind === "warn" ? Paint.alpha(page.c.warn, 0.6) : page.hue.line
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.title + ", " + modelData.value + ". " + modelData.detail
                        Rectangle {
                            x: 10; y: 10
                            width: 32; height: 32; radius: page.c.square ? 0 : 16
                            color: page.c.mono ? page.c.bg : guard.isAi ? guard.aiInk.soft : Paint.alpha(guard.tone, 0.15)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Glyph { anchors.centerIn: parent; px: 17; d: page.glyphs[guard.modelData.key] || page.glyphs.service; ink: page.c.mono ? page.c.text : guard.isAi ? guard.aiInk.ink : Paint.mix(guard.tone, page.c.text, 0.2) }
                        }
                        Pill { x: guard.compact ? 10 : parent.width - width - 8; y: guard.compact ? 50 : 16; text: guard.modelData.value; kind: guard.modelData.kind }
                        Text { x: 10; y: guard.compact ? 76 : 50; width: parent.width - 20; elide: Text.ElideRight; text: guard.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            id: guardDetail
                            x: 10; y: guard.compact ? 94 : 68; width: parent.width - 20
                            height: parent.height - y - (guardActions.visible ? guardActions.height + 12 : 8)
                            wrapMode: Text.Wrap; elide: Text.ElideRight
                            text: guard.modelData.detail
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                        // What to do about it (the disk: "Make a recovery key…", "Change PIN…",
                        // "Set up the chip again…")
                        Column {
                            id: guardActions
                            visible: (guard.modelData.actions || []).length > 0
                            x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 9
                            width: parent.width - 20
                            spacing: 3
                            Repeater {
                                model: guard.modelData.actions || []
                                delegate: Text {
                                    id: guardAction
                                    required property var modelData
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    text: modelData.text
                                    color: page.c.mono ? page.c.text : page.c.accent
                                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    font.underline: page.c.mono || actionMouse.containsMouse
                                    Accessible.role: Accessible.Button
                                    Accessible.name: text
                                    Accessible.onPressAction: page.diskAction(modelData.id)
                                    MouseArea { id: actionMouse; anchors.fill: parent; anchors.margins: -2; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.diskAction(guardAction.modelData.id) }
                                }
                            }
                        }
                        // The engine's tile opens AI Assistant
                        MouseArea {
                            visible: guard.isAi
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (page.host) page.host.open("ai")
                        }
                    }
                }
            }
        }
    }

    // ---- Everything else that protects it -------------------------------------------------
    Grid {
        id: tiles
        visible: page.view === ""
        width: parent.width
        columns: width > 900 ? 3 : width > 560 ? 2 : 1
        spacing: 10
        Repeater {
            model: page.others
            delegate: Card {
                id: tile
                required property var modelData
                width: (tiles.width - (tiles.columns - 1) * tiles.spacing) / tiles.columns
                padding: 13
                Item {
                    width: parent.width
                    height: Math.max(tileTexts.implicitHeight, 32)
                    Rectangle {
                        id: tileIcon
                        width: 32; height: 32; radius: page.c.square ? 0 : 8
                        color: page.c.mono ? page.c.bg : Paint.alpha(page.tone(tile.modelData.kind), tile.modelData.kind === "none" ? 0.1 : 0.14)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Glyph { anchors.centerIn: parent; px: 17; d: page.glyphs[tile.modelData.key] || page.glyphs.service; ink: page.c.mono ? page.c.text : Paint.mix(page.tone(tile.modelData.kind), page.c.text, 0.2) }
                    }
                    Column {
                        id: tileTexts
                        anchors.left: tileIcon.right; anchors.leftMargin: 12
                        anchors.right: value.left; anchors.rightMargin: 10
                        spacing: 1
                        opacity: tile.modelData.kind === "none" ? 0.8 : 1
                        Text { width: parent.width; wrapMode: Text.Wrap; text: tile.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: tile.modelData.detail; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        // A way to where it's changed (Remote access › its own page)
                        Text {
                            visible: !!tile.modelData.link
                            topPadding: 2
                            text: tile.modelData.link || ""
                            color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                            font.underline: linkMouse.containsMouse
                            Accessible.role: Accessible.Link
                            Accessible.name: text
                            MouseArea { id: linkMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.open(tile.modelData.page) }
                        }
                    }
                    Pill {
                        id: value
                        anchors.right: parent.right
                        text: tile.modelData.value
                        kind: tile.modelData.kind
                    }
                }
            }
        }
    }

    // Files and links opened in a locker that's thrown away: this week, and the way to its page
    OnceSummary {
        visible: page.view === ""
        width: parent.width
        onOpened: page.go("once")
    }
    // The check with a list of known viruses, when it's asked for
    VirusesSummary {
        visible: page.view === ""
        width: parent.width
        onOpened: page.go("viruses")
    }
    // What every app did in its locker, and the way back to a day before (src/diary)
    DiarySummary {
        visible: page.view === ""
        width: parent.width
        onOpened: page.go("diary")
    }
    // Who helped on this computer, with Help from a friend (src/friend)
    FriendVisitsSummary {
        visible: page.view === ""
        width: parent.width
        onOpened: page.go("visits")
    }
    // Every time this computer was lent (src/lend); a borrower never sees it
    LendingSummary {
        visible: page.view === "" && !Lend.borrower
        width: parent.width
        onOpened: page.go("lending")
    }

    // The assistant's engine in its walls, and what was handed to it lately
    AiSecurity {
        visible: page.view === "" && Ai.present
        width: parent.width
        host: page.host
        onOpenLog: page.go("ailog")
    }

    // Apps and the internet, and USB devices: side by side when there's room
    Grid {
        id: lists
        visible: page.hasService && page.view === ""
        width: parent.width
        columns: width > 900 ? 2 : 1
        spacing: 12
        readonly property real colWidth: (width - (columns - 1) * spacing) / columns

        Card {
            width: lists.colWidth
            padding: 14
            spacing: 6
            CardHead {
                title: qsTr("Apps and the internet")
                sub: Security.level === "strict" ? qsTr("Every app asks once") : qsTr("Apps that came with Zirah are allowed")
                d: page.glyphs.appfirewall
                Pill { visible: Security.apps.length > 0; dot: false; text: String(Security.apps.length) }
            }
            Text {
                visible: Security.apps.length === 0
                width: parent.width; wrapMode: Text.Wrap; topPadding: 6
                text: qsTr("No answers yet. When an app goes online for the first time, it’s listed here with your answer.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: Security.apps
                delegate: Item {
                    id: appRow
                    required property var modelData
                    required property int index
                    readonly property bool builtin: modelData.why === "builtin"
                    width: parent.width
                    height: 48
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Item {
                        id: appTile
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30
                        readonly property bool isApp: (appRow.modelData.kind || "") === "app"
                        // Apps: their icon (Zirah's own illustrated for the theme); programs: their first letter
                        AppIcon {
                            anchors.fill: parent
                            visible: appTile.isApp
                            size: 30
                            appId: appTile.isApp ? appRow.modelData.key.replace(/^app:/, "") : ""
                            icon: appRow.modelData.icon || ""
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: !appTile.isApp
                            radius: page.c.square ? 0 : 7
                            color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.08)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Text { anchors.centerIn: parent; text: (appRow.modelData.name || "?").charAt(0).toUpperCase()
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        }
                    }
                    Column {
                        anchors.left: appTile.right; anchors.leftMargin: 10
                        anchors.right: appAnswer.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        Text { width: parent.width; elide: Text.ElideRight; text: appRow.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            color: appRow.modelData.changed ? page.c.warn : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            text: {
                                const a = appRow.modelData
                                if (a.changed) return qsTr("Changed since you allowed it · asks again")
                                if (a.answer === "sites" || a.answer === "some")
                                    return qsTr("Only some sites: %1").arg(a.sites.map(s => (s.answer === "deny" ? "✕ " : "") + s.host).join(", "))
                                if (appRow.builtin) return qsTr("Came with Zirah")
                                const since = Security.when(a.since)
                                if (a.answer === "deny") return qsTr("Blocked by you") + (since ? " · " + since : "")
                                if (a.answer === "allow") return qsTr("Allowed by you") + (since ? " · " + since : "")
                                if (a.accepts && a.accepts.length) return qsTr("Accepts connections on port %1").arg(a.accepts.map(x => x.port).join(", "))
                                return qsTr("Asks next time")
                            }
                        }
                    }
                    Segmented {
                        id: appAnswer
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        itemHeight: 22; fontSize: 11
                        options: appRow.builtin && Security.level !== "strict"
                                 ? [{ label: qsTr("Allow"), value: "allow" }, { label: qsTr("Block"), value: "deny" }]
                                 : [{ label: qsTr("Allow"), value: "allow" }, { label: qsTr("Block"), value: "deny" }, { label: qsTr("Ask"), value: "ask" }]
                        current: appRow.modelData.answer === "allow" || appRow.modelData.answer === "deny" ? appRow.modelData.answer : ""
                        Accessible.name: appRow.modelData.name
                        onPicked: (v) => Security.setAppRule(appRow.modelData.key, v)
                    }
                }
            }
        }

        Card {
            width: lists.colWidth
            padding: 14
            spacing: 6
            CardHead {
                title: qsTr("USB devices")
                sub: Security.level === "strict" ? qsTr("Every new device asks") : qsTr("Keyboards and network adapters ask")
                d: page.glyphs.usb
                Pill { visible: Security.devices.length > 0; dot: false; text: String(Security.devices.length) }
            }
            Text {
                visible: Security.devices.length === 0
                width: parent.width; wrapMode: Text.Wrap; topPadding: 6
                text: qsTr("No USB devices plugged in or remembered.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: Security.devices
                delegate: Item {
                    id: devRow
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 48
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Rectangle {
                        id: devIcon
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30; radius: page.c.square ? 0 : 7
                        color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.06)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        opacity: devRow.modelData.present ? 1 : 0.6
                        PathIcon {
                            anchors.centerIn: parent
                            size: 18
                            color: page.c.text
                            path: devRow.modelData.kind === "keyboard" ? "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7.5 14h9"
                                : devRow.modelData.kind === "network" ? "M5 3h14v12H5z M9 19h6 M12 15v4"
                                : devRow.modelData.kind === "mouse" ? "M12 3a6 6 0 0 1 6 6v6a6 6 0 0 1-12 0V9a6 6 0 0 1 6-6z M12 7v4"
                                : "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z"
                        }
                    }
                    Column {
                        anchors.left: devIcon.right; anchors.leftMargin: 10
                        anchors.right: devActions.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        Text { width: parent.width; elide: Text.ElideRight; text: devRow.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text { width: parent.width; elide: Text.ElideRight; text: devRow.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Row {
                        id: devActions
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Pill {
                            anchors.verticalCenter: parent.verticalCenter
                            text: devRow.modelData.state === "allow" ? qsTr("Allowed") : qsTr("Blocked")
                            kind: devRow.modelData.state === "allow" ? "ok" : "bad"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            readonly property string act: devRow.modelData.present ? (devRow.modelData.state === "allow" ? (devRow.modelData.remembered ? "forget" : "block") : "allow")
                                                                                   : "forget"
                            text: act === "forget" ? qsTr("Forget") : act === "block" ? qsTr("Block") : qsTr("Allow")
                            color: page.c.accent
                            font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                            MouseArea {
                                anchors.fill: parent; anchors.margins: -6
                                cursorShape: Qt.PointingHandCursor
                                Accessible.role: Accessible.Button
                                Accessible.name: parent.text + " " + devRow.modelData.name
                                onClicked: {
                                    if (parent.act === "forget") Security.forgetDevice(devRow.modelData.ruleId)
                                    else Security.setDevice(devRow.modelData.id, parent.act === "allow")
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Card {
        id: activityCard
        visible: page.hasService && page.view === ""
        width: parent.width
        padding: 14
        spacing: 6
        readonly property var counts: {
            const n = { blocked: 0, allowed: 0, asked: 0 }
            for (const e of Security.activity) if (n[e.kind] !== undefined) ++n[e.kind]
            return n
        }
        CardHead {
            title: qsTr("What it did lately")
            sub: Security.activity.length ? qsTr("The firewall, the questions you answered and USB devices") : ""
            d: "M3 12h4l3-8 4 16 3-8h4"
            Pill { visible: activityCard.counts.blocked > 0; kind: "bad"; text: qsTr("%1 blocked").arg(activityCard.counts.blocked) }
            Pill { visible: activityCard.counts.allowed > 0; kind: "ok"; text: qsTr("%1 allowed").arg(activityCard.counts.allowed) }
            Pill { visible: activityCard.counts.asked > 0; kind: "none"; text: qsTr("%1 asked").arg(activityCard.counts.asked) }
            PushButton { id: monitorButton; implicitHeight: 28; fontSize: 12; text: qsTr("Network Monitor…"); onClicked: ControlPanel.openApp("org.zirah.NetworkMonitor") }
        }
        Text {
            visible: Security.activity.length === 0
            width: parent.width; wrapMode: Text.Wrap; topPadding: 6
            text: qsTr("Nothing yet. What the firewall blocks, the questions you answer and USB devices you allow will be listed here.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Repeater {
            model: Security.activity.slice(0, 8)
            delegate: Item {
                id: evRow
                required property var modelData
                required property int index
                width: parent.width
                height: 34
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: Security.when(evRow.modelData.time); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    Item {
                        width: 76; height: 20
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property bool warn: evRow.modelData.kind === "blocked" || evRow.modelData.kind === "changed" || evRow.modelData.kind === "remote"
                        Pill {
                            dot: false
                            kind: parent.warn ? "bad" : evRow.modelData.kind === "allowed" ? "ok" : "none"
                            text: ({ blocked: qsTr("Blocked"), allowed: qsTr("Allowed"), asked: qsTr("Asked"), changed: qsTr("Changed"), rule: qsTr("Set"),
                                     level: qsTr("Level"), offline: qsTr("Network"), quiet: qsTr("Quiet"), remote: qsTr("Remote") })[evRow.modelData.kind] || evRow.modelData.kind
                        }
                    }
                    Text { width: page.width - 230; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: evRow.modelData.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
    }

    // The AI log, Security Center's own page
    Loader {
        active: page.view === "ailog"
        visible: active
        width: parent.width
        source: "AiLogView.qml"
        onLoaded: { item.page = page; item.host = page.host }
    }
    // Just this once, another
    Loader {
        id: onceLoader
        active: page.view === "once"
        visible: active
        width: parent.width
        source: "OncePage.qml"
        onLoaded: { item.page = page; item.host = page.host }
    }

    // Viruses, a third (and what's locked away, security/viruses/away)
    Loader {
        active: page.view === "viruses"
        visible: active
        width: parent.width
        source: "VirusesPage.qml"
        onLoaded: { item.page = page; item.host = page.host; item.part = Qt.binding(() => page.virusPart) }
    }
    // The diary, a fourth (an app, a day, its ways back, its settings: security/diary/…)
    Loader {
        active: page.view === "diary"
        visible: active
        width: parent.width
        source: "DiaryPage.qml"
        onLoaded: { item.page = page; item.host = page.host; item.part = Qt.binding(() => page.diaryPart) }
    }
    // The visits of friends who helped, a fifth (src/friend)
    Loader {
        active: page.view === "visits"
        visible: active
        width: parent.width
        source: "FriendVisitsPage.qml"
        onLoaded: { item.page = page; item.host = page.host }
    }
    // Lending, a sixth: every time this computer was lent, and Partners' kept desktops (src/lend)
    Loader {
        active: page.view === "lending" && !Lend.borrower
        visible: active
        width: parent.width
        source: "LendingPage.qml"
        onLoaded: { item.page = page; item.host = page.host }
    }

    // A new recovery key (the disk tile's "Make a recovery key…")
    RecoveryKeyDialog { id: keyDialog; host: page.host; onOpenChanged: if (!open) Security.refresh() }
    // The disk's PIN or start-up password, the level with its PIN, the chip set up again
    DiskDialog { id: diskDialog; host: page.host; onOpenChanged: if (!open) { DiskKey.refresh(); Security.refresh() } }
    // Tests only: a dialog open from the start, for its picture
    Component.onCompleted: {
        const t = DiskKey.testDialog
        if (t.startsWith("disk:")) Qt.callLater(() => diskDialog.show(t.substring(5)))
        else if (t === "key") Qt.callLater(() => keyDialog.show())
    }
}
