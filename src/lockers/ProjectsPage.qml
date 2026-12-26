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

        // ---- the picture: this computer → ports → services, inside the project's own network ----
        Rectangle {
            id: pic
            anchors.top: head.bottom; anchors.topMargin: 12
            x: 18; width: parent.width - 36
            height: Math.max(170, 60 + svcCol.implicitHeight)
            radius: Look.heroR
            border.width: 1; border.color: page.hero.border
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: page.hero.a }
                GradientStop { position: 1; color: page.hero.b }
            }
            readonly property var svc: one.p.services || []
            Rectangle {
                id: computer
                x: 18; anchors.verticalCenter: parent.verticalCenter
                width: 104; height: 76
                radius: Look.ir
                color: Look.cardSolid
                border.width: 1; border.color: Look.cardBorder
                Column {
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.laptop; size: 24; color: Theme.c.text; lineWidth: 2 }
                    Text { text: qsTr("This computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
            Rectangle {
                id: net
                x: 196; y: 14
                width: Math.min(parent.width - 196 - 16, 330)
                height: parent.height - 28
                radius: Look.ir + 2
                color: "transparent"
                border.width: 1.5
                border.color: Look.mono ? Look.ink : page.hero.mid
                Text {
                    x: 12; y: 6
                    width: parent.width - 24; elide: Text.ElideRight
                    text: qsTr("%1’s own network: services find each other by name").arg(page.name)
                    color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Column {
                    id: svcCol
                    x: 16; y: 28
                    spacing: 8
                    Repeater {
                        model: pic.svc
                        delegate: Rectangle {
                            required property var modelData
                            width: net.width - 32; height: 44
                            radius: Look.ir
                            color: Look.cardSolid
                            border.width: 1; border.color: Look.cardBorder
                            Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: Look.square ? 0 : 4; color: modelData.running ? Look.tone("ok").fill : "transparent"; border.width: modelData.running ? 0 : 1.5; border.color: Look.tone("none").fill }
                            Column {
                                x: 26; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 26 - 90
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.service || modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.image.replace(/^docker\.io\/(library\/)?/, ""); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            Spark { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; width: 76; height: 16; values: modelData.cpuHistory || []; color: Look.mono ? Look.ink : page.hero.mid }
                        }
                    }
                    Text { visible: pic.svc.length === 0; text: qsTr("Nothing started yet: press Start."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            // Lines from this computer to the services that answer on a port, with the port on them
            Repeater {
                model: pic.svc
                delegate: Item {
                    required property var modelData
                    required property int index
                    readonly property var port: (modelData.ports || [])[0]
                    visible: !!port
                    readonly property real ty: net.y + svcCol.y + index * 52 + 22
                    Rectangle {
                        x: computer.x + computer.width
                        y: Math.min(pic.height / 2, parent.ty)
                        width: 1.5; height: Math.abs(parent.ty - pic.height / 2)
                        color: Look.mono ? Look.ink : page.hero.mid
                        visible: false
                    }
                    Canvas {
                        width: pic.width; height: pic.height
                        onPaint: {
                            const ctx = getContext("2d"); ctx.reset()
                            ctx.strokeStyle = Look.mono ? Look.ink : page.hero.mid; ctx.lineWidth = 2
                            const x0 = computer.x + computer.width, y0 = pic.height / 2, x1 = net.x + svcCol.x, y1 = parent.ty
                            ctx.beginPath(); ctx.moveTo(x0, y0); ctx.bezierCurveTo(x0 + 40, y0, x1 - 40, y1, x1, y1); ctx.stroke()
                        }
                    }
                    Pill {
                        x: computer.x + computer.width + 18
                        y: (pic.height / 2 + parent.ty) / 2 - height / 2
                        tone: "info"; strong: true
                        text: parent.port ? String(parent.port.host) + (parent.port.local ? "" : " ⇄") : ""
                    }
                }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - net.x - net.width - 40)
                visible: width > 80
                wrapMode: Text.Wrap
                text: qsTr("Its saved data stays when the project is stopped or updated. Ports answer this computer only unless the firewall allows more.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
            }
        }

        // ---- services, and the compose file ----
        Item {
            anchors.top: pic.bottom; anchors.topMargin: 12
            anchors.left: parent.left; anchors.leftMargin: 18
            anchors.right: parent.right; anchors.rightMargin: 18
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            // (a project of many services scrolls; the compose file beside it keeps its place)
            Flickable {
                id: svcFlick
                width: Math.min(360, parent.width * 0.45); height: parent.height
                contentHeight: svcList.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: svcList
                    width: svcFlick.width - (svcBar.needed ? 12 : 0)
                    spacing: 7
                    Text { text: qsTr("Services"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Repeater {
                        model: pic.svc
                        delegate: Rectangle {
                            required property var modelData
                            width: svcList.width; height: 50
                            radius: Look.ir
                            color: Look.card
                            border.width: 1; border.color: Look.cardBorder
                            Tile { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 28; letter: modelData.letter; hue: modelData.hue }
                            Column {
                                x: 48; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 48 - 130
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.service || modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.reach !== "" ? modelData.reach : qsTr("Inside %1 only").arg(page.name); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            Text {
                                anchors.right: termButton.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: Text.AlignRight
                                text: modelData.cpuText + "\n" + modelData.memText
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            IconButton { id: termButton; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; icon: "term"; label: qsTr("Logs and terminal"); onClicked: { win.go("item", modelData.name); win.tab = "logs" } }
                        }
                    }
                    Text {
                        width: svcList.width; wrapMode: Text.Wrap
                        text: qsTr("Runs with docker-compose against Podman, so compose files work as they are.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    PushButton { text: qsTr("Forget this project"); fontSize: 12; visible: one.p.total === 0; readonly property string command: "projectForget"; onClicked: win.run(command) }
                }
            }
            ScrollBar { id: svcBar; flickable: svcFlick; anchors.left: svcFlick.right; anchors.leftMargin: -10; anchors.top: svcFlick.top; anchors.bottom: svcFlick.bottom; width: 10 }
            Item {
                anchors.left: svcFlick.right; anchors.leftMargin: 12
                anchors.right: parent.right
                height: parent.height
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
                        model: page.name !== "" ? Lockers.projectFile(page.name).split("\n") : []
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
                    Text { anchors.centerIn: parent; visible: yaml.count <= 1; text: qsTr("The compose file can’t be read."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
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
