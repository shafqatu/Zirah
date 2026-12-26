import QtQuick
import Zirah.Ui
import Zirah.Lockers

// One container: Overview (live processor and memory, where it is reached,
// what it was made from), Logs (live, searchable, errors picked out) and
// Walls (what it can reach). Terminal opens a shell inside it in Zirah Terminal.
Item {
    id: page
    property string name: ""
    // Read again whenever the lists change (totals changes with every refresh)
    readonly property var row: Lockers.totals.all >= 0 ? Lockers.item(name) : ({})
    readonly property var logStream: logs      // View › Show in the Log, Follow New Lines

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        showTile: true; letter: page.row.letter || "?"; hue: page.row.hue || "#64748B"
        title: page.name
        sub: (page.row.image || "").replace(/^docker\.io\/(library\/)?/, "") + (page.row.project ? qsTr(" · in project %1").arg(page.row.project) : "")
             + " · " + (page.row.running ? qsTr("running for %1").arg(page.row.since) : (page.row.error ? qsTr("stopped with %1").arg(page.row.since) : qsTr("stopped")))
        PushButton { text: qsTr("Restart"); visible: !!page.row.running; readonly property string command: "restart"; onClicked: win.run(command) }
        PushButton { text: page.row.running ? qsTr("Stop") : qsTr("Start"); primary: !page.row.running; readonly property string command: page.row.running ? "stop" : "start"; onClicked: win.run(command) }
        // Remove is in ⋯ (0.9.10), as on a machine's page: Start or Stop stays the one coloured button
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: "more"; label: qsTr("More")
            onClicked: win.popMenu(this, [
                { id: "tabLogs", label: qsTr("Logs") },
                { id: "tabWalls", label: qsTr("What it can reach") },
                { separator: true },
                { id: "remove", label: qsTr("Remove…"), danger: true }
            ], (id) => win.run(id))
        }
    }

    // Tabs
    Item {
        id: tabs
        anchors.top: head.bottom; anchors.topMargin: 10
        x: 18; width: parent.width - 36; height: 32
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
        Row {
            height: parent.height
            spacing: 4
            Repeater {
                model: [["overview", qsTr("Overview")], ["logs", qsTr("Logs")], ["copies", qsTr("Copies", "Lockers: the saved copies (backups) of a locker")], ["walls", qsTr("What it can reach")]]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: win.tab === modelData[0]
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
        Rectangle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            width: termRow.implicitWidth + 20; height: 26
            radius: Look.pillR
            color: termMouse.containsMouse ? Theme.c.hover : "transparent"
            border.width: 1; border.color: Look.mono ? Look.ink : Look.cardBorder
            opacity: page.row.running ? 1 : 0.45
            Row {
                id: termRow
                anchors.centerIn: parent
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.term; size: 14; lineWidth: 2.2; color: Theme.c.text }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Terminal"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            }
            readonly property string command: "terminal"
            MouseArea { id: termMouse; anchors.fill: parent; hoverEnabled: true; enabled: !!page.row.running; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
            Accessible.role: Accessible.Button; Accessible.name: qsTr("Terminal inside %1").arg(page.name)
        }
    }

    Item {
        id: body
        anchors.top: tabs.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16

        // ---- overview ----
        Flickable {
            anchors.fill: parent
            visible: win.tab === "overview"
            contentHeight: ov.implicitHeight
            clip: true
            Column {
                id: ov
                width: parent.width
                spacing: 12
                Row {
                    width: parent.width
                    spacing: 12
                    // Processor
                    Rectangle {
                        width: (parent.width - 12) / 2; height: 130
                        radius: Look.ir + 2
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Column {
                            x: 14; y: 12; width: parent.width - 28
                            spacing: 6
                            Row {
                                spacing: 8
                                Text { text: qsTr("Processor"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { text: page.row.running ? page.row.cpuText + qsTr(" of this computer") : qsTr("not running"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            }
                            Spark {
                                width: parent.width; height: 80
                                values: page.row.running ? (page.row.cpuHistory || []) : []
                                ceiling: Math.max(2, ...((page.row.cpuHistory || [0]).map(v => v * 1.3)))
                                color: Look.accentFill
                                fill: Look.mono ? "transparent" : Look.rgba(Look.accentFill, 0.15)
                                lineWidth: 2
                            }
                        }
                    }
                    // Memory
                    Rectangle {
                        width: (parent.width - 12) / 2; height: 130
                        radius: Look.ir + 2
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Column {
                            x: 14; y: 12; width: parent.width - 28
                            spacing: 10
                            Text { text: qsTr("Memory"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { text: page.row.memText || "—"; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: page.row.running ? qsTr("of %1 on this computer").arg(Lockers.niceSize(Lockers.totals.memTotal || 0)) : qsTr("Not running: it uses no memory.")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
                // Reached at
                Rectangle {
                    width: parent.width
                    height: reachCol.implicitHeight + 24
                    radius: Look.ir + 2
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: reachCol
                        x: 14; y: 12; width: parent.width - 28
                        spacing: 8
                        Text { text: qsTr("Where it answers"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Repeater {
                            model: page.row.ports || []
                            delegate: Row {
                                required property var modelData
                                required property int index
                                spacing: 10
                                Pill { anchors.verticalCenter: parent.verticalCenter; icon: "plug"; tone: "info"; strong: true; text: String(modelData.host) }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("on %1 → %2 inside").arg(modelData.local ? qsTr("this computer") : qsTr("your network too")).arg(modelData.inside); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: [80, 443, 8080, 8000, 3000, 5000, 8888, 8443].includes(modelData.inside) || modelData.host >= 3000
                                    text: qsTr("Open in the browser")
                                    color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Open in the browser")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("browser:" + index) }
                                }
                            }
                        }
                        Text { visible: (page.row.ports || []).length === 0; text: qsTr("No ports: only other containers in its project, if any, can reach it."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                // Made from
                Rectangle {
                    width: parent.width
                    height: madeCol.implicitHeight + 24
                    radius: Look.ir + 2
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: madeCol
                        x: 14; y: 12; width: parent.width - 28
                        spacing: 6
                        Text { text: qsTr("Made from"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { text: page.row.image || ""; color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(12) }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.row.atLogin ? qsTr("Starts when you log in (%1, a Quadlet file in ~/.config/containers/systemd).").arg(page.row.unit)
                                  : page.row.project ? qsTr("Started and stopped with its project, %1.").arg(page.row.project)
                                  : qsTr("Starts when you start it.")
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
        }

        // ---- logs ----
        Item {
            anchors.fill: parent
            visible: win.tab === "logs"
            LogStream { id: logs; name: win.tab === "logs" ? page.name : "" }
            Row {
                id: logBar
                width: parent.width
                spacing: 8
                Field { id: logFilter; width: 190; placeholder: qsTr("Find in the log"); onEdited: logs.filter = text }
                Segmented {
                    options: [{ label: qsTr("All"), value: "all" }, { label: qsTr("Warnings · %1").arg(logs.warnings), value: "warnings" }, { label: qsTr("Errors · %1").arg(logs.errors), value: "errors" }]
                    current: logs.level
                    onPicked: (v) => win.run("log:" + v)
                }
                Item { width: Math.max(0, logBar.width - 190 - 290 - followRow.width - 30); height: 1 }
                Row {
                    id: followRow
                    spacing: 6
                    anchors.verticalCenter: parent.verticalCenter
                    Toggle { checked: logs.follow; readonly property string command: "followLog"; onToggled: (on) => { if (on !== logs.follow) win.run(command) } }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Follow new lines"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Rectangle {
                anchors.top: logBar.bottom; anchors.topMargin: 10
                anchors.bottom: parent.bottom
                width: parent.width
                radius: Look.ir
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                clip: true
                ListView {
                    id: logList
                    anchors.fill: parent; anchors.topMargin: 6; anchors.bottomMargin: 6
                    clip: true
                    model: logs.lines
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Rectangle {
                        required property string at
                        required property string src
                        required property string text
                        required property string kind
                        width: logList.width
                        height: lineText.implicitHeight + 3
                        color: kind === "error" ? Look.tone("bad").soft : (kind === "warn" ? Look.tone("warn").soft : "transparent")
                        Text { id: atText; x: 10; width: 62; text: parent.at; color: Theme.c.muted; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                        Text { x: 74; width: 28; text: parent.src; color: parent.src === "err" ? Look.tone("bad").ink : Theme.c.muted; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                        Text {
                            id: lineText
                            x: 106; width: parent.width - 116
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            text: parent.text
                            color: parent.kind === "error" ? Look.tone("bad").ink : Theme.c.text
                            font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Connections { target: logs; function onAppended() { if (logs.follow) logList.positionViewAtEnd() } }
                }
                ScrollBar { flickable: logList; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 10 }
                Text {
                    anchors.centerIn: parent
                    visible: logList.count === 0
                    text: logs.total === 0 ? qsTr("Nothing in its log yet.") : qsTr("No lines match.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }

        // ---- copies (Zirah Backup) ----
        Flickable {
            id: copyFlick
            anchors.fill: parent
            visible: win.tab === "copies"
            contentHeight: copyLoader.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Loader {
                id: copyLoader
                active: win.tab === "copies"
                width: copyFlick.width
                sourceComponent: CopiesTab { width: copyFlick.width; name: page.name; kind: "container" }
            }
        }

        // ---- walls ----
        WallsView {
            anchors.fill: parent
            visible: win.tab === "walls"
            name: win.tab === "walls" ? page.name : ""
        }
    }
}
