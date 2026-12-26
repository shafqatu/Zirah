import QtQuick
import Zirah.Ui
import Zirah.Lockers

// One Linux box (0.9.10, the board "Lockers: the box page, cleaned up", way C).
// The head says what it is, whether it runs (Start or Stop beside it, the one
// coloured button) and where its home is; Remove is in ⋯. Under the tabs the
// page scrolls as one: on the wide side its apps (each on the dock and in
// search, or not, with a badge naming the box), adding software from its own
// Linux right under them (Find lists all it has for the words, however long
// that is), and how many commands it has for Zirah Terminal; on the right,
// BoxPanel: the doors in its walls, what it can reach and its own switches,
// one row each. "Terminal in it" opens a shell inside it in Zirah Terminal.
Item {
    id: page
    property string name: ""
    readonly property var row: Lockers.totals.all >= 0 ? Lockers.item(name) : ({})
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
        const end = card.y + card.height + 8 - flick.height
        if (card.visible && end > flick.contentY) flick.contentY = Math.min(end, Math.max(0, flick.contentHeight - flick.height))
        else if (card.visible && card.y - 8 < flick.contentY) flick.contentY = Math.max(0, card.y - 8)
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
        flick.contentY = Math.max(0, Math.min(addBox.mapToItem(leftCol, 0, 0).y, flick.contentHeight - flick.height))
    })
    // (come back to from another page: what was looked for is still listed)
    function words() { pkgField.text = Boxes.foundFor; narrow.text = Boxes.foundFilter }
    Component.onCompleted: words()
    // (straight from one box to another: what was typed for the first isn't the second's)
    Connections { target: Boxes; function onCurrentChanged() { page.asked = false; page.words(); flick.contentY = 0 } }

    // ---- the head: what it is, whether it runs, where its home is ----
    Item {
        id: head
        x: 18; y: 14; width: parent.width - 36; height: 48
        // narrower than the window lets it be (some compositors allow it): Terminal and Diary go into ⋯,
        // and the tile and the Running pill step aside for the name (Start or Stop says how it is)
        readonly property bool tight: width < 600
        IconButton {
            id: backButton
            visible: win.canGoBack
            anchors.verticalCenter: parent.verticalCenter
            icon: "back"; label: qsTr("Back")
            command: "back"; commands: win.commandList
            onClicked: win.run(command)
        }
        Tile {
            id: headTile
            visible: !head.tight
            x: backButton.visible ? 40 : 0
            anchors.verticalCenter: parent.verticalCenter
            size: 40; box: true; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"
        }
        Column {
            x: headTile.visible ? headTile.x + headTile.width + 12 : headTile.x
            width: buttons.x - x - 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            // Its name, how it is, and Start or Stop
            Item {
                width: parent.width; height: 30
                Text {
                    id: title
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - startStop.width - (statePill.visible ? statePill.width + 20 : 12))
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: page.name
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                }
                Pill {
                    id: statePill
                    visible: !head.tight
                    anchors.left: title.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    tone: page.row.running ? "ok" : "none"; strong: true; fontSize: 11.5
                    text: page.row.running ? qsTr("Running") : qsTr("Stopped")
                }
                PushButton {
                    id: startStop
                    anchors.left: statePill.visible ? statePill.right : title.right; anchors.leftMargin: statePill.visible ? 8 : 10; anchors.verticalCenter: parent.verticalCenter
                    primary: true; fontSize: 12.5; padding: 12
                    icon: page.row.running ? Look.icons.stop : Look.icons.play
                    text: page.row.running ? qsTr("Stop") : qsTr("Start")
                    readonly property string command: page.row.running ? "stop" : "start"
                    onClicked: win.run(command)
                }
            }
            // What it is, and its home with a way to it
            Item {
                width: parent.width; height: Math.ceil(Theme.fs(12.5) * 1.4)
                Text {
                    id: what
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - homeIcon.width - openHome.implicitWidth - 18)
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: page.row.running ? qsTr("%1 · Linux box · %2").arg(page.row.system || page.row.image || "").arg(qsTr("running for %1").arg(page.row.since))
                                           : qsTr("%1 · Linux box").arg(page.row.system || page.row.image || "")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PathIcon {
                    id: homeIcon
                    anchors.left: what.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    path: Look.icons.folder; size: 14; lineWidth: 2.1; color: Theme.c.muted
                }
                Text {
                    id: homePath
                    anchors.left: homeIcon.right; anchors.leftMargin: 5; anchors.verticalCenter: parent.verticalCenter
                    // shown whole or not at all (Open in Files stays): a path cut short says nothing
                    visible: implicitWidth <= parent.width - what.width - homeIcon.width - openHome.implicitWidth - 31
                    width: visible ? implicitWidth : 0
                    textFormat: Text.PlainText
                    text: (page.row.boxHome || Boxes.homeOf(page.name)).replace(Lockers.homePath(), "~")
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    id: openHome
                    anchors.left: homePath.right; anchors.leftMargin: homePath.visible ? 8 : 0; anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: qsTr("Open in Files")
                    color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Button; Accessible.name: text
                    readonly property string command: "openBoxHome"
                    Accessible.onPressAction: win.run(command)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { visible: !head.tight; text: qsTr("Terminal in it"); readonly property string command: "terminal"; onClicked: win.run(command) }
            PushButton { visible: !head.tight; text: qsTr("Diary"); readonly property string command: "diary"; onClicked: win.run(command) }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon: "more"; label: qsTr("More")
                onClicked: win.popMenu(this, (head.tight ? [{ id: "terminal", label: qsTr("Terminal in it") }, { id: "diary", label: qsTr("Diary") }, { separator: true }] : []).concat([
                    { id: "openBoxHome", label: qsTr("Open its home in Files") },
                    { id: "tabCopies", label: qsTr("Copies", "Lockers: the saved copies (backups) of a locker") },
                    { separator: true },
                    { id: "remove", label: qsTr("Remove box…"), danger: true }
                ]), (id) => win.run(id))
            }
        }
    }

    // Tabs: its apps (and the rest of the page), its copies in Zirah Backup
    Item {
        id: tabs
        anchors.top: head.bottom; anchors.topMargin: 8
        x: 18; width: parent.width - 36; height: 32
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
        Row {
            height: parent.height
            spacing: 4
            Repeater {
                model: [["overview", qsTr("Apps"), Boxes.apps.count], ["copies", qsTr("Copies", "Lockers: the saved copies (backups) of a locker"), 0]]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: win.tab === modelData[0] || (modelData[0] === "overview" && win.tab !== "copies")
                    readonly property string command: win.tabIds[modelData[0]]
                    width: tabRow.implicitWidth + 24; height: parent.height
                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData[1]
                            color: parent.parent.on ? Theme.c.text : Theme.c.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.parent.on ? Font.DemiBold : Font.Normal
                        }
                        Rectangle {
                            visible: modelData[2] > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(18, countText.implicitWidth + 10); height: 18; radius: Look.square ? 0 : 9
                            color: Look.iconBg
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Text { id: countText; anchors.centerIn: parent; text: Number(modelData[2]).toLocaleString(Qt.locale(), "f", 0); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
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

    // ---- the page under the tabs, one scroll: its apps on the wide side, the box on the right ----
    Flickable {
        id: flick
        visible: win.tab !== "copies"
        anchors.top: tabs.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom
        readonly property real sideWidth: Math.round(Math.max(300, Math.min(360, width * 0.38)))
        // too narrow for both side by side (below the window's least size): the box's panel goes under its apps
        readonly property bool narrow: width < 600
        contentHeight: (narrow ? leftCol.implicitHeight + 14 + side.implicitHeight : Math.max(leftCol.implicitHeight, side.implicitHeight)) + 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: leftCol
            width: flick.narrow ? flick.width : flick.width - flick.sideWidth - 14
            spacing: 10

            // Every command in it works in Zirah Terminal
            Rectangle {
                id: cmdCard
                visible: !page.appsBox
                width: parent.width
                height: cmdCol.implicitHeight + 24
                radius: Look.ir + 2
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Column {
                    id: cmdCol
                    x: 12; y: 12; width: parent.width - 24
                    spacing: 10
                    Row {
                        width: parent.width
                        spacing: 12
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; radius: Look.square ? 0 : 9
                            color: Look.mono ? Look.ink : "#0F766E"
                            PathIcon { anchors.centerIn: parent; path: Look.icons.term; size: 18; lineWidth: 2.4; color: Look.mono ? Look.paper : "#FFFFFF" }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 34 - seeThem.width - 24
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
                                MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: BoxCommands.choose(cmdChip.modelData, "") }
                                HoverTip { target: cmdChip; hovered: chipMouse.containsMouse; text: cmdChip.Accessible.name }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Remove %1").arg(cmdChip.modelData)
                                Accessible.onPressAction: BoxCommands.choose(cmdChip.modelData, "")
                            }
                        }
                    }
                }
            }

            // Its apps, and adding more right under them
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
                    // The Dock and Search columns: as wide as their headings' words (Polish, Filipino…)
                    readonly property real colW: Math.max(50, dockHead.implicitWidth + 8, searchHead.implicitWidth + 8)
                    readonly property real dockX: width - 12 - 2 * colW
                    readonly property real searchX: width - 10 - colW
                    Item {
                        width: parent.width; height: 34
                        Text { x: 14; width: appsCol.dockX - 22; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: Boxes.scanning ? qsTr("Looking for its apps…") : qsTr("Apps in this box"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { id: dockHead; x: appsCol.dockX; width: appsCol.colW; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Dock"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { id: searchHead; x: appsCol.searchX; width: appsCol.colW; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Search", "Lockers: a column heading, the app shows in search"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    }
                    Repeater {
                        model: Boxes.apps
                        delegate: Item {
                            id: app
                            required property int index
                            required property string key
                            required property string name
                            required property string comment
                            required property string iconPath
                            required property bool dock
                            required property bool search
                            required property string letter
                            required property string hue
                            width: appsCol.width; height: 52
                            Rectangle { visible: app.index > 0; width: parent.width; height: 1; color: Look.line }
                            Item {
                                x: 14; anchors.verticalCenter: parent.verticalCenter
                                width: 32; height: 32
                                Image { anchors.fill: parent; visible: app.iconPath !== ""; source: app.iconPath !== "" ? "file://" + app.iconPath : ""; sourceSize: Qt.size(64, 64); fillMode: Image.PreserveAspectFit; smooth: true }
                                Tile { visible: app.iconPath === ""; size: 32; letter: app.letter; hue: app.hue }
                                Tile { x: 19; y: 19; size: 15; box: false; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"; border.width: 1.5; border.color: Look.cardSolid }
                            }
                            Column {
                                x: 58; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 58 - (2 * appsCol.colW + 20)
                                Text { width: parent.width; elide: Text.ElideRight; text: app.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: app.comment; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            Toggle { x: appsCol.dockX + (appsCol.colW - width) / 2; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Dock"); checked: app.dock; onToggled: (on) => Boxes.setApp(app.key, on, on || app.search) }
                            Toggle { x: appsCol.searchX + (appsCol.colW - width) / 2; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Search", "Lockers: a column heading, the app shows in search"); checked: app.search; onToggled: (on) => Boxes.setApp(app.key, app.dock && on, on) }
                        }
                    }
                    Text {
                        visible: !Boxes.scanning && Boxes.apps.count === 0
                        x: 14; width: parent.width - 28
                        topPadding: 12; bottomPadding: 14
                        wrapMode: Text.Wrap
                        text: page.row.running ? qsTr("No apps with windows in it yet. Add some below.") : qsTr("Start the box to see its apps.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    // An Installer's box: the commands that came with its apps
                    Text {
                        visible: page.appsBox && Boxes.commands.length > 0
                        x: 14; width: parent.width - 28
                        topPadding: 10; bottomPadding: 12
                        wrapMode: Text.Wrap
                        text: qsTr("In Zirah Terminal: %1").arg(Boxes.commands.join(", "))
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }

                    // Add software from the box's own Linux
                    Rectangle {
                        id: addBox
                        width: parent.width; height: addCol.implicitHeight + 26
                        color: Look.mono ? Look.paper : Look.rgba(String(Look.accent), Look.dark ? 0.06 : 0.035)
                        Rectangle { width: parent.width; height: 1; color: Look.line }
                        Column {
                            id: addCol
                            x: 14; y: 13; width: parent.width - 28
                            spacing: 8
                            Row {
                                spacing: 8
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.pkg; size: 16; lineWidth: 2.2; color: Look.accent }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add software from %1").arg(page.row.system || qsTr("its Linux")); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            }
                            Row {
                                spacing: 8
                                Field { id: pkgField; width: addCol.width - findButton.width - 8; placeholder: qsTr("A program or package, such as freecad"); onAccepted: if (findButton.enabled) page.find() }
                                PushButton { id: findButton; text: qsTr("Find"); enabled: Boxes.packageManager !== "" && page.row.running === true; readonly property string command: "findSoftware"; onClicked: win.run(command) }
                            }
                            // Find asks the box's own Linux, so the box runs for it
                            Row {
                                visible: !page.row.running
                                spacing: 6
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: "M12 3a9 9 0 1 0 0.01 0 M12 11v6 M12 7.5h.01"; size: 13; lineWidth: 2.2; color: Theme.c.muted }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Find works while the box runs."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Start it")
                                    color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Button; Accessible.name: text
                                    Accessible.onPressAction: win.run("start")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("start") }
                                }
                            }
                            Text {
                                visible: text !== ""
                                width: parent.width; wrapMode: Text.Wrap
                                text: Boxes.finding ? qsTr("Asking %1’s software…").arg(page.row.system)
                                    : pkgField.text.trim() !== "" && pkgField.text.trim().replace(/\s+/g, " ") !== Boxes.foundFor ? qsTr("Press Find (or Enter).")
                                    : Boxes.findFailed ? qsTr("%1’s software couldn’t be asked. Is the network on?").arg(page.row.system)
                                    : Boxes.foundFor !== "" && Boxes.foundCount === 0 ? qsTr("Nothing matches “%1”.").arg(Boxes.foundFor) : ""
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                }
            }
            // On the dock and in search, as the switches above have it
            Text {
                width: leftCol.width; wrapMode: Text.Wrap
                text: {
                    if (Boxes.scanning || Boxes.apps.count < 0) return qsTr("Looking…")
                    let docked = 0, found = 0
                    for (let i = 0; i < Boxes.apps.count; ++i) { const a = Boxes.apps.get(i); if (a.dock) ++docked; if (a.search) ++found }
                    return qsTr("%1 on the dock, %2 in search (press the Super key and type its name).").arg(docked).arg(found)
                }
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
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

            // The Debian apps box installs without recommended extras (0.9.7)
            Row {
                readonly property var leftOut: Boxes.doors.leftOut || ({})
                visible: page.appsBox && Boxes.packageManager === "apt"
                width: leftCol.width
                spacing: 8
                PathIcon { y: 1; path: Look.icons.pkg; size: 14; lineWidth: 2.1; color: Theme.c.muted }
                Column {
                    width: parent.width - 22
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Installs bring only what an app needs"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        readonly property var leftOut: parent.parent.leftOut
                        text: qsTr("Recommended extras are left out in this box, for the apps you open and for their updates.")
                              + (leftOut.count > 0 ? " " + qsTr("For %1 that left out %n packages (%2) it can work without.", "", leftOut.count).arg(leftOut.app).arg(leftOut.size) : "")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            Text {
                width: leftCol.width; wrapMode: Text.Wrap
                text: qsTr("Zirah itself stays sealed: what you add here lives in the box and goes away with it.")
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
                readonly property int many: Math.min(Boxes.foundShown, Math.ceil(flick.height / rowHeight) + 4)
                readonly property int first: {
                    const from = flick.contentY - y, head = named * rowHeight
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

        // ---- the box: its doors, what it can reach, its own switches ----
        BoxPanel {
            id: side
            x: flick.narrow ? 0 : flick.width - width
            y: flick.narrow ? leftCol.implicitHeight + 14 : 0
            width: flick.narrow ? flick.width : flick.sideWidth
            name: page.name
            cmds: page.cmds
        }
    }
    ScrollBar { flickable: flick; anchors.left: flick.right; anchors.leftMargin: 4; anchors.top: flick.top; anchors.bottom: flick.bottom; width: 10 }
}
