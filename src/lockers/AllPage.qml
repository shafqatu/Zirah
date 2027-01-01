import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Everything (or only containers, or only boxes): the live card on top
// (how many run, processor over the last minute, memory by container) and
// the list, each row with its own live processor line and memory.
Item {
    id: page
    property string kind: "all"           // all, containers, boxes
    property string filter: ""
    property string show: kind === "containers" ? "container" : (kind === "boxes" ? "box" : "")
    readonly property var totals: Lockers.totals
    readonly property var deep: Look.deepOf("#4F46E5")

    function matches(row) {
        if (show !== "" && row.kind !== show) return false
        if (filter === "") return true
        const f = filter.toLowerCase()
        return row.name.toLowerCase().includes(f) || row.image.toLowerCase().includes(f) || row.project.toLowerCase().includes(f)
    }

    Column {
        id: top
        x: 18; y: 14
        width: parent.width - 36
        spacing: 12

        PageHeader {
            width: parent.width
            title: page.kind === "containers" ? qsTr("Containers") : (page.kind === "boxes" ? qsTr("Linux boxes") : qsTr("Everything"))
            sub: page.kind === "boxes" ? qsTr("Other Linux systems for apps made for them, on Zirah’s desktop.")
                 : page.kind === "containers" ? qsTr("Programs such as databases and web servers, each from its image.")
                 : qsTr("Containers and Linux boxes on this computer, live.")
            PushButton { text: qsTr("Open a project…"); visible: page.kind !== "boxes"; readonly property string command: "openProject"; onClicked: win.run(command) }
            PushButton { id: newButton; text: page.kind === "boxes" ? qsTr("New Linux box") : qsTr("New container"); primary: true
                         readonly property string command: page.kind === "boxes" ? "newBox" : "newContainer"
                         onClicked: win.run(command)
                         // (New Container has a key: its tip names it)
                         HoverHandler { id: newHover }
                         HoverTip { target: newButton; hovered: newHover.hovered && newButton.command === "newContainer"; commands: win.commandList; command: newButton.command; text: newButton.text } }
            PushButton { text: qsTr("New Linux box"); visible: page.kind === "all"; readonly property string command: "newBox"; onClicked: win.run(command) }
        }

        // ---- right now: running, processor, memory ----
        Rectangle {
            width: parent.width
            height: 118
            radius: Look.heroR
            border.width: Look.mono ? 1 : (Look.classic ? 1 : 0)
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
                    width: 132
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text { text: qsTr("RIGHT NOW"); color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { text: qsTr("%n running", "", page.totals.running || 0); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("%1 stopped").arg(page.totals.stopped || 0) + "\n"
                              + ((page.totals.projectCount || 0) === 1 ? qsTr("1 project") : qsTr("%1 projects").arg(page.totals.projectCount || 0)) + ", "
                              + ((page.totals.boxes || 0) === 1 ? qsTr("1 box") : qsTr("%1 boxes").arg(page.totals.boxes || 0))
                        color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                    }
                }
                Column {
                    width: parent.width - 132 - 262 - 44
                    spacing: 5
                    Row {
                        // (within its column: longer words are cut short, not over Memory beside it)
                        width: parent.width
                        spacing: 8
                        Text { id: cpuHead; text: qsTr("Processor"); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text {
                            width: Math.max(0, Math.min(implicitWidth, parent.width - cpuHead.width - 8)); elide: Text.ElideRight
                            text: qsTr("%1% of %2 cores, last minute").arg(Math.round(page.totals.cpu || 0)).arg(page.totals.cores || 1)
                            color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Item {
                        width: parent.width; height: 54
                        Repeater { model: 3; Rectangle { required property int index; y: (index + 1) * 54 / 4; width: parent.width; height: 1; color: Qt.rgba(1, 1, 1, Look.mono ? 0.4 : 0.16) } }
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
                        text: Lockers.items.count === 0 ? qsTr("Nothing running yet") : qsTr("Updated every second")
                        color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Column {
                    width: 262
                    spacing: 7
                    Row {
                        spacing: 8
                        Text { text: qsTr("Memory"); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text {
                            text: qsTr("%1 of %2").arg(Lockers.niceSize(page.totals.memUsed || 0)).arg(Lockers.niceSize(page.totals.memTotal || 0))
                            color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Rectangle {
                        width: parent.width; height: 14
                        radius: Look.square ? 0 : 7
                        color: Qt.rgba(1, 1, 1, Look.mono ? 0.25 : 0.18)
                        clip: true
                        Row {
                            anchors.fill: parent
                            Repeater {
                                model: page.totals.memParts || []
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    width: page.totals.memUsed > 0 ? modelData.bytes / page.totals.memUsed * parent.width : 0
                                    height: parent.height
                                    color: Look.partColor(index)
                                    border.width: Look.mono ? 1 : 0
                                    border.color: Look.ink
                                }
                            }
                        }
                    }
                    Grid {
                        columns: 2
                        columnSpacing: 10; rowSpacing: 3
                        Repeater {
                            model: (page.totals.memParts || []).slice(0, 4)
                            delegate: Row {
                                required property var modelData
                                required property int index
                                width: 126
                                spacing: 6
                                Rectangle { width: 8; height: 8; radius: Look.square ? 0 : 2; color: Look.partColor(index); anchors.verticalCenter: parent.verticalCenter; border.width: Look.mono ? 1 : 0; border.color: page.deep.text }
                                Text {
                                    width: 112; elide: Text.ElideRight
                                    text: modelData.name + "  " + modelData.text
                                    color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---- the filter ----
        Row {
            width: parent.width
            spacing: 10
            Segmented {
                id: kinds
                options: [{ label: qsTr("All · %1").arg(page.totals.all || 0), value: "all" },
                          { label: qsTr("Containers · %1").arg(page.totals.containers || 0), value: "containers" },
                          { label: qsTr("Linux boxes · %1").arg(page.totals.boxes || 0), value: "boxes" }]
                current: page.kind
                onPicked: (v) => win.run(win.goIds[v])
            }
        }
    }

    // ---- the list ----
    Rectangle {
        id: listCard
        anchors.top: top.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        radius: Look.ir + 2
        color: Look.card
        border.width: 1
        border.color: Look.cardBorder
        clip: true

        Row {
            id: heads
            x: 12; height: 30
            spacing: 10
            Repeater {
                model: [[qsTr("Name"), 208], [qsTr("Status"), 90], [qsTr("Processor"), 98], [qsTr("Memory"), 92], [qsTr("Reached at"), 150]]
                Text {
                    required property var modelData
                    width: modelData[1]; height: 30
                    verticalAlignment: Text.AlignVCenter
                    text: modelData[0]
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
        }
        Rectangle { y: 30; width: parent.width; height: 1; color: Look.line }

        ListView {
            id: list
            anchors.fill: parent
            anchors.topMargin: 31
            clip: true
            model: Lockers.items
            boundsBehavior: Flickable.StopAtBounds
            delegate: ItemRow {
                width: list.width
                visible: page.matches(rowData)
                height: visible ? 48 : 0
            }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: list.top; anchors.bottom: parent.bottom; width: 10 }

        // Nothing yet
        Column {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 15
            width: Math.min(440, parent.width - 40)
            spacing: 10
            visible: Lockers.items.count === 0 || (page.show === "box" && (page.totals.boxes || 0) === 0) || (page.show === "container" && (page.totals.containers || 0) === 0)
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons[page.show === "box" ? "box" : "cube"]; size: 40; color: Theme.c.muted; lineWidth: 1.6 }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: page.show === "box" ? qsTr("No Linux boxes yet. A box runs apps made for Ubuntu, Fedora or another Linux, with their windows here.")
                                          : qsTr("Nothing here yet. Get an image and make a container from it, open a project’s compose file, or make a Linux box.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.2
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                PushButton { text: qsTr("Get an image"); visible: page.show !== "box"; readonly property string command: "goImages"; onClicked: win.run(command) }
                PushButton { text: qsTr("New Linux box"); primary: page.show === "box"; readonly property string command: "newBox"; onClicked: win.run(command) }
            }
        }
    }
}
