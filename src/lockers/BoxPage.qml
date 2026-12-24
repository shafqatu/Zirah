import QtQuick
import Zirah.Ui
import Zirah.Lockers

// One Linux box: how many commands it has for Zirah Terminal and which it was
// chosen for (commands.cpp), its apps (each on the dock and in search, or not,
// with a badge naming the box), adding software from its own Linux (Find lists
// all it has for the words, however long that is), where its files are, its USB and serial devices (the
// switch, and what is plugged in and passed). "Terminal in it" opens a shell
// inside it in Zirah Terminal.
Item {
    id: page
    property string name: ""
    readonly property var row: Lockers.totals.all >= 0 ? Lockers.item(name) : ({})
    readonly property var hero: Look.heroOf(row.hue || "#E95420")
    readonly property var uses: []
    readonly property var hw: Boxes.hardware
    readonly property bool devicesOn: (hw.switches || []).indexOf(name) >= 0
    // "Stop when I'm not using it": its minutes (0: off), and what its agent sees
    readonly property int stopAfter: (Boxes.idle.minutes || {})[name] || 0
    readonly property var use: (Boxes.idle.boxes || {})[name] || null
    // An Installer's box: its commands are in Terminal already, and no folder opens to it
    readonly property bool appsBox: (row.appsBox || "") !== ""
    property int looked: 0                  // counts up, so that "is running" follows what runs
    // (asked in a condition, not on a line of its own: the QML compiler leaves such a line out)
    readonly property var cmds: looked >= 0 && BoxCommands.total >= 0 ? BoxCommands.of(name) : ({})
    readonly property var clash: BoxCommands.total >= 0 ? BoxCommands.clash(name) : ({})
    Timer { interval: 3000; repeat: true; running: page.visible && !page.appsBox && page.row.running === true && Qt.application.state === Qt.ApplicationActive; onTriggered: page.looked++ }

    // From far down a long list of packages, what an install says and asks would be out of sight
    property string clashSeen: ""
    onClashChanged: {
        const now = clash.command || ""
        if (now !== "" && now !== clashSeen) Qt.callLater(page.showIt, clashCard)
        clashSeen = now
    }
    readonly property bool installing: Boxes.installing.running === true && Boxes.installing.box === name
    onInstallingChanged: if (installing) Qt.callLater(page.showIt, logCard)
    function showIt(card) {
        leftCol.forceLayout()
        const end = card.y + card.height + 8 - leftFlick.height
        if (card.visible && end > leftFlick.contentY) leftFlick.contentY = Math.min(end, Math.max(0, leftCol.implicitHeight - leftFlick.height))
        else if (card.visible && card.y - 8 < leftFlick.contentY) leftFlick.contentY = Math.max(0, card.y - 8)
    }
    // What it finds gets the room: the field goes to the top, the list under it
    property bool asked: false
    function find() { asked = true; Boxes.findPackages(pkgField.text) }
    // Edit › Find Software in the Box (and the Find button): the words typed, or the field to type them in
    function findSoftware() { if (pkgField.text.trim() !== "") find(); else pkgField.input.forceActiveFocus() }
    readonly property bool foundSome: asked && !Boxes.finding && Boxes.foundCount > 0
    onFoundSomeChanged: if (foundSome) Qt.callLater(() => {
        asked = false
        leftCol.forceLayout()
        leftFlick.contentY = Math.max(0, Math.min(addHead.y, leftCol.implicitHeight - leftFlick.height))
    })
    // (come back to from another page: what was looked for is still listed)
    function words() { pkgField.text = Boxes.foundFor; narrow.text = Boxes.foundFilter }
    Component.onCompleted: words()
    // (straight from one box to another: what was typed for the first isn't the second's)
    Connections { target: Boxes; function onCurrentChanged() { page.asked = false; page.words(); leftFlick.contentY = 0 } }

    // Its words follow what opens and closes while the page is in front
    Timer {
        interval: 4000; repeat: true; triggeredOnStart: true
        running: page.visible && page.stopAfter > 0 && page.row.running === true && Qt.application.state === Qt.ApplicationActive
        onTriggered: Boxes.lookIdle()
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

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        showTile: true; box: true; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"
        title: page.name
        sub: qsTr("%1 · Linux box · %2").arg(page.row.system || page.row.image || "").arg(page.row.running ? qsTr("running for %1").arg(page.row.since) : qsTr("stopped"))
        PushButton { text: qsTr("Terminal in it"); readonly property string command: "terminal"; onClicked: win.run(command) }
        PushButton { text: qsTr("Diary"); readonly property string command: "diary"; onClicked: win.run(command) }
        PushButton { text: page.row.running ? qsTr("Stop") : qsTr("Start"); readonly property string command: page.row.running ? "stop" : "start"; onClicked: win.run(command) }
        PushButton { text: qsTr("Remove…"); danger: true; readonly property string command: "remove"; onClicked: win.run(command) }
    }

    // Tabs: its apps (and the rest of the page), its copies in Zirah Backup
    Item {
        id: tabs
        anchors.top: head.bottom; anchors.topMargin: 10
        x: 18; width: parent.width - 36; height: 32
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
        Row {
            height: parent.height
            spacing: 4
            Repeater {
                model: [["overview", qsTr("Apps")], ["copies", qsTr("Copies", "Lockers: the saved copies (backups) of a locker")]]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: win.tab === modelData[0] || (modelData[0] === "overview" && win.tab !== "copies")
                    readonly property string command: win.tabIds[modelData[0]]
                    width: tabText.implicitWidth + 24; height: parent.height
                    Text {
                        id: tabText
                        anchors.centerIn: parent
                        text: modelData[1]
                        color: parent.on ? Theme.c.text : Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.on ? Font.DemiBold : Font.Normal
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: parent.on ? Look.accent : "transparent" }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                    Accessible.role: Accessible.PageTab; Accessible.name: modelData[1]
                }
            }
        }
    }

    Flickable {
        id: copyFlick
        visible: win.tab === "copies"
        anchors.top: tabs.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        contentHeight: copyLoader.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Loader {
            id: copyLoader
            active: win.tab === "copies"
            width: copyFlick.width
            sourceComponent: CopiesTab { width: copyFlick.width; name: page.name; kind: "box" }
        }
    }

    Item {
        id: body
        visible: win.tab !== "copies"
        anchors.top: tabs.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16

        // ---- across the top: the doors in its walls (web links out, sign-ins back, its own keyring) ----
        DoorsBand { id: doorsBand; width: parent.width; name: page.name; hero: page.hero }

        // ---- left: its apps, its commands, more software ----
        Flickable {
            id: leftFlick
            y: doorsBand.height + 12
            width: Math.min(440, body.width * 0.56); height: parent.height - y
            contentHeight: leftCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: leftCol
                width: leftFlick.width - 12
                spacing: 10

                // Every command in it works in Zirah Terminal
                Rectangle {
                    id: cmdCard
                    readonly property var look: Look.heroOf("#0F766E")
                    visible: !page.appsBox
                    width: parent.width
                    height: cmdCol.implicitHeight + 24
                    radius: Look.heroR
                    border.width: 1; border.color: look.border
                    gradient: Gradient { GradientStop { position: 0; color: cmdCard.look.a } GradientStop { position: 1; color: cmdCard.look.b } }
                    Column {
                        id: cmdCol
                        x: 12; y: 12; width: parent.width - 24
                        spacing: 10
                        Row {
                            width: parent.width
                            spacing: 12
                            Rectangle {
                                id: cmdTile
                                anchors.verticalCenter: parent.verticalCenter
                                width: 38; height: 38; radius: Look.square ? 0 : 10
                                color: Look.mono ? Look.ink : "#0F766E"
                                PathIcon { anchors.centerIn: parent; path: Look.icons.term; size: 20; lineWidth: 2.4; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 38 - seeThem.width - 24
                                spacing: 1
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: page.cmds.count > 0 ? (page.cmds.count === 1 ? qsTr("1 command, ready in Zirah Terminal") : qsTr("%1 commands, ready in Zirah Terminal").arg(page.cmds.count.toLocaleString(Qt.locale(), "f", 0)))
                                        : BoxCommands.reading ? qsTr("Looking for its commands…") : qsTr("Its commands work in Zirah Terminal")
                                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: page.cmds.count > 0 || BoxCommands.reading || page.row.running ? qsTr("Found when you type them. Nothing to add here.") : qsTr("Start the box once, and they are found."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            PushButton { id: seeThem; anchors.verticalCenter: parent.verticalCenter; text: qsTr("See them"); fontSize: 12; enabled: page.cmds.count > 0; onClicked: { BoxCommands.show = "all"; win.run("goCommands") } }
                        }
                        Flow {
                            visible: page.cmds.chosen !== undefined && page.cmds.chosen.length > 0
                            width: parent.width
                            spacing: 6
                            Text { height: 24; verticalAlignment: Text.AlignVCenter; text: qsTr("You chose this box for"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Repeater {
                                model: page.cmds.chosen || []
                                delegate: Rectangle {
                                    id: cmdChip
                                    required property string modelData
                                    width: chipText.implicitWidth + 34; height: 24; radius: Look.square ? 0 : 12
                                    color: Look.cardSolid
                                    border.width: 1; border.color: Look.cardBorder
                                    Text { id: chipText; x: 10; anchors.verticalCenter: parent.verticalCenter; text: cmdChip.modelData; color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                                    PathIcon { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.x; size: 10; lineWidth: 2.6; color: Theme.c.muted }
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: BoxCommands.choose(cmdChip.modelData, "") }
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Remove %1").arg(cmdChip.modelData)
                                    Accessible.onPressAction: BoxCommands.choose(cmdChip.modelData, "")
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: appsCol.implicitHeight
                    radius: Look.ir + 2
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    clip: true
                    Column {
                        id: appsCol
                        width: parent.width
                        Item {
                            width: parent.width; height: 32
                            Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: Boxes.scanning ? qsTr("Looking for its apps…") : qsTr("Apps in this box"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { x: parent.width - 104; width: 46; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Dock"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { x: parent.width - 56; width: 46; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Search"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                        }
                        Repeater {
                            model: Boxes.apps
                            delegate: Item {
                                id: app
                                required property string key
                                required property string name
                                required property string comment
                                required property string iconPath
                                required property bool dock
                                required property bool search
                                required property string letter
                                required property string hue
                                width: appsCol.width; height: 48
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                                Item {
                                    x: 12; anchors.verticalCenter: parent.verticalCenter
                                    width: 30; height: 30
                                    Image { anchors.fill: parent; visible: app.iconPath !== ""; source: app.iconPath !== "" ? "file://" + app.iconPath : ""; sourceSize: Qt.size(60, 60); fillMode: Image.PreserveAspectFit; smooth: true }
                                    Tile { visible: app.iconPath === ""; size: 30; letter: app.letter; hue: app.hue }
                                    Tile { x: 18; y: 18; size: 15; box: false; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"; border.width: 1.5; border.color: Look.cardSolid }
                                }
                                Column {
                                    x: 52; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 52 - 112
                                    Text { width: parent.width; elide: Text.ElideRight; text: app.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text { width: parent.width; elide: Text.ElideRight; text: app.comment; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                                }
                                Toggle { x: parent.width - 104 + 8; anchors.verticalCenter: parent.verticalCenter; checked: app.dock; onToggled: (on) => Boxes.setApp(app.key, on, on || app.search) }
                                Toggle { x: parent.width - 56 + 8; anchors.verticalCenter: parent.verticalCenter; checked: app.search; onToggled: (on) => Boxes.setApp(app.key, app.dock && on, on) }
                            }
                        }
                        Text {
                            visible: !Boxes.scanning && Boxes.apps.count === 0
                            x: 12; width: parent.width - 24
                            topPadding: 10; bottomPadding: 12
                            wrapMode: Text.Wrap
                            text: page.row.running ? qsTr("No apps with windows in it yet. Add some below.") : qsTr("Start the box to see its apps.")
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        // An Installer's box: the commands that came with its apps
                        Text {
                            visible: page.appsBox && Boxes.commands.length > 0
                            x: 12; width: parent.width - 24
                            topPadding: 10; bottomPadding: 12
                            wrapMode: Text.Wrap
                            text: qsTr("In Zirah Terminal: %1").arg(Boxes.commands.join(", "))
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }

                // Add software from the box's own Linux
                // The Debian apps box installs without recommended extras (0.9.7)
                Rectangle {
                    readonly property var leftOut: Boxes.doors.leftOut || ({})
                    visible: page.appsBox && Boxes.packageManager === "apt"
                    width: parent.width; height: leftOutRow.implicitHeight + 24
                    radius: Look.ir + 2
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    Row {
                        id: leftOutRow
                        x: 14; y: 12; width: parent.width - 28
                        spacing: 12
                        Rectangle {
                            width: 34; height: 34; radius: Look.square ? 0 : 9
                            color: Look.accentSoft
                            border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                            PathIcon { anchors.centerIn: parent; path: Look.icons.pkg; size: 18; lineWidth: 2; color: Look.accent }
                        }
                        Column {
                            width: parent.width - 46
                            spacing: 4
                            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Installs bring only what an app needs"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                readonly property var leftOut: parent.parent.parent.leftOut
                                text: qsTr("Recommended extras are left out in this box, for the apps you open and for their updates.")
                                      + (leftOut.count > 0 ? " " + qsTr("For %1 that left out %n packages (%2) it can work without.", "", leftOut.count).arg(leftOut.app).arg(leftOut.size) : "")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                    }
                }

                Text { id: addHead; text: qsTr("Add software from %1").arg(page.row.system || qsTr("its Linux")); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Row {
                    spacing: 8
                    Field { id: pkgField; width: leftCol.width - findButton.width - 8; placeholder: qsTr("A program or package, such as freecad"); onAccepted: if (findButton.enabled) page.find() }
                    PushButton { id: findButton; text: qsTr("Find"); enabled: Boxes.packageManager !== "" && page.row.running === true; readonly property string command: "findSoftware"; onClicked: win.run(command) }
                }
                Rectangle {
                    id: logCard
                    visible: Boxes.installing.name !== undefined && Boxes.installing.box === page.name
                    width: leftCol.width; height: 150
                    radius: Look.ir
                    color: Look.code
                    border.width: 1; border.color: Boxes.installing.running ? Look.accent : (Boxes.installing.ok ? Look.cardBorder : Look.tone("bad").ink)
                    Text {
                        id: instTitle
                        x: 10; y: 8
                        text: Boxes.installing.running ? qsTr("Installing %1…").arg(Boxes.installing.name) : (Boxes.installing.ok ? qsTr("%1 is installed").arg(Boxes.installing.name) : qsTr("%1 wasn’t installed").arg(Boxes.installing.name))
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Flickable {
                        id: logFlick
                        anchors.top: instTitle.bottom; anchors.topMargin: 6
                        x: 10; width: parent.width - 20; height: parent.height - 36
                        contentHeight: logText.implicitHeight
                        clip: true
                        onContentHeightChanged: contentY = Math.max(0, contentHeight - height)
                        Text { id: logText; width: parent.width; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; text: (Boxes.installing.log || "").split("\n").slice(-60).join("\n"); color: Theme.c.muted; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(10.5) }
                    }
                }
                // It brought a command that somebody else answers: who, from now on?
                Rectangle {
                    id: clashCard
                    visible: !!page.clash.command && !Boxes.installing.running
                    width: leftCol.width; height: clashCol.implicitHeight + 24
                    radius: Look.ir + 2
                    color: Look.tone("ok").soft
                    border.width: 1; border.color: Look.mono ? Look.ink : Look.tone("ok").fill
                    PathIcon { property bool upright: true; x: 12; y: 13; path: Look.icons.ok; size: 18; lineWidth: 2.6; color: Look.tone("ok").ink }
                    Column {
                        id: clashCol
                        x: 40; y: 12; width: parent.width - 52
                        spacing: 8
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("%1 is installed in %2").arg(page.clash.command || "").arg(page.name); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text {
                            readonly property var k: page.clash
                            width: parent.width; wrapMode: Text.Wrap
                            text: (k.who === "Zirah" ? qsTr("When you type %1, Zirah’s own answers.").arg(k.command || "")
                                 : !k.who ? qsTr("When you type %1, Zirah Terminal asks which box answers.").arg(k.command || "")
                                 : k.today ? qsTr("When you type %1, %2 answers: you chose it today.").arg(k.command).arg(k.who)
                                 : k.since ? qsTr("When you type %1, %2 answers: you chose it on %3.").arg(k.command).arg(k.who).arg(k.since)
                                 : qsTr("When you type %1, %2 answers.").arg(k.command).arg(k.who))
                                + " " + qsTr("Should %1 answer from now on?").arg(page.name)
                            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                        }
                        Flow {
                            width: parent.width
                            spacing: 8
                            PushButton { primary: true; fontSize: 12; text: page.clash.who === "Zirah" ? qsTr("Keep Zirah’s") : page.clash.who ? qsTr("Keep %1’s").arg(page.clash.who) : qsTr("Ask me"); onClicked: BoxCommands.settleClash("") }
                            PushButton { fontSize: 12; text: qsTr("Use %1’s").arg(page.name); onClicked: BoxCommands.settleClash(page.name) }
                        }
                    }
                }
                Text {
                    width: leftCol.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah itself stays sealed: what you add here lives in the box and goes away with it.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Text {
                    visible: text !== ""
                    width: leftCol.width; wrapMode: Text.Wrap
                    topPadding: 4
                    text: Boxes.finding ? qsTr("Asking %1’s software…").arg(page.row.system)
                        : pkgField.text.trim() !== "" && pkgField.text.trim().replace(/\s+/g, " ") !== Boxes.foundFor ? qsTr("Press Find (or Enter).")
                        : Boxes.findFailed ? qsTr("%1’s software couldn’t be asked. Is the network on?").arg(page.row.system)
                        : Boxes.foundFor !== "" && Boxes.foundCount === 0 ? qsTr("Nothing matches “%1”.").arg(Boxes.foundFor) : ""
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                // How many there are, and a search in them
                Item {
                    visible: Boxes.foundCount > 0
                    width: leftCol.width; height: 30
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - narrow.width - 10
                        elide: Text.ElideRight
                        text: qsTr("%1 found for “%2”").arg(Boxes.foundShown.toLocaleString(Qt.locale(), "f", 0)).arg(Boxes.foundFor)
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Field {
                        id: narrow
                        anchors.right: parent.right
                        width: Math.round(parent.width * 0.44)
                        placeholder: qsTr("Search in these")
                        onEdited: Boxes.foundFilter = text
                        Connections { target: Boxes; function onFoundChanged() { if (narrow.text !== Boxes.foundFilter) narrow.text = Boxes.foundFilter } }
                    }
                }
                // All of them, however many: only the rows in sight are drawn. Row
                // number "at" of the list is drawn by the delegate at % many, so a
                // step of the wheel changes one or two rows, not all
                Item {
                    id: foundList
                    readonly property int rowHeight: 52
                    readonly property int named: Boxes.foundNamed
                    // Under those by name: the ones that only mention it
                    readonly property int headHeight: Boxes.foundShown > named ? 30 : 0
                    readonly property int many: Math.min(Boxes.foundShown, Math.ceil(leftFlick.height / rowHeight) + 4)
                    readonly property int first: {
                        const from = leftFlick.contentY - y, head = named * rowHeight
                        const row = Math.floor((from > head ? Math.max(head, from - headHeight) : from) / rowHeight) - 1
                        return Math.max(0, Math.min(row, Boxes.foundShown - many))
                    }
                    visible: Boxes.foundCount > 0
                    width: leftCol.width; height: Boxes.foundShown * rowHeight + headHeight
                    Text {
                        visible: foundList.headHeight > 0
                        y: foundList.named * foundList.rowHeight; height: foundList.headHeight - 6
                        width: parent.width; elide: Text.ElideRight
                        verticalAlignment: Text.AlignBottom
                        text: qsTr("Only in the description")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: foundList.many
                        delegate: Rectangle {
                            id: foundRow
                            required property int index
                            readonly property int at: foundList.first + (index - foundList.first % foundList.many + foundList.many) % foundList.many
                            readonly property var p: at < Boxes.foundShown ? Boxes.foundAt(at) : ({})
                            y: at * foundList.rowHeight + (at >= foundList.named ? foundList.headHeight : 0)
                            width: foundList.width; height: foundList.rowHeight - 6
                            radius: Look.ir
                            color: Look.card
                            border.width: 1; border.color: Look.cardBorder
                            Column {
                                x: 12; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 12 - installIt.width - 20
                                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: foundRow.p.name || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: foundRow.p.summary || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            PushButton {
                                id: installIt
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Install"); fontSize: 12; primary: true
                                enabled: !Boxes.installing.running
                                onClicked: Boxes.install(foundRow.p.name)
                            }
                        }
                    }
                }
            }
        }
        ScrollBar { flickable: leftFlick; anchors.left: leftFlick.right; anchors.leftMargin: -10; anchors.top: leftFlick.top; anchors.bottom: leftFlick.bottom; width: 10 }

        // ---- right: where its things are, what it can use ----
        Rectangle {
            anchors.left: leftFlick.right; anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.top: leftFlick.top
            height: leftFlick.height
            radius: Look.heroR
            border.width: 1; border.color: page.hero.border
            gradient: Gradient { GradientStop { position: 0; color: page.hero.a } GradientStop { position: 1; color: page.hero.b } }
            clip: true
            Flickable {
                anchors.fill: parent; anchors.margins: 14
                contentHeight: rightCol.implicitHeight
                clip: true
                Column {
                    id: rightCol
                    width: parent.width
                    spacing: 10
                    Text { text: qsTr("WHERE ITS THINGS ARE"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Rectangle {
                        width: parent.width; height: homeCol.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: homeCol
                            x: 11; y: 9; width: parent.width - 22
                            spacing: 4
                            Row {
                                spacing: 7
                                PathIcon { path: Look.icons.folder; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("Its home"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            }
                            Text { width: parent.width; elide: Text.ElideMiddle; text: (page.row.boxHome || Boxes.homeOf(page.name)).replace(Lockers.homePath(), "~"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            Text {
                                text: qsTr("Open in Files")
                                color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                Accessible.role: Accessible.Button; Accessible.name: qsTr("Open in Files")
                                readonly property string command: "openBoxHome"
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                            }
                        }
                    }
                    // Your folders it has been in through Zirah Terminal, and the one it's in now
                    Text { visible: !page.appsBox; text: qsTr("WHAT IT CAN OPEN"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8; topPadding: 4 }
                    Rectangle {
                        visible: !page.appsBox
                        width: parent.width; height: openCol.implicitHeight + 20
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: openCol
                            x: 11; y: 10; width: parent.width - 22
                            spacing: 0
                            Repeater {
                                model: [{ icon: "folder", line: "solid", name: qsTr("Its own home"), text: qsTr("Linux files › %1, always").arg(page.name) }]
                                    .concat((page.cmds.folders || []).slice().sort((a, b) => (b.open ? 1 : 0) - (a.open ? 1 : 0)).slice(0, 3).map(f => ({
                                        icon: "folder", line: f.open ? "dash" : "shut", name: f.name,
                                        text: f.open ? (f.now ? qsTr("%1, %2 is running").arg(f.shown).arg(f.now) : qsTr("%1, open now").arg(f.shown)) : qsTr("%1, shut now").arg(f.shown) })))
                                    .concat([{ icon: "lock", line: "none", name: qsTr("Everything else of yours"), text: qsTr("Stays shut") }])
                                delegate: Item {
                                    id: openRow
                                    required property var modelData
                                    width: openCol.width; height: 40
                                    Canvas {
                                        id: lineTo
                                        property bool upright: false   // (src/language) the folder is on its other side there
                                        y: 0; width: 46; height: parent.height
                                        readonly property color ink: Look.mono ? Look.ink : openRow.modelData.line === "shut" || openRow.modelData.line === "none" ? Theme.c.muted : page.hero.mid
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
                                    Tile { anchors.verticalCenter: parent.verticalCenter; size: 20; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"; opacity: openRow.modelData.line === "none" || openRow.modelData.line === "shut" ? 0.35 : 1 }
                                    PathIcon { x: 48; anchors.verticalCenter: parent.verticalCenter; path: Look.icons[openRow.modelData.icon]; size: 17; lineWidth: 2; color: openRow.modelData.line === "none" || openRow.modelData.line === "shut" ? Theme.c.muted : Theme.c.text }
                                    Column {
                                        x: 74; width: parent.width - 74; anchors.verticalCenter: parent.verticalCenter
                                        Text { width: parent.width; elide: Text.ElideRight; text: openRow.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                        Text { width: parent.width; elide: Text.ElideMiddle; text: openRow.modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                                    }
                                }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; topPadding: 4
                                text: qsTr("A dashed line is open only while a command you typed there runs.")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                    WallsMini { width: parent.width; name: page.name }
                    // USB and serial devices: the switch, and what is plugged in now
                    Text { text: qsTr("USB AND SERIAL DEVICES"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8; topPadding: 4 }
                    Rectangle {
                        width: parent.width; height: devCol.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: devCol
                            x: 11; y: 9; width: parent.width - 22
                            spacing: 6
                            Item {
                                width: parent.width; height: Math.max(devHead.implicitHeight, devToggle.height)
                                Column {
                                    id: devHead
                                    width: parent.width - devToggle.width - 10
                                    spacing: 3
                                    Row {
                                        spacing: 7
                                        PathIcon { path: Look.icons.usb; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                        Text { text: qsTr("Probes, cables and serial ports"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    }
                                    Text {
                                        width: parent.width; wrapMode: Text.Wrap
                                        text: page.hw.asking ? qsTr("Waiting for your answer…")
                                            : !page.devicesOn ? qsTr("Off: nothing you plug in reaches this box.")
                                            : !page.hw.computer ? (page.hw.strict ? qsTr("Hardware access is off for this computer. At Strict, an administrator turns it on.")
                                                                                  : qsTr("Hardware access is off for this computer."))
                                            : qsTr("Probes, JTAG cables, programmers, analysers and USB serial ports go in while plugged in, also later. Never keyboards, mice, security keys, cameras or drives.")
                                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                    Text {
                                        visible: page.devicesOn && !page.hw.computer && !page.hw.asking
                                        text: qsTr("Turn it on")
                                        color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                        Accessible.role: Accessible.Button; Accessible.name: text
                                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Boxes.setDevices(page.name, true) }
                                    }
                                }
                                Toggle {
                                    id: devToggle
                                    anchors.right: parent.right; anchors.top: parent.top
                                    enabled: !page.hw.asking
                                    checked: page.devicesOn
                                    onToggled: (on) => Boxes.setDevices(page.name, on)
                                }
                            }
                            Repeater {
                                model: page.devicesOn && page.hw.computer ? (page.hw.devices || []) : []
                                delegate: Rectangle {
                                    id: dev
                                    required property var modelData
                                    readonly property bool inBox: (modelData.boxes || []).indexOf(page.name) >= 0
                                    readonly property string kindIcon: ({ serial: "term", cable: "plug", analyser: "sliders", instrument: "sliders" })[modelData.kind] || "chip"
                                    width: devCol.width; height: Math.max(44, devText.implicitHeight + 14)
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
                                        Text { width: parent.width; elide: Text.ElideRight; text: dev.modelData.name || dev.modelData.usbId; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                        Text {
                                            width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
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
                                        text: dev.inBox ? qsTr("In the box") : (!dev.modelData.allowed ? qsTr("Waiting for USB control") : (page.row.running ? qsTr("Not in it") : qsTr("When it starts")))
                                    }
                                }
                            }
                            Text {
                                visible: page.devicesOn && page.hw.computer && (page.hw.devices || []).length === 0
                                width: parent.width; wrapMode: Text.Wrap
                                text: page.hw.running === false ? qsTr("Looking for devices…") : qsTr("Nothing of that kind is plugged in. Plug in a probe, a JTAG cable or a USB serial adapter.")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                visible: page.hw.computer === true && !page.hw.asking
                                width: parent.width; wrapMode: Text.Wrap
                                text: (page.hw.strict ? qsTr("On for this computer. At Strict, USB control asks about each device.")
                                                      : qsTr("On for this computer: at Standard, known probes and boards are let in without USB control’s question; anything else still asks."))
                                      + " " + qsTr("<a href=\"off\">Turn off for every box</a>")
                                textFormat: Text.StyledText; linkColor: Look.accent
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                onLinkActivated: Boxes.turnOffHardware()
                                MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                            }
                        }
                    }
                    // Apps that need X11: the box's own X server (zirah-box-x11)
                    Rectangle {
                        readonly property bool on: (Boxes.x11Boxes || []).indexOf(page.name) >= 0
                        readonly property bool adding: Boxes.addingX11.running === true && Boxes.addingX11.box === page.name
                        width: parent.width; height: x11Col.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: x11Col
                            x: 11; y: 9; width: parent.width - 22 - x11Toggle.width - 10
                            spacing: 3
                            Row {
                                spacing: 7
                                PathIcon { path: Look.icons.layers; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("Apps that need X11"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: !Boxes.x11Available ? qsTr("Not in this copy of Zirah: it has no X server for Linux boxes.")
                                    : parent.parent.adding ? qsTr("Adding Xwayland to the box…")
                                    : !parent.parent.on && Boxes.addingX11.box === page.name && Boxes.addingX11.error ? Boxes.addingX11.error
                                    : parent.parent.on ? qsTr("KiCad, Vivado’s Java GUI, older Quartus and other X11-only apps open here, each in its own window. Their X server runs inside this box: other boxes and Zirah’s own apps can’t reach it.")
                                    : qsTr("Off: apps that only draw with X11 (KiCad, Vivado’s Java GUI, older Quartus) don’t open. Zirah itself has no X11.")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        Toggle {
                            id: x11Toggle
                            anchors.right: parent.right; anchors.rightMargin: 11; anchors.top: parent.top; anchors.topMargin: 10
                            enabled: !parent.adding && Boxes.x11Available
                            checked: parent.on
                            onToggled: (on) => Boxes.setX11(page.name, on)
                        }
                    }
                    // Stop when I'm not using it: zirah-box-idle (boxidle.cpp)
                    Rectangle {
                        width: parent.width; height: idleCol.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: idleCol
                            x: 11; y: 9; width: parent.width - 22
                            spacing: 8
                            Column {
                                width: parent.width - idleToggle.width - 10
                                spacing: 3
                                Row {
                                    spacing: 7
                                    PathIcon { path: Look.icons.clock; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                    Text { text: qsTr("Stop when I’m not using it"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                }
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: page.idleWords()
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            Column {
                                visible: page.stopAfter > 0
                                width: parent.width
                                spacing: 6
                                Segmented {
                                    options: [{ value: 5, label: qsTr("5 min") }, { value: 15, label: qsTr("15 min") }, { value: 30, label: qsTr("30 min") }, { value: 60, label: qsTr("1 hour") }]
                                    current: page.stopAfter
                                    itemHeight: 24; fontSize: 11.5
                                    onPicked: (v) => Boxes.setStopIdle(page.name, v)
                                }
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: qsTr("Apps, open terminals and servers keep it on, also without a window.")
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                        }
                        Toggle {
                            id: idleToggle
                            name: qsTr("Stop when I’m not using it")
                            anchors.right: parent.right; anchors.rightMargin: 11; anchors.top: parent.top; anchors.topMargin: 10
                            checked: page.stopAfter > 0
                            onToggled: (on) => Boxes.setStopIdle(page.name, on ? 15 : 0)
                        }
                    }
                    // Licences tied to this computer: what the box shows as its network ID
                    Rectangle {
                        visible: (page.row.uses || []).indexOf("licence") >= 0
                        width: parent.width; height: licCol.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: licCol
                            x: 11; y: 9; width: parent.width - 22
                            spacing: 3
                            Row {
                                spacing: 7
                                PathIcon { path: Look.icons.key; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("This computer’s network ID"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: qsTr("Inside it, eth0 has %1 and the box is called %2, as licences tied to this computer expect. Only this box shows them.").arg(Boxes.licenceId().mac).arg(Boxes.licenceId().hostname)
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                    // The Debian apps box and the Fedora box: their apps use the
                    // microphone and cameras without asking (the top bar's light
                    // shows it); this turns that off for the whole box
                    Rectangle {
                        visible: (page.row.appsBox || "") !== ""
                        width: parent.width; height: micCol.implicitHeight + 18
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: micCol
                            x: 11; y: 9; width: parent.width - 22 - micToggle.width - 10
                            spacing: 3
                            Row {
                                spacing: 7
                                PathIcon { path: "M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3z M5 11a7 7 0 0 0 14 0 M12 18v3"; size: 15; lineWidth: 2.2; color: Theme.c.text; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("Microphone and cameras"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: Boxes.changingWalls.running && Boxes.changingWalls.box === page.name ? qsTr("Changing the box… its apps restart.")
                                    : (page.row.uses || []).indexOf("mic") >= 0 ? qsTr("Its apps use them without asking each time; the top bar’s light shows when.")
                                    : qsTr("Off: its apps can play sound but can’t listen or see.")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        Toggle {
                            id: micToggle
                            anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter
                            enabled: !Boxes.changingWalls.running
                            checked: (page.row.uses || []).indexOf("mic") >= 0
                            onToggled: (on) => Boxes.setMicAndCamera(page.name, on)
                        }
                    }
                    Text { text: qsTr("ON YOUR DOCK AND IN SEARCH"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8; topPadding: 4 }
                    // The box's apps as the dock shows them: their own icon, the box's badge
                    Rectangle {
                        width: Math.max(220, dockRow.implicitWidth + 24); height: 66
                        radius: Look.square ? 0 : Theme.t.dockRadius
                        color: Look.mono ? Look.paper : (Look.dark ? "#26262A" : Theme.t.dockSolid)
                        border.width: 1; border.color: Look.mono ? Look.ink : Theme.t.dockBorder
                        Row {
                            id: dockRow
                            anchors.centerIn: parent
                            spacing: 10
                            Repeater {
                                model: Boxes.apps
                                // (The roles on an Item of their own: "icon" declared on the
                                // AppIcon hid its own property, and its tile stayed empty)
                                delegate: Item {
                                    id: docked
                                    required property string key
                                    required property string icon
                                    required property string iconPath
                                    required property bool dock
                                    visible: dock
                                    width: visible ? 46 : 0; height: 46
                                    AppIcon {
                                        size: 46
                                        appId: "zirah-box-" + page.name + "-" + docked.key
                                        icon: docked.iconPath !== "" ? docked.iconPath : docked.icon
                                        badge: page.row.letter || ""
                                        badgeColor: page.row.hue || "#64748B"
                                    }
                                }
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: dockRow.implicitWidth < 10
                            text: qsTr("Nothing on the dock yet")
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: {
                            if (Boxes.scanning || Boxes.apps.count < 0) return qsTr("Looking…")
                            let docked = 0, found = 0
                            for (let i = 0; i < Boxes.apps.count; ++i) { const a = Boxes.apps.get(i); if (a.dock) ++docked; if (a.search) ++found }
                            return qsTr("%1 on the dock, %2 in search (press the Super key and type its name).").arg(docked).arg(found)
                        }
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Apps from the box start through zirah-box, which starts the box first when needed. Their windows and icons carry the box’s badge.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
    }
}
