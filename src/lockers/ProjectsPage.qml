import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Projects: compose files. The list of projects (and opening another), or
// one project drawn as its services and the ports into it, its services with
// their processor and memory, and its compose file.
Item {
    id: page
    property string name: ""
    readonly property var project: {
        if (Lockers.totals.all < 0) return null      // (read again whenever the lists change)
        for (let i = 0; i < Lockers.projects.count; ++i) {
            const p = Lockers.projects.get(i)
            if (p.name === name) return p
        }
        return null
    }
    readonly property var hero: Look.heroOf("#7C3AED")

    // ---------------------------------------------------------------- the list
    Item {
        anchors.fill: parent
        visible: page.name === ""
        PageHeader {
            id: listHead
            x: 18; y: 14; width: parent.width - 36
            title: qsTr("Projects")
            sub: qsTr("Compose files: several containers started, stopped and updated together.")
        }
        Flickable {
            id: listFlick
            anchors.top: listHead.bottom; anchors.topMargin: 12
            anchors.left: parent.left; anchors.leftMargin: 18
            anchors.right: parent.right; anchors.rightMargin: 18
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            contentHeight: listCol.implicitHeight
            clip: true
            Column {
                id: listCol
                width: listFlick.width
                spacing: 10
                Repeater {
                    model: Lockers.projects
                    delegate: Rectangle {
                        id: pr
                        required property string name
                        required property string file
                        required property var services
                        required property int running
                        required property int total
                        width: listCol.width
                        height: 70
                        radius: Look.ir + 2
                        color: prMouse.containsMouse ? Theme.c.hover : Look.card
                        border.width: 1; border.color: Look.cardBorder
                        Tile { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 38; letter: pr.name.charAt(0); hue: "#7C3AED" }
                        Column {
                            x: 64; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 64 - 200
                            spacing: 2
                            Text { text: pr.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideMiddle; text: pr.file !== "" ? pr.file.replace(Lockers.homePath(), "~") : qsTr("Its compose file isn’t known"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Pill {
                            anchors.right: parent.right; anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            tone: pr.total === 0 ? "none" : (pr.running === pr.total ? "ok" : (pr.running > 0 ? "warn" : "none"))
                            text: pr.total === 0 ? qsTr("Not started") : qsTr("%1 of %2 running").arg(pr.running).arg(pr.total)
                        }
                        Accessible.role: Accessible.ListItem
                        Accessible.name: pr.name
                        Accessible.onPressAction: win.go("project", pr.name)
                        MouseArea { id: prMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.go("project", pr.name) }
                    }
                }
                // Open another
                Rectangle {
                    width: listCol.width
                    height: openCol.implicitHeight + 26
                    radius: Look.ir + 2
                    color: drop.containsDrag ? Look.accentSoft : "transparent"
                    border.width: 1.5
                    border.color: Look.mono ? Look.ink : Look.rgba(Theme.c.text, 0.25)
                    DropArea {
                        id: drop
                        anchors.fill: parent
                        onDropped: (d) => { if (d.hasUrls) { Lockers.openProject(d.urls[0].toString()) } }
                    }
                    Column {
                        id: openCol
                        x: 16; y: 13; width: parent.width - 32
                        spacing: 8
                        Row {
                            spacing: 8
                            PathIcon { path: Look.icons.arrowIn; size: 18; color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: qsTr("Open a project: drop a compose file or its folder here, or pick one"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                        }
                        Repeater {
                            model: Lockers.composeFiles()
                            delegate: Row {
                                required property string modelData
                                spacing: 8
                                PathIcon { path: Look.icons.file; size: 14; color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.replace(Lockers.homePath(), "~")
                                    color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                    Accessible.role: Accessible.Link
                                    Accessible.name: qsTr("Open %1").arg(text)
                                    Accessible.onPressAction: Lockers.openProject(modelData)
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Lockers.openProject(modelData) }
                                }
                            }
                        }
                        Row {
                            spacing: 8
                            Field { id: pathField; width: 340; mono: true; placeholder: "~/Projects/blog/compose.yaml"; onAccepted: openButton.clicked() }
                            PushButton { id: openButton; text: qsTr("Open"); onClicked: Lockers.openProject(pathField.text.replace(/^~/, Lockers.homePath())) }
                        }
                    }
                }
            }
        }
        Connections {
            target: Lockers
            function onDone(what, ok, text) { if (what === "openProject" && ok) win.go("project", text) }
        }
    }

    // ---------------------------------------------------------------- one project
    Item {
        id: one
        anchors.fill: parent
        visible: page.name !== "" && page.project !== null
        readonly property var p: page.project || ({ services: [], running: 0, total: 0, file: "", dir: "" })

        PageHeader {
            id: head
            x: 18; y: 14; width: parent.width - 36
            showTile: true; letter: page.name.charAt(0); hue: "#7C3AED"
            title: page.name
            sub: (one.p.file !== "" ? one.p.file.replace(Lockers.homePath(), "~") + " · " : "")
                 + (one.p.total === 0 ? qsTr("not started") : qsTr("%1 of %2 running").arg(one.p.running).arg(one.p.total))
            PushButton { text: qsTr("Update images"); visible: one.p.file !== ""; readonly property string command: "projectUpdate"; onClicked: win.run(command) }
            PushButton {
                // (some running: Stop all, so a project that half started can be stopped, then started again)
                text: one.p.running > 0 ? qsTr("Stop all") : qsTr("Start")
                primary: one.p.running === 0
                readonly property string command: "projectStartStop"
                onClicked: win.run(command)
            }
        }

        // ---- the drawing and the services in one: every service is a row inside the project's own
        // network, and this computer's line runs down the side to the rows that answer on a port.
        // (Before, the drawing grew a tile a service above a list of the same services, so ten
        // services left the list one row.) The compose file sits on the right.
        Rectangle {
            id: pic
            anchors.top: head.bottom; anchors.topMargin: 12
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            x: 18; width: parent.width - 36 - fileSide.width - 14
            radius: Look.heroR
            border.width: 1; border.color: page.hero.border
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: page.hero.a }
                GradientStop { position: 1; color: page.hero.b }
            }
            readonly property var svc: one.p.services || []
            readonly property int gut: 172               // the side the lines run in
            readonly property int busX: 116
            readonly property int pitch: 52              // a row and the gap under it
            readonly property color wire: Look.mono ? Look.ink : page.hero.mid
            // the rows that answer on a port, by their place in the list
            readonly property var portRows: {
                const out = []
                for (let i = 0; i < svc.length; ++i) if ((svc[i].ports || []).length > 0) out.push(i)
                return out
            }
            // where the rows can be seen, in the drawing's own places
            readonly property real seenTop: net.y + rowsFlick.y
            readonly property real seenBottom: seenTop + rowsFlick.height
            // this computer stays put: by the middle of its port rows, as they are unscrolled, and
            // 8 from the drawing's edges
            readonly property real compMid: {
                if (portRows.length === 0) return height / 2
                const m = seenTop + (portRows[0] + portRows[portRows.length - 1]) / 2 * pitch + 23
                return Math.max(8 + 33, Math.min(height - 8 - 33, m))
            }

            Rectangle {
                id: computer
                x: 8; y: pic.compMid - height / 2
                width: 92; height: 66
                radius: Look.ir
                color: Look.cardSolid
                border.width: 1; border.color: Look.cardBorder
                Column {
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.laptop; size: 22; color: Theme.c.text; lineWidth: 2 }
                    Text { width: computer.width - 8; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: qsTr("This computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
            // its line to the bus
            Rectangle {
                visible: pic.portRows.length > 0
                x: computer.x + computer.width; y: pic.compMid - 1
                width: pic.busX - x + 1; height: 2
                color: pic.wire
            }
            // the bus and the lines off it, cut where the rows are cut, so they move with the rows
            Item {
                id: wires
                x: 0; y: pic.seenTop
                width: pic.gut + 14; height: rowsFlick.height
                clip: true
                readonly property real scroll: rowsFlick.contentY
                readonly property real mid: pic.compMid - y
                function rowY(i) { return i * pic.pitch + 23 - scroll }
                Rectangle {
                    visible: pic.portRows.length > 0
                    readonly property real y0: pic.portRows.length ? Math.max(0, Math.min(wires.mid, wires.rowY(pic.portRows[0]))) : 0
                    readonly property real y1: pic.portRows.length ? Math.min(wires.height, Math.max(wires.mid, wires.rowY(pic.portRows[pic.portRows.length - 1]))) : 0
                    x: pic.busX - 1; y: y0 - 1
                    width: 2; height: y1 - y0 + 2
                    color: pic.wire
                }
                Repeater {
                    model: pic.svc.length        // (by place, so the lines aren't made again each second)
                    delegate: Item {
                        required property int index
                        readonly property var modelData: pic.svc[index] || ({})
                        readonly property var port: (modelData.ports || [])[0]
                        readonly property real ty: wires.rowY(index)
                        visible: !!port && ty > -14 && ty < wires.height + 14
                        Rectangle { x: pic.busX; y: parent.ty - 1; width: pic.gut + 12 - pic.busX; height: 2; color: pic.wire }
                        Rectangle { x: pic.busX - 3; y: parent.ty - 3; width: 6; height: 6; radius: Look.square ? 0 : 3; color: pic.wire }
                        // (on a solid card, so the line doesn't show through the pill's soft colour)
                        Rectangle { x: portPill.x; y: portPill.y; width: portPill.width; height: portPill.height; radius: portPill.radius; color: Look.cardSolid }
                        Pill {
                            id: portPill
                            x: 150 - width / 2; y: parent.ty - height / 2
                            tone: "info"; strong: true
                            text: parent.port ? String(parent.port.host) + (parent.port.local ? "" : " ⇄") : ""
                        }
                    }
                }
            }

            Rectangle {
                id: net
                x: pic.gut; y: 8
                width: parent.width - pic.gut - 10
                height: parent.height - 18
                radius: Look.ir + 2
                color: "transparent"
                border.width: 1.5
                border.color: Look.mono ? Look.ink : page.hero.mid
                Text {
                    id: netTitle
                    x: 12; y: 6
                    width: parent.width - 24 - (netCount.visible ? netCount.implicitWidth + 8 : 0); elide: Text.ElideRight
                    text: qsTr("%1’s own network: services find each other by name").arg(page.name)
                    color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Text {
                    id: netCount
                    anchors.right: parent.right; anchors.rightMargin: 12; y: 6
                    // (only when the title fits whole beside it: the head says it too)
                    visible: one.p.total > 0 && net.width - 24 >= netTitle.implicitWidth + 12 + implicitWidth
                    text: qsTr("%1 of %2 running").arg(one.p.running).arg(one.p.total)
                    color: Look.mono ? Look.ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Flickable {
                    id: rowsFlick
                    x: 10; y: 26
                    width: parent.width - 20; height: parent.height - 26 - 2
                    contentHeight: rows.implicitHeight + 8
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Column {
                        id: rows
                        width: rowsFlick.width - (rowsBar.needed ? 12 : 0)
                        spacing: pic.pitch - 46
                        Repeater {
                            // by place: the services are read again each second (their figures), and
                            // the rows stay as they are, only their words change
                            model: pic.svc.length
                            delegate: Rectangle {
                                id: row
                                required property int index
                                readonly property var modelData: pic.svc[index] || ({})
                                readonly property string who: modelData.service || modelData.name || ""
                                width: rows.width; height: 46
                                radius: Look.ir
                                color: Look.cardSolid
                                border.width: 1; border.color: Look.cardBorder
                                opacity: modelData.running ? 1 : 0.62
                                Accessible.role: Accessible.ListItem
                                Accessible.name: who + ", " + ((modelData.reach || "") !== "" ? modelData.reach : qsTr("Inside %1 only").arg(page.name))
                                                 + ", " + (modelData.running ? modelData.cpuText + ", " + modelData.memText : qsTr("Stopped"))
                                Tile { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 26; letter: row.modelData.letter || "?"; hue: row.modelData.hue || "#64748B" }
                                Column {
                                    x: 45; anchors.verticalCenter: parent.verticalCenter
                                    width: nums.x - 9 - x - (spark.visible ? spark.width + 9 : 0)
                                    Row {
                                        spacing: 6
                                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: Look.square ? 0 : 3.5; color: row.modelData.running ? Look.tone("ok").fill : "transparent"; border.width: row.modelData.running ? 0 : 1.5; border.color: Look.tone("none").fill }
                                        Text { width: Math.min(implicitWidth, parent.parent.width - 13); elide: Text.ElideRight; text: row.who; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                                    }
                                    Text { width: parent.width; elide: Text.ElideRight; text: (row.modelData.image || "").replace(/^docker\.io\/(library\/)?/, ""); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                }
                                Spark {
                                    id: spark
                                    anchors.right: nums.left; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                    width: 52; height: 16
                                    visible: !!row.modelData.running && row.width > 300
                                    values: row.modelData.cpuHistory || []
                                    color: pic.wire
                                }
                                Text {
                                    id: nums
                                    anchors.right: termButton.left; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                    width: Math.max(44, implicitWidth)
                                    horizontalAlignment: Text.AlignRight
                                    text: row.modelData.running ? (row.modelData.cpuText || "") + "\n" + (row.modelData.memText || "") : qsTr("Stopped")
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.05
                                }
                                IconButton { id: termButton; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 26; icon: "term"; label: qsTr("Logs and terminal"); onClicked: { win.go("item", row.modelData.name); win.tab = "logs" } }
                            }
                        }
                        Text { visible: pic.svc.length === 0; height: 30; verticalAlignment: Text.AlignVCenter; text: qsTr("Nothing started yet: press Start."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Item { width: 1; height: 1 }
                        Text {
                            x: 2; width: rows.width - 4; wrapMode: Text.Wrap
                            text: qsTr("Its saved data stays when the project is stopped or updated. Ports answer this computer only unless the firewall allows more.")
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                        }
                        Text {
                            x: 2; width: rows.width - 4; wrapMode: Text.Wrap
                            text: qsTr("Runs with docker-compose against Podman, so compose files work as they are.")
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                        }
                        PushButton { text: qsTr("Forget this project"); fontSize: 12; visible: one.p.total === 0; readonly property string command: "projectForget"; onClicked: win.run(command) }
                    }
                }
                ScrollBar { id: rowsBar; flickable: rowsFlick; anchors.right: rowsFlick.right; anchors.top: rowsFlick.top; anchors.bottom: rowsFlick.bottom; width: 10 }
            }
        }

        // ---- the compose file ----
        Item {
            id: fileSide
            anchors.top: head.bottom; anchors.topMargin: 12
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            anchors.right: parent.right; anchors.rightMargin: 18
            // a third of the page, but narrower (to 200) before the rows in the network get under 300
            width: {
                const w = one.width - 36 - 14
                return Math.round(Math.max(200, Math.min(520, w * 0.34, w - (pic.gut + 10 + 20 + 12) - 300)))
            }
            Text { id: fileLabel; text: qsTr("The compose file"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text {
                anchors.right: parent.right
                visible: page.project && page.project.dir !== ""
                text: qsTr("Open its folder")
                color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Open its folder")
                readonly property string command: "projectFolder"
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
            }
            Rectangle {
                property bool upright: true   // (src/language) a compose file reads from the left in every language
                anchors.top: fileLabel.bottom; anchors.topMargin: 6
                anchors.bottom: parent.bottom
                width: parent.width
                radius: Look.ir
                color: Look.code
                border.width: 1; border.color: Look.cardBorder
                clip: true
                ListView {
                    id: yaml
                    anchors.fill: parent; anchors.margins: 8
                    clip: true
                    readonly property var lines: page.name !== "" ? Lockers.projectFile(page.name).split("\n") : []
                    readonly property int longest: lines.reduce((n, l) => Math.max(n, l.length), 0)
                    model: lines
                    // (long lines scroll sideways: the file is narrow beside the network)
                    contentWidth: Math.max(width, 30 + longest * monoChar.advanceWidth + 14)
                    flickableDirection: Flickable.AutoFlickIfNeeded
                    boundsBehavior: Flickable.StopAtBounds
                    TextMetrics { id: monoChar; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5); text: "m" }
                    delegate: Row {
                        required property string modelData
                        required property int index
                        height: Math.round(Theme.fs(11.5) * 1.45)
                        Text { width: 30; horizontalAlignment: Text.AlignRight; rightPadding: 10; text: String(index + 1); color: Theme.c.muted; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                        Text {
                            readonly property var m: /^(\s*-?\s*[\w.-]+:)(.*)$/.exec(modelData)
                            textFormat: Text.PlainText
                            text: m ? m[1] : modelData
                            color: Look.mono ? Look.ink : (Look.dark ? "#C4B5FD" : page.hero.ink)
                            font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5)
                        }
                        Text {
                            readonly property var m: /^(\s*-?\s*[\w.-]+:)(.*)$/.exec(modelData)
                            textFormat: Text.PlainText
                            visible: !!m
                            text: m ? m[2] : ""
                            color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                ScrollBar { flickable: yaml; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 10 }
                ScrollBar { flickable: yaml; horizontal: true; anchors.left: parent.left; anchors.right: parent.right; anchors.rightMargin: 10; anchors.bottom: parent.bottom; height: 10 }
                Text { anchors.centerIn: parent; visible: yaml.count <= 1; text: qsTr("The compose file can’t be read."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    Text {
        anchors.centerIn: parent
        visible: page.name !== "" && page.project === null
        text: qsTr("This project isn’t here any more.")
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
}
