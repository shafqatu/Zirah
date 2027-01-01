import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Virtual machines, as on the board: the live card on top (how many run,
// the processor they use, the memory given to them) and a card per VM with
// its screen, live.
Item {
    id: page
    property string filter: ""
    readonly property var totals: Machines.totals
    readonly property var deep: Look.deepOf("#0E7490")
    // Names only: each card reads its VM (Machines.machine) whenever anything changes
    readonly property var shown: Machines.names.filter(n => filter === "" || n.includes(filter.toLowerCase())
                                                            || (Machines.machine(n).os || "").toLowerCase().includes(filter.toLowerCase()))
    readonly property real gib: 1073741824

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 30
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 18; y: 14
            width: flick.width - 36
            spacing: 12

            PageHeader {
                width: parent.width
                title: qsTr("Virtual machines")
                sub: qsTr("Whole other systems, each in a window of its own.")
                PushButton { text: qsTr("Disc images…"); readonly property string command: "goDiscs"; onClicked: win.run(command) }
                PushButton { text: qsTr("New…"); primary: true; readonly property string command: "newVm"; onClicked: win.run(command) }
            }

            // QEMU isn't here yet: the add-on, with its size
            AddonCard { width: parent.width; visible: !Machines.qemu }

            // ---- right now ----
            Rectangle {
                width: parent.width
                height: 118
                visible: Machines.names.length > 0
                radius: Look.heroR
                border.width: Look.mono || Look.classic ? 1 : 0
                border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 20; anchors.rightMargin: 20; anchors.topMargin: 14; anchors.bottomMargin: 14
                    spacing: 22
                    Column {
                        width: 150
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text { text: qsTr("RIGHT NOW"); color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                        Text { text: qsTr("%n running", "", page.totals.running || 0); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("%1 stopped · %2 virtual machines").arg(page.totals.stopped || 0).arg(page.totals.count || 0)
                            color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Column {
                        width: parent.width - 150 - 300 - 44
                        spacing: 5
                        Text { text: qsTr("Processor"); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Item {
                            width: parent.width; height: 50
                            Repeater { model: 3; Rectangle { required property int index; y: (index + 1) * 50 / 4; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, Look.mono ? 0.4 : 0.16) } }
                            Spark {
                                anchors.fill: parent
                                values: page.totals.cpuHistory || []
                                ceiling: Math.max(10, ...(page.totals.cpuHistory || [0]).map(v => v * 1.3))
                                color: page.deep.text
                                fill: Qt.rgba(1, 1, 1, Look.mono ? 0.3 : 0.2)
                                lineWidth: 2
                            }
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: (page.totals.running || 0) === 0 ? qsTr("Nothing running")
                                  : qsTr("%1 of %2 cores given").arg(page.totals.coresGiven || 0).arg(Machines.hostCores)
                                    + (page.totals.busiest ? qsTr(" · busiest: %1").arg(page.totals.busiest) : "")
                            color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Column {
                        width: 300
                        spacing: 7
                        // (cut short inside the column, whole in its tip: German's "… an laufende VMs vergeben")
                        Row {
                            width: parent.width
                            spacing: 8
                            Text { id: memLabel; text: qsTr("Memory"); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text {
                                id: memWords
                                width: Math.max(0, Math.min(implicitWidth, parent.width - memLabel.width - 8))
                                elide: Text.ElideRight
                                text: qsTr("%1 of %2 given to running VMs").arg(Machines.niceSize(page.totals.memGiven || 0)).arg(Machines.niceSize(Machines.hostMemory))
                                color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                HoverHandler { id: memHover }
                                HoverTip { target: memWords; hovered: memHover.hovered && memWords.truncated; text: memWords.text }
                            }
                        }
                        Rectangle {
                            id: memBar
                            width: parent.width; height: 14
                            radius: Look.square ? 0 : 7
                            color: Qt.rgba(1, 1, 1, Look.mono ? 0.25 : 0.18)
                            clip: true
                            readonly property var parts: (page.totals.memParts || []).concat([{ name: qsTr("Zirah and apps"), bytes: page.totals.memOthers || 0 }])
                            Row {
                                anchors.fill: parent
                                Repeater {
                                    model: memBar.parts
                                    delegate: Rectangle {
                                        required property var modelData
                                        required property int index
                                        width: modelData.bytes / Machines.hostMemory * memBar.width
                                        height: parent.height
                                        color: Look.partColor(index)
                                        border.width: Look.mono ? 1 : 0
                                        border.color: Look.ink
                                    }
                                }
                            }
                        }
                        Flow {
                            width: parent.width
                            spacing: 10
                            Repeater {
                                model: memBar.parts.concat([{ name: qsTr("Free"), bytes: page.totals.memFree || 0, free: true }])
                                delegate: Row {
                                    required property var modelData
                                    required property int index
                                    spacing: 5
                                    Rectangle {
                                        width: 8; height: 8; radius: Look.square ? 0 : 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: modelData.free ? "transparent" : Look.partColor(index)
                                        border.width: Look.mono || modelData.free ? 1 : 0; border.color: page.deep.text
                                    }
                                    Text {
                                        text: modelData.name + " " + Machines.niceSize(modelData.bytes)
                                        color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ---- the machines ----
            Grid {
                id: grid
                width: parent.width
                columns: width > 1100 ? 3 : 2
                spacing: 12
                Repeater {
                    model: page.shown
                    delegate: Rectangle {
                        id: card
                        required property var modelData
                        readonly property var v: Machines.revision >= 0 ? Machines.machine(modelData) : ({})
                        width: (grid.width - grid.spacing * (grid.columns - 1)) / grid.columns
                        height: shot.height + 96
                        radius: Look.ir + 2
                        color: cardMouse.containsMouse ? Look.mix(Look.cardSolid, Look.accentFill, Look.dark ? 0.06 : 0.03) : Look.card
                        border.width: 1
                        border.color: Look.cardBorder
                        clip: true
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Virtual machine %1").arg(card.v.name || "")
                        MouseArea { id: cardMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.go("vm", card.v.name) }

                        VmPicture {
                            id: shot
                            x: 1; y: 1
                            width: parent.width - 2
                            height: Math.round(width * 0.32)
                            r: Look.square ? 0 : Look.ir + 1
                            source: card.v.screen || ""
                            look: card.v.look
                            dim: !card.v.running
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.cardBorder }
                            Pill {
                                visible: card.v.running && card.v.emulated
                                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
                                text: qsTr("Emulated, slow"); tone: "warn"; fontSize: 10.5
                            }
                        }
                        Column {
                            x: 14; anchors.top: shot.bottom; anchors.topMargin: 10
                            width: parent.width - 28
                            spacing: 8
                            Item {
                                width: parent.width; height: nameCol.implicitHeight
                                Column {
                                    id: nameCol
                                    width: parent.width - stateRow.width - 10
                                    Text { width: parent.width; elide: Text.ElideRight; text: card.v.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                                    Text { width: parent.width; elide: Text.ElideRight; text: card.v.os; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                                Row {
                                    id: stateRow
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6
                                    Rectangle {
                                        width: 8; height: 8; radius: Look.square ? 0 : 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: card.v.running ? Look.tone(card.v.paused ? "warn" : "ok").fill : (Look.mono ? Look.paper : Look.tone("none").fill)
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    }
                                    Text {
                                        text: card.v.state === "paused" ? qsTr("Paused") : card.v.running ? qsTr("Running") : card.v.starting ? qsTr("Starting…") : qsTr("Stopped")
                                        color: card.v.running ? Look.tone(card.v.paused ? "warn" : "ok").ink : Theme.c.muted
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    }
                                }
                            }
                            Item {
                                width: parent.width; height: 32
                                Spark {
                                    id: cardSpark
                                    width: 110; height: 26
                                    anchors.verticalCenter: parent.verticalCenter
                                    values: (card.v.cpuHistory || []).length > 1 ? card.v.cpuHistory : [0, 0]
                                    ceiling: 100
                                    color: card.v.running ? (Look.mono ? Look.ink : Look.heroOf("#0E7490").mid) : Look.line
                                }
                                Column {
                                    anchors.left: cardSpark.right; anchors.leftMargin: 12
                                    anchors.right: action.left; anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: ((card.v.cores) === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(card.v.cores)) + " · " + Machines.niceSize(card.v.mem)
                                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    }
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: card.v.running ? qsTr("Memory %1 of %2").arg(Machines.niceSize(card.v.memUsed)).arg(Machines.niceSize(card.v.mem))
                                                             : (card.v.snapshotCount === 1 ? qsTr("Disk %1 · 1 snapshot").arg(Machines.niceSize(card.v.diskUsed)) : qsTr("Disk %1 · %2 snapshots").arg(Machines.niceSize(card.v.diskUsed)).arg(card.v.snapshotCount))
                                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                }
                                PushButton {
                                    id: action
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    fontSize: 12
                                    text: card.v.running ? qsTr("Open window") : qsTr("Start")
                                    primary: !card.v.running
                                    enabled: !card.v.starting && Machines.qemu
                                    onClicked: card.v.running ? Machines.openWindow(card.v.name) : win.startVm(card.v.name)
                                }
                            }
                        }
                    }
                }
            }

            // Nothing yet
            Column {
                width: parent.width
                visible: Machines.names.length === 0
                spacing: 10
                topPadding: 30
                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.vm; size: 40; color: Theme.c.muted; lineWidth: 1.6 }
                Text {
                    width: Math.min(480, parent.width); anchors.horizontalCenter: parent.horizontalCenter
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("No virtual machines yet. A virtual machine runs a whole other system, Windows too, in a window of its own: from a disc image, Windows 11, Zirah itself or a ready-made Linux.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.2
                }
                PushButton { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("New virtual machine"); primary: true; readonly property string command: "newVm"; onClicked: win.run(command) }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 10 }
}
