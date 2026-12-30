import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Doctor

// The check-up (board DoctorMain): the front door with what Zirah already
// knows, the check-up as it goes (a heartbeat drawn in ink, no spinner), and
// what it found: no score, only what is worth your time, most useful first.
DocPage {
    id: page
    readonly property string view: Checkup.running ? "checking" : Checkup.showing ? "results" : "home"
    readonly property bool wide: innerWidth > 760
    title: view === "checking" ? qsTr("Checking… %1").arg(Checkup.left)
         : view === "results" ? resultsTitle()
         : qsTr("Check-up")
    text: view === "checking" ? qsTr("You can go on working. The check-up only reads: nothing changes until you say so.")
        : view === "results" ? resultsText()
        : ""
    move: view === "checking" ? "reads" : view === "results" ? (Checkup.worthCount === 0 ? "happy" : "idea") : "hello"
    // The front door has a head of its own, with the doctor big
    showHead: view !== "home"
    back: view === "results" ? "checkup" : ""
    backLabel: qsTr("Check-up")
    onBackClicked: Checkup.showing = false
    tools: [
        PushButton {
            visible: page.view === "results"
            text: qsTr("Share with a friend…")
            icon: DoctorLook.icons.friend
            property string command: "share"
            onClicked: Doctor.shareWithFriend()
        },
        PushButton {
            id: againButton
            visible: page.view === "results"
            text: qsTr("Check again")
            icon: DoctorLook.icons.refresh
            onClicked: Checkup.start()
            HoverHandler { id: againHover }
            HoverTip { target: againButton; hovered: againHover.hovered; text: qsTr("Check again") + " (F5)" }
        }
    ]

    function resultsTitle() {
        const n = Checkup.worthCount
        if (n === 0) return qsTr("Nothing needs your time")
        if (n === 1) return qsTr("1 thing is worth a look")
        return qsTr("%n things are worth a look", "", n)
    }
    function resultsText() {
        const fine = Checkup.fine.length
        // (nothing fine and nothing left to look at: what it found was put off with "Later";
        // a check-up that looked at nothing isn't kept, but one kept before 0.9.12 may be)
        let words = Checkup.worthCount === 0 ? (fine === 1 ? qsTr("The one thing it looked at is fine.")
                                                : fine > 1 ? qsTr("All %n things it looked at are fine.", "", fine)
                                                : Checkup.laterCount > 0 ? qsTr("Everything it found is put off for later.")
                                                : qsTr("Nothing could be looked at this time."))
                  : (fine === 1 ? qsTr("1 other is fine. There is no score: only what is worth your time, most useful first.")
                   : fine > 1 ? qsTr("%n others are fine. There is no score: only what is worth your time, most useful first.", "", fine)
                   : qsTr("There is no score: only what is worth your time, most useful first."))
        if (Checkup.stopped) words = qsTr("The check-up was stopped: this is what it found before that.") + " " + words
        if (Checkup.lastWhen > 0 && Doctor.day(Checkup.lastWhen) !== qsTr("Today"))
            words = qsTr("From the check-up of %1.").arg(Doctor.day(Checkup.lastWhen)) + " " + words
        return words
    }

    // The tiles' numbers: read when the page opens; Speed's lines only while it shows
    readonly property var parts: [SpeedCheck, SpaceCheck, SafetyCheck, HealthCheck, RepairCheck, NetCheck]
    function refreshAll() { for (const p of parts) p.refreshGlance() }
    Component.onCompleted: { refreshAll(); SpeedCheck.watch(watching, page) }
    onViewChanged: { page.toTop(); if (view === "home") refreshAll() }
    readonly property bool watching: view === "home" && page.visible && Window.window && Window.window.visibility !== Window.Minimized
    onWatchingChanged: SpeedCheck.watch(watching, page)
    Component.onDestruction: SpeedCheck.watch(false, page)

    // ---- small pieces ----
    // A tone's words in a soft pill: "Worth a look", "Fine"
    component Pill: Rectangle {
        id: pill
        property string tone: "ok"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 22
        radius: DoctorLook.pillR
        color: tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Row {
            anchors.centerIn: parent
            spacing: 5
            Rectangle { width: 6; height: 6; radius: DoctorLook.square ? 0 : 3; color: pill.tn.fill; anchors.verticalCenter: parent.verticalCenter }
            Text { id: pillText; text: pill.text; color: pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
        }
    }
    // A coloured dot and a few words
    component Mini: Row {
        property string tone: "ok"
        property string text: ""
        spacing: 6
        Rectangle { width: 7; height: 7; radius: DoctorLook.square ? 0 : 3.5; color: DoctorLook.dotFill(parent.tone); border.width: DoctorLook.dotRing(parent.tone); border.color: DoctorLook.ink; anchors.verticalCenter: parent.verticalCenter }
        Text { text: parent.text; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); elide: Text.ElideRight; width: Math.min(implicitWidth, parent.width > 0 ? parent.width - 13 : implicitWidth) }
    }
    component TextLink: Text {
        signal activated()
        color: DoctorLook.accent
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        font.underline: linkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        activeFocusOnTab: true
        Keys.onReturnPressed: activated()
        MouseArea { id: linkMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.activated() }
    }

    // A tile on the front door: an area's picture from what the system already says
    component Tile: Rectangle {
        id: tile
        property string area: ""
        property string title: ""
        property string page: ""
        property var glance: ({})
        default property alias picture: pic.data
        readonly property bool known: glance && glance.tone !== undefined
        height: 196
        radius: DoctorLook.cardR
        color: DoctorLook.card
        border.width: 1; border.color: DoctorLook.cardBorder
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: title + ": " + (known ? glance.toneText + ". " + glance.foot : qsTr("Reading…"))
        Keys.onReturnPressed: Doctor.go(page)
        Keys.onSpacePressed: Doctor.go(page)
        Rectangle { visible: tile.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: tile.radius + 3; color: "transparent"; border.width: 2; border.color: DoctorLook.accent }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Doctor.go(tile.page) }
        Column {
            x: 14; y: 14; width: parent.width - 28
            spacing: 10
            Row {
                spacing: 10
                AreaIcon { area: tile.area; size: 30 }
                Text { anchors.verticalCenter: parent.verticalCenter; text: tile.title; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            }
            Item {
                id: pic
                width: parent.width; height: 70
            }
            Text {
                width: parent.width; height: 30
                text: tile.known ? tile.glance.foot || "" : qsTr("Reading…")
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Rectangle { x: 14; width: parent.width - 28; y: parent.height - 38; height: 1; color: DoctorLook.line }
        Pill {
            x: 14; y: parent.height - 30
            visible: tile.known
            tone: tile.known ? tile.glance.tone : "none"
            text: tile.known ? tile.glance.toneText : ""
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 14; y: parent.height - 27
            spacing: 4
            Text { text: qsTr("Open"); color: DoctorLook.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            PathIcon { size: 13; path: DoctorLook.icons.arrow; color: DoctorLook.accent; anchors.verticalCenter: parent.verticalCenter }
        }
    }

    // ================= the front door =================
    Rectangle {
        id: hero
        visible: page.view === "home"
        width: page.innerWidth
        height: Math.max(236, heroText.height + 48)
        radius: DoctorLook.cardR
        color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.wash
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.doc.line
        clip: true
        readonly property bool roomy: width > 620
        Rectangle {
            visible: hero.roomy
            x: 22; y: 22; width: 214; height: 214
            radius: DoctorLook.square ? 0 : 107
            color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.soft
            border.width: DoctorLook.mono ? 1 : 0; border.color: DoctorLook.ink
        }
        ProfessorCorner {
            visible: hero.roomy
            x: 12; y: hero.height - height + 4
            size: 236
            move: "hello"
        }
        Column {
            id: heroText
            x: hero.roomy ? 262 : 24; y: 24
            width: hero.width - x - 28
            spacing: 10
            Text {
                text: qsTr("CHECK-UP")
                color: DoctorLook.hues.doc.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; font.letterSpacing: 0.8
            }
            Text {
                width: parent.width
                text: qsTr("Let’s see how this computer is doing")
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: Math.min(parent.width, 500)
                text: qsTr("A check-up looks at speed, space, safety, disks, updates and the internet. It takes a minute or two and changes nothing by itself: you decide what happens after.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); lineHeight: 1.15
            }
            Flow {
                width: parent.width
                spacing: 10
                PushButton {
                    id: startButton
                    primary: true
                    text: qsTr("Start the check-up")
                    icon: DoctorLook.icons.steth
                    property string command: "checkUp"
                    onClicked: Checkup.start()
                    HoverHandler { id: startHover }
                    HoverTip { target: startButton; hovered: startHover.hovered; text: qsTr("Start the check-up") + " (F5)" }
                }
                PushButton {
                    text: qsTr("Only look at space")
                    onClicked: { Doctor.go("space"); SpaceCheck.checkUp() }
                }
            }
            Flow {
                width: parent.width
                spacing: 14
                Row {
                    spacing: 6
                    PathIcon { size: 13; path: DoctorLook.icons.clock; color: DoctorLook.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: Checkup.hasResults ? qsTr("Last check-up: %1").arg(Checkup.lastLine) : qsTr("No check-up yet")
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    TextLink { visible: Checkup.hasResults; text: qsTr("See what it found"); onActivated: Checkup.showing = true }
                }
                Row {
                    spacing: 6
                    PathIcon { size: 13; path: DoctorLook.icons.calendar; color: DoctorLook.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: Monthly.on ? qsTr("Monthly check-up: on, next %1").arg(Monthly.next) : qsTr("Monthly check-up: off")
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    TextLink { text: Monthly.on ? qsTr("Change") : qsTr("Turn on"); onActivated: Doctor.go("monthly") }
                }
            }
        }
    }

    Row {
        visible: page.view === "home"
        width: page.innerWidth
        spacing: 10
        Text { text: qsTr("What Zirah already knows"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
        Text {
            anchors.baseline: parent.children[0].baseline
            width: parent.width - parent.children[0].width - 10
            elide: Text.ElideRight
            text: qsTr("Read from the system just now. Nothing has been scanned yet.")
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    Grid {
        id: tiles
        visible: page.view === "home"
        width: page.innerWidth
        columns: page.innerWidth > 860 ? 3 : 2
        spacing: 12
        readonly property real tileWidth: (width - (columns - 1) * spacing) / columns

        // Speed: the processor and memory, the last minute
        Tile {
            width: tiles.tileWidth
            area: "speed"; title: qsTr("Speed"); page: "speed"
            glance: SpeedCheck.glance
            Column {
                width: parent.width
                spacing: 6
                Item {
                    width: parent.width; height: 48
                    SparkLine {
                        anchors.fill: parent
                        values: SpeedCheck.glance.cpu || []
                        color: DoctorLook.hues.speed.fill
                        wash: DoctorLook.hues.speed.wash
                    }
                    SparkLine {
                        anchors.fill: parent
                        values: SpeedCheck.glance.mem || []
                        color: DoctorLook.hues.space.fill
                        dashed: true
                    }
                }
                Row {
                    spacing: 12
                    Row {
                        spacing: 5
                        Rectangle { width: 10; height: 2; color: DoctorLook.hues.speed.fill; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: qsTr("Processor %1%").arg(SpeedCheck.glance.cpuNow ?? "–"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        spacing: 5
                        Row { spacing: 2; anchors.verticalCenter: parent.verticalCenter; Repeater { model: 3; Rectangle { width: 2; height: 2; color: DoctorLook.hues.space.fill } } }
                        Text { text: qsTr("Memory %1%").arg(SpeedCheck.glance.memNow ?? "–"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
        // Space: what fills the disk, and what can go (hatched)
        Tile {
            width: tiles.tileWidth
            area: "space"; title: qsTr("Space", "room on the disk"); page: "space"
            glance: SpaceCheck.glance
            Column {
                width: parent.width
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                BarTrack {
                    width: parent.width
                    thickness: 16
                    readonly property var kinds: ({ system: "updates", apps: "disk", files: "space", lockers: "safety", other: "doc" })
                    parts: (SpaceCheck.glance.segments || []).map(s => ({ value: s.share, hatched: s.kind === "cango",
                                                                           color: DoctorLook.hues[kinds[s.kind] || "doc"].fill }))
                    value: (SpaceCheck.glance.percent || 0) / 100
                }
                Item {
                    width: parent.width; height: 16
                    Text { text: SpaceCheck.glance.percent !== undefined ? qsTr("%1% full").arg(SpaceCheck.glance.percent) : ""; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text {
                        anchors.right: parent.right
                        // (free of total is the foot line below; after a look, what can go)
                        text: SpaceCheck.glance.canGoText ? qsTr("%1 can go").arg(SpaceCheck.glance.canGoText) : ""
                        color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
        // Safety: the real settings, each with its dot
        Tile {
            width: tiles.tileWidth
            area: "safety"; title: qsTr("Safety"); page: "safety"
            glance: SafetyCheck.glance
            Grid {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                columns: 2
                rowSpacing: 5; columnSpacing: 10
                Repeater {
                    model: SafetyCheck.glance.items || []
                    delegate: Mini {
                        required property var modelData
                        width: (parent.width - 10) / 2
                        tone: modelData.tone
                        text: modelData.name
                    }
                }
            }
        }
        // Disk & battery: how worn the disk is, how much the battery holds
        Tile {
            width: tiles.tileWidth
            area: "disk"; title: qsTr("Disk & battery"); page: "health"
            glance: HealthCheck.glance
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 4
                Repeater {
                    model: HealthCheck.glance.rows || []
                    delegate: Column {
                        required property var modelData
                        width: parent.width
                        spacing: 3
                        Item {
                            width: parent.width; height: 16
                            Text { text: modelData.name; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Text { anchors.right: parent.right; text: modelData.text; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                        }
                        BarTrack { width: parent.width; thickness: 6; value: modelData.value; fill: DoctorLook.hues.disk.fill }
                    }
                }
            }
        }
        // Updates & backup: the version and its seal, the last backup, crashes
        Tile {
            width: tiles.tileWidth
            area: "updates"; title: qsTr("Updates & backup"); page: "repair"
            glance: RepairCheck.glance
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 6
                Repeater {
                    model: RepairCheck.glance.lines || []
                    delegate: Mini {
                        required property var modelData
                        width: parent.width
                        tone: modelData.tone
                        text: modelData.text
                    }
                }
            }
        }
        // Internet & sound: the chain from this computer to the internet
        Tile {
            width: tiles.tileWidth
            area: "net"; title: qsTr("Internet & sound"); page: "net"
            glance: NetCheck.glance
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 8
                Row {
                    id: chain
                    width: parent.width
                    readonly property var links: NetCheck.glance.chain || []
                    readonly property real gapWidth: links.length > 1 ? (width - links.length * 30) / (links.length - 1) : 0
                    Repeater {
                        model: chain.links
                        delegate: Row {
                            required property var modelData
                            required property int index
                            Rectangle {
                                width: 30; height: 30
                                radius: DoctorLook.square ? 0 : 15
                                color: modelData.ok ? DoctorLook.hues.net.soft : DoctorLook.tone("bad").soft
                                border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
                                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.net.line
                                PathIcon { anchors.centerIn: parent; size: 16; path: DoctorLook.icons[modelData.icon] || ""; color: modelData.ok ? DoctorLook.hues.net.ink : DoctorLook.tone("bad").ink }
                            }
                            Rectangle {
                                visible: index < chain.links.length - 1
                                width: chain.gapWidth; height: 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: modelData.ok && chain.links[index + 1] && chain.links[index + 1].ok ? DoctorLook.tone("ok").fill : DoctorLook.tone("none").fill
                            }
                        }
                    }
                }
                Text {
                    width: parent.width
                    text: NetCheck.glance.line || ""
                    elide: Text.ElideRight
                    color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // ================= the check-up as it goes =================
    Item {
        id: beat
        visible: page.view === "checking"
        width: Math.min(page.innerWidth, 420); height: 58
        Accessible.role: Accessible.ProgressBar
        Accessible.name: qsTr("A heartbeat line, %1% drawn").arg(Math.round(Checkup.progress * 100))
        // One beat each 80 pixels: flat, a small rise, the spike, back
        readonly property var points: {
            const out = []
            const h = height / 58
            for (let x = 0; x <= width; x += 80) {
                const d = [[0, 30], [40, 30], [48, 30], [54, 18], [60, 42], [66, 8], [72, 50], [78, 30]]
                for (const p of d) if (x + p[0] <= width) out.push(Qt.point(x + p[0], p[1] * h))
            }
            out.push(Qt.point(width, 30 * h))
            return out
        }
        readonly property real drawn: Math.max(0.04, Checkup.progress) * width
        Shape {
            anchors.fill: parent
            opacity: 0.6
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: DoctorLook.muted; strokeWidth: 2; fillColor: "transparent"
                strokeStyle: ShapePath.DashLine; dashPattern: [1, 2.5]; capStyle: ShapePath.RoundCap
                startX: 0; startY: beat.points.length ? beat.points[0].y : 0
                PathPolyline { path: beat.points }
            }
        }
        Item {
            width: beat.drawn; height: parent.height
            clip: true
            Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
            Shape {
                width: beat.width; height: beat.height
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: DoctorLook.hues.doc.fill; strokeWidth: 3; fillColor: "transparent"
                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    startX: 0; startY: beat.points.length ? beat.points[0].y : 0
                    PathPolyline { path: beat.points }
                }
            }
        }
        Rectangle {
            x: beat.drawn - 5; y: 30 * beat.height / 58 - 5
            width: 10; height: 10; radius: DoctorLook.square ? 0 : 5
            color: DoctorLook.hues.doc.fill
            Behavior on x { enabled: !Theme.reduceMotion; NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
            SequentialAnimation on scale {
                running: page.view === "checking" && !Theme.reduceMotion
                loops: Animation.Infinite
                NumberAnimation { from: 1; to: 1.5; duration: 380; easing.type: Easing.OutQuad }
                NumberAnimation { from: 1.5; to: 1; duration: 520; easing.type: Easing.InQuad }
                PauseAnimation { duration: 300 }
            }
        }
    }

    Column {
        visible: page.view === "checking"
        width: page.innerWidth
        Repeater {
            model: Checkup.steps
            delegate: Item {
                id: row
                required property var modelData
                readonly property string step: modelData.state
                width: parent.width; height: 46
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.label + ": " + (state === "done" ? modelData.result : state === "now" ? qsTr("looking now") : qsTr("waiting"))
                Item {
                    id: lead
                    x: 4; anchors.verticalCenter: parent.verticalCenter
                    width: 22; height: 22
                    StatusIcon { visible: row.step === "done" || row.step === "now"; tone: row.step === "now" ? "now" : row.modelData.tone; size: 22 }
                    // Waiting: a dashed ring
                    Shape {
                        visible: row.step === "wait" || row.step === "skipped"
                        anchors.fill: parent
                        opacity: 0.7
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: DoctorLook.muted; strokeWidth: 1.5; fillColor: "transparent"
                            strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                            PathAngleArc { centerX: 11; centerY: 11; radiusX: 10; radiusY: 10; startAngle: 0; sweepAngle: 360 }
                        }
                    }
                }
                Column {
                    anchors.left: lead.right; anchors.leftMargin: 12
                    anchors.right: right.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: row.modelData.label
                        color: row.step === "wait" ? DoctorLook.muted : DoctorLook.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: row.step === "now" ? Font.Bold : Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: row.modelData.detail
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Item {
                    id: right
                    anchors.right: parent.right; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: row.step === "now" ? 160 : resultText.implicitWidth
                    height: 20
                    Text {
                        id: resultText
                        visible: row.step === "done"
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.result
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    BarTrack {
                        visible: row.step === "now" && row.modelData.fraction >= 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 160; thickness: 6
                        value: row.modelData.fraction
                        fill: DoctorLook.accent
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: DoctorLook.line }
            }
        }
    }

    Row {
        visible: page.view === "checking"
        spacing: 12
        PushButton { text: qsTr("Stop"); property string command: "stopCheckUp"; onClicked: Checkup.stop() }
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Stopping keeps what was found so far."); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
    }

    // ================= what it found =================
    // One thing worth a look: its area's colour, what it is, one plain fix
    component FindingCard: DocCard {
        id: card
        property var finding: ({})
        readonly property var acts: finding.actions || []
        readonly property bool putOff: finding.tone === "warn" || finding.tone === "bad"
        padding: 16
        Accessible.role: Accessible.Grouping
        Accessible.name: finding.title || ""
        Item {
            width: parent.width
            height: Math.max(38, body.height)
            AreaIcon { id: mark; area: card.finding.area || ""; size: 38 }
            Column {
                id: body
                anchors.left: mark.right; anchors.leftMargin: 14
                anchors.right: parent.right
                spacing: 6
                Item {
                    width: parent.width
                    height: Math.max(titleText.height, 22)
                    Text {
                        id: titleText
                        width: parent.width - pill.width - 10
                        text: card.finding.title || ""
                        wrapMode: Text.Wrap
                        color: DoctorLook.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    }
                    Pill {
                        id: pill
                        anchors.right: parent.right
                        tone: card.finding.tone || "info"
                        text: ({ warn: qsTr("Worth a look"), info: qsTr("Good to know"), bad: qsTr("Do it today") })[card.finding.tone] || ""
                    }
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: card.finding.text || ""
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
                }
                Column {
                    visible: !!card.finding.vis && card.finding.vis.kind === "bar"
                    width: Math.min(parent.width, 420)
                    spacing: 4
                    BarTrack { width: parent.width; thickness: 8; value: card.finding.vis ? card.finding.vis.value : 0; fill: DoctorLook.hue(card.finding.area || "").fill }
                    Item {
                        width: parent.width; height: 15
                        Text { text: card.finding.vis ? card.finding.vis.left || "" : ""; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { anchors.right: parent.right; text: card.finding.vis ? card.finding.vis.right || "" : ""; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    topPadding: 4
                    Repeater {
                        model: card.acts
                        delegate: PushButton {
                            required property var modelData
                            primary: modelData.primary === true
                            text: modelData.label
                            onClicked: Doctor.run(modelData.id)
                        }
                    }
                    PushButton {
                        visible: card.putOff
                        text: qsTr("Later")
                        onClicked: Checkup.later(card.finding.id)
                    }
                }
            }
        }
    }

    readonly property var mainFindings: Checkup.findings.filter(f => f.tone !== "info")
    readonly property var smallFindings: Checkup.findings.filter(f => f.tone === "info")

    Column {
        visible: page.view === "results"
        width: page.innerWidth
        spacing: 10
        Repeater {
            model: page.mainFindings
            delegate: FindingCard { required property var modelData; finding: modelData; width: parent.width }
        }
        Grid {
            width: parent.width
            columns: page.wide ? 2 : 1
            spacing: 10
            Repeater {
                model: page.smallFindings
                delegate: FindingCard {
                    required property var modelData
                    finding: modelData
                    width: page.wide ? (parent.width - 10) / 2 : parent.width
                }
            }
        }
    }

    // Fine as they are: folded away, a tick each
    Column {
        id: fineList
        visible: page.view === "results" && Checkup.fine.length > 0
        width: page.innerWidth
        spacing: 8
        property bool open: Checkup.worthCount === 0
        Row {
            spacing: 6
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Fine as they are (%1)").arg(Checkup.fine.length)
            Keys.onReturnPressed: fineList.open = !fineList.open
            Keys.onSpacePressed: fineList.open = !fineList.open
            PathIcon { size: 15; path: fineList.open ? DoctorLook.icons.down : DoctorLook.icons.arrow; color: DoctorLook.text; anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: qsTr("Fine as they are (%1)").arg(Checkup.fine.length)
                color: DoctorLook.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: fineList.open = !fineList.open }
            }
        }
        Flow {
            visible: fineList.open
            width: parent.width
            spacing: 6
            Repeater {
                model: Checkup.fine
                delegate: Rectangle {
                    required property var modelData
                    height: 24
                    width: fineRow.implicitWidth + 18
                    radius: DoctorLook.square ? 0 : Theme.c.chipRadius
                    color: DoctorLook.tone("ok").soft
                    border.width: DoctorLook.mono ? 1 : 0; border.color: DoctorLook.ink
                    Row {
                        id: fineRow
                        anchors.centerIn: parent
                        spacing: 6
                        PathIcon { size: 12; lineWidth: 3; path: DoctorLook.icons.check; color: DoctorLook.tone("ok").ink; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: modelData.text; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }
    }
}
