import QtQuick
import Zirah.Ui
import Zirah.Lockers

// One virtual machine: Overview (live processor and memory, what it may
// take and how it starts, its firmware, chip and screen in plain words),
// Snapshots (go back to before) and Walls (what it can reach).
Item {
    id: page
    property string name: ""
    readonly property var v: Machines.revision >= 0 ? Machines.machine(name) : ({})
    property var snaps: []
    property string picked: ""                 // a snapshot to go back to
    property string label: ""
    // Machine › Take a Snapshot (and the button): named with what's typed beside it
    function takeSnapshot() { Machines.takeSnapshot(page.name, labelField.text); labelField.text = "" }
    readonly property var hero: Look.heroOf("#0E7490")
    function readSnaps() { snaps = Machines.snapshots(name); if (!snaps.find(s => s.tag === picked)) picked = "" }
    Component.onCompleted: readSnaps()
    onNameChanged: readSnaps()
    Connections { target: Machines; function onSnapshotsChanged(n) { if (n === page.name) page.readSnaps() } }

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: page.name
        sub: (page.v.os || "") + " · " + (page.v.running ? qsTr("running for %1").arg(Machines.since(page.v.since)) : page.v.starting ? qsTr("starting…") : qsTr("stopped"))
             + " · " + ((page.v.cores || 0) === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(page.v.cores || 0)) + " · " + Machines.niceSize(page.v.mem || 0)
        PushButton { visible: !!page.v.running; text: qsTr("Open window"); readonly property string command: "machineWindow"; onClicked: win.run(command) }
        PushButton {
            text: page.v.running ? qsTr("Shut down") : qsTr("Start")
            primary: !page.v.running
            enabled: !page.v.starting && Machines.qemu
            readonly property string command: page.v.running ? "machineShutDown" : "machineStart"
            onClicked: win.run(command)
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: "more"; label: qsTr("More")
            onClicked: win.vmMenu(this, page.v)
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
                model: [["overview", qsTr("Overview")], ["snapshots", qsTr("Snapshots")], ["copies", qsTr("Copies", "Lockers: the saved copies (backups) of a locker")], ["walls", qsTr("Walls")]]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: win.tab === modelData[0] || (modelData[0] === "overview" && !["snapshots", "walls", "copies"].includes(win.tab))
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
        id: flick
        anchors.top: tabs.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        contentHeight: (win.tab === "snapshots" ? snapCol : win.tab === "walls" ? wallCol : win.tab === "copies" ? copyCol : overCol).implicitHeight + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        // ================= Overview =================
        Column {
            id: overCol
            visible: !["snapshots", "walls", "copies"].includes(win.tab)
            x: 18; width: flick.width - 36
            spacing: 12

            Rectangle {
                visible: !!page.v.lastError && !page.v.running
                width: parent.width; height: errText.implicitHeight + 20
                radius: Look.ir
                color: Look.tone("bad").soft; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Text {
                    id: errText
                    x: 12; y: 10; width: parent.width - 24; wrapMode: Text.Wrap
                    text: qsTr("It didn’t start last time: %1").arg(page.v.lastError || "")
                    color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: (parent.width - 12) * 0.58; height: 128
                    radius: Look.ir + 2
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Text { x: 14; y: 12; text: qsTr("Processor, last minute"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 14; y: 12
                        text: page.v.running ? ((page.v.cores || 0) === 1 ? qsTr("%1% of 1 core").arg(Math.round(page.v.cpu || 0)) : qsTr("%1% of %2 cores").arg(Math.round(page.v.cpu || 0)).arg(page.v.cores || 0)) : qsTr("Not running")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Spark {
                        x: 14; y: 40; width: parent.width - 28; height: 72
                        values: (page.v.cpuHistory || []).length > 1 ? page.v.cpuHistory : [0, 0]
                        ceiling: 100
                        color: Look.mono ? Look.ink : page.hero.mid
                        fill: Look.mono ? "transparent" : Look.rgba(page.hero.mid, 0.12)
                        lineWidth: 2
                    }
                }
                Rectangle {
                    width: (parent.width - 12) * 0.42; height: 128
                    radius: Look.ir + 2
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Text { x: 14; y: 12; text: qsTr("Memory"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 14; y: 12
                        text: page.v.running ? qsTr("%1 of %2").arg(Machines.niceSize(page.v.memUsed || 0)).arg(Machines.niceSize(page.v.mem || 0)) : Machines.niceSize(page.v.mem || 0)
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Rectangle {
                        x: 14; y: 42; width: parent.width - 28; height: 14
                        radius: Look.square ? 0 : 7
                        color: Look.track; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Rectangle {
                            width: page.v.running ? Math.min(1, (page.v.memUsed || 0) / Math.max(1, page.v.mem || 1)) * parent.width : 0
                            height: parent.height; radius: parent.radius
                            color: Look.mono ? Look.ink : page.hero.mid
                        }
                    }
                    Text {
                        x: 14; y: 64; width: parent.width - 28; elide: Text.ElideRight
                        text: qsTr("Given %1 · Zirah keeps %2").arg(Machines.niceSize(page.v.mem || 0)).arg(Machines.niceSize(Machines.hostMemory - (page.v.mem || 0)))
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        x: 14; y: 92
                        spacing: 10
                        Toggle { anchors.verticalCenter: parent.verticalCenter; checked: !!page.v.atLogin; name: qsTr("Starts when you log in"); onToggled: (on) => Machines.setAtLogin(page.name, on) }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Starts when you log in"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 12
                VmResources {
                    width: (parent.width - 12) * 0.66
                    showDisk: false
                    cores: page.v.cores || 1; memoryGB: Math.round((page.v.memoryMB || 1024) / 1024)
                    onCoresPicked: (n) => Machines.setResources(page.name, n, page.v.memoryMB)
                    onMemoryPicked: (gb) => Machines.setResources(page.name, page.v.cores, gb * 1024)
                }
                Rectangle {
                    width: (parent.width - 12) * 0.34; height: 92
                    radius: Look.ir + 2
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Text { x: 12; y: 10; text: qsTr("DISK"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text {
                        x: 12; y: 28
                        text: qsTr("%1 of %2 GB").arg(Machines.niceSize(page.v.diskUsed || 0)).arg(page.v.diskGB || 0)
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    }
                    Text {
                        x: 12; y: 60; width: parent.width - 24; wrapMode: Text.Wrap
                        text: qsTr("Cores and memory change at the next start.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // In plain words, for when something won't start
            Rectangle {
                width: parent.width; height: facts.implicitHeight + 8
                radius: Look.ir + 2
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: facts
                    x: 14; y: 4; width: parent.width - 28
                    Repeater {
                        model: [
                            [qsTr("Firmware"), page.v.secureBoot ? qsTr("UEFI with Secure Boot (Microsoft’s keys)") : qsTr("UEFI")],
                            [qsTr("Security chip"), page.v.tpm ? qsTr("TPM 2.0, virtual, kept with this VM") : qsTr("None")],
                            [qsTr("Screen"), qsTr("In a Zirah window, through QEMU’s D-Bus display")],
                            [qsTr("Network"), page.v.network === "none" ? qsTr("None") : qsTr("Online, through the app firewall as “%1”").arg(page.name)],
                            [qsTr("Its files"), qsTr("~/Virtual machines/%1 · %2 with snapshots").arg(page.name).arg(Machines.niceSize(page.v.diskUsed || 0))],
                            [qsTr("Chip"), page.v.fits ? (Machines.kvm ? qsTr("%1, the same as this computer: full speed").arg(page.v.archWords) : qsTr("%1, emulated: this computer has no hardware virtualisation for it").arg(page.v.archWords))
                                                     : qsTr("%1: another chip (later, as a second add-on)").arg(page.v.archWords)],
                            [qsTr("Disc"), page.v.disc ? page.v.discName + (page.v.discThere ? "" : qsTr(" (not there any more)")) : qsTr("None")]
                        ]
                        delegate: Item {
                            id: fact
                            required property var modelData
                            required property int index
                            width: facts.width; height: 34
                            Rectangle { visible: fact.index > 0; width: parent.width; height: 1; color: Look.line }
                            Text { width: 150; anchors.verticalCenter: parent.verticalCenter; text: fact.modelData[0]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Text { x: 160; width: parent.width - 160 - 80; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: fact.modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Text {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                visible: fact.index === 4 || (fact.index === 6 && !!page.v.disc) || fact.index === 3
                                text: fact.index === 4 ? qsTr("Show") : fact.index === 6 ? qsTr("Take out") : (page.v.network === "none" ? qsTr("Go online") : qsTr("Go offline"))
                                color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                                Accessible.role: Accessible.Button
                                Accessible.name: text
                                readonly property string command: fact.index === 4 ? "machineFiles" : fact.index === 6 ? "machineEject" : "machineNetwork"
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor
                                    onClicked: win.run(parent.command)
                                }
                            }
                        }
                    }
                }
            }
        }

        // ================= Snapshots =================
        Column {
            id: snapCol
            visible: win.tab === "snapshots"
            x: 18; width: flick.width - 36
            spacing: 12

            // The timeline: each snapshot's screen on a line, now at the end
            Rectangle {
                id: timeline
                width: parent.width; height: 214
                radius: Look.heroR
                border.width: 1; border.color: page.hero.border
                gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: page.hero.a } GradientStop { position: 1; color: page.hero.b } }
                readonly property var items: page.snaps.concat([{ tag: "", label: qsTr("Now"), now: true, screen: page.v.screen || "" }])
                readonly property real step: (width - 40) / Math.max(1, items.length)
                Rectangle { x: 20; y: 150; width: parent.width - 40; height: 2; color: Look.mono ? Look.ink : (Look.dark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.2)) }
                Repeater {
                    model: timeline.items
                    delegate: Item {
                        id: snap
                        required property var modelData
                        required property int index
                        readonly property bool on: modelData.tag !== "" && modelData.tag === page.picked
                        x: 20 + index * timeline.step + (timeline.step - width) / 2; y: 14
                        width: Math.min(150, timeline.step - 12); height: 190
                        Rectangle {
                            width: parent.width; height: Math.round(width * 0.6)
                            radius: Look.square ? 0 : 6
                            color: "transparent"
                            border.width: snap.on ? 3 : 1
                            border.color: snap.on ? Look.accent : Look.cardBorder
                            VmPicture { anchors.fill: parent; anchors.margins: snap.on ? 3 : 1; source: snap.modelData.screen || ""; look: page.v.look || "linux"; dim: !snap.modelData.now && !snap.on }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: qsTr("Snapshot %1").arg(snap.modelData.name || snap.modelData.label || "")
                            Accessible.checked: snap.on
                            MouseArea { anchors.fill: parent; enabled: !snap.modelData.now; cursorShape: Qt.PointingHandCursor; onClicked: page.picked = snap.on ? "" : snap.modelData.tag }
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 130
                            width: 14; height: 14; radius: Look.square ? 0 : 7
                            color: snap.modelData.now ? Look.tone("ok").fill : snap.on ? Look.accentFill : (Look.mono ? Look.paper : Look.tone("none").fill)
                            border.width: Look.mono ? 2 : 3; border.color: Look.mono ? Look.ink : Look.paper
                        }
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 150
                            width: parent.width
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: snap.modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: snap.on ? Font.Bold : Font.DemiBold }
                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                text: snap.modelData.now ? (page.v.running ? qsTr("running") : qsTr("stopped"))
                                      : Qt.formatDateTime(new Date(snap.modelData.when * 1000), "d MMM, hh:mm") + (snap.modelData.memory ? qsTr(" · with memory") : "")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
            }

            // Going back
            Rectangle {
                id: goBackCard
                visible: page.picked !== ""
                readonly property var s: page.snaps.find(x => x.tag === page.picked) || ({})
                width: parent.width; height: backCol.implicitHeight + 24
                radius: Look.ir + 2
                color: Look.tone("warn").soft; border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba("#F59E0B", 0.4)
                PathIcon { x: 14; y: 14; path: "M9 14L4 9l5-5 M4 9h10a6 6 0 0 1 0 12h-3"; size: 20; lineWidth: 2.2; color: Look.tone("warn").ink }
                Column {
                    id: backCol
                    x: 46; y: 12; width: parent.width - 60
                    spacing: 4
                    Text { text: qsTr("Go back to “%1”?").arg(goBackCard.s.label || ""); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: (goBackCard.s.memory
                                   ? qsTr("%1 starts again as it was then, %2, with its virtual chip’s keys as they were.")
                                   : qsTr("%1’s disk, firmware settings and virtual chip go back to %2 (its memory wasn’t kept), so it stops first and starts from there."))
                                  .arg(page.name).arg(Qt.formatDateTime(new Date((goBackCard.s.when || 0) * 1000), "d MMM, hh:mm"))
                              + " " + qsTr("What changed since is lost, unless you take a snapshot of now first.")
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        spacing: 8
                        topPadding: 6
                        PushButton { text: qsTr("Cancel"); onClicked: page.picked = "" }
                        PushButton { text: qsTr("Take one of now first"); readonly property string command: "snapshotNowFirst"; onClicked: win.run(command) }
                        PushButton { text: qsTr("Go back"); danger: true; readonly property string command: "snapshotGoBack"; onClicked: win.run(command) }
                        PushButton { text: qsTr("Delete this snapshot"); readonly property string command: "snapshotDelete"; onClicked: win.run(command) }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 10
                Field { id: labelField; width: 240; placeholder: qsTr("What it’s before (e.g. the big update)"); anchors.verticalCenter: parent.verticalCenter }
                PushButton { text: qsTr("Take a snapshot"); primary: true; anchors.verticalCenter: parent.verticalCenter; readonly property string command: "takeSnapshot"; onClicked: win.run(command) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (page.snaps.length === 1 ? qsTr("1 snapshot") : qsTr("%1 snapshots").arg(page.snaps.length)) + " · " + qsTr("%1, inside %2’s disk").arg(Machines.niceSize(page.v.diskUsed || 0)).arg(page.name)
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("The whole machine goes back: its disk, its memory if it was running, and its virtual chip’s keys. Snapshots live inside its disk file and count in its size.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        // ================= Copies (Zirah Backup) =================
        Loader {
            id: copyCol
            active: win.tab === "copies"
            visible: active
            x: 18; width: flick.width - 36
            sourceComponent: CopiesTab { width: copyCol.width; name: page.name; kind: "vm" }
        }

        // ================= Walls =================
        Column {
            id: wallCol
            visible: win.tab === "walls"
            x: 18; width: flick.width - 36
            spacing: 12
            VmWalls { width: parent.width; v: page.v }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: parent.bottom; width: 10 }
}
