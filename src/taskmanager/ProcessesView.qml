import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Icons.js" as Icons

// The Processes tab: apps, background tasks and Zirah itself, with how much
// processor, memory and disk each uses right now.
Item {
    id: view
    property string selected: ""
    signal endRequested()
    signal asked(string id)          // a command of the window's list (Main.qml's run): sorting
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var columns: [
        { id: "cpu", label: qsTr("CPU"), total: Monitor.totals.cpuText || "", pct: Monitor.totals.cpu || 0, width: 96 },
        { id: "mem", label: qsTr("Memory"), total: Monitor.totals.memoryText || "", pct: Monitor.totals.memory || 0, width: 110 },
        { id: "disk", label: qsTr("Disk"), total: Monitor.totals.diskText || "", pct: Monitor.totals.disk || 0, width: 96 },
        { id: "energy", label: qsTr("Energy"), total: "", pct: 0, width: 100 }
    ]
    // Fewer numbers in a narrow window: Energy, then Disk, go before a process's
    // name has under 180 points (at the narrowest window the names ran under the
    // numbers, 25 Dec 2026)
    readonly property int numbersShown: width - 20 - (96 + 110 + 96 + 100) >= 180 ? 4 : (width - 20 - (96 + 110 + 96) >= 180 ? 3 : 2)
    readonly property var shownColumns: columns.slice(0, numbersShown)
    readonly property real numbersWidth: [96, 110, 96, 100].slice(0, numbersShown).reduce(function (a, b) { return a + b }, 0)
    // A light tint that grows with use, like the design's heat map
    function heat(pct) {
        if (c.mono || pct <= 0) return "transparent"
        const a = Math.min(pct, 60) / 60 * 0.16
        return Theme.t.dark ? Qt.rgba(1, 1, 1, a) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, a)
    }
    // Zirah's own apps wear their drawings
    readonly property var drawn: ["org.zirah.Files", "org.zirah.Notes", "org.zirah.Terminal", "org.zirah.ControlPanel",
                                  "org.zirah.TaskManager", "org.zirah.Console", "org.zirah.DiskUsage", "org.zirah.Calculator",
                                  "org.zirah.Mail", "org.zirah.Passwords", "org.zirah.Reader", "org.zirah.Scan", "org.zirah.Installer",
                                  "org.zirah.NetworkMonitor", "org.zirah.Downloads", "org.zirah.Screenshot", "org.zirah.Whiteboard"]

    // Header: names and totals, click to sort (on the panel, no fill of its own)
    Item {
        id: header
        width: parent.width; height: 48
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Text {
            x: 20; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Name") + (Monitor.sortBy === "name" ? "  ▾" : "")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: view.asked("sort:name") }
        }
        Row {
            anchors.right: parent.right; height: parent.height
            Repeater {
                model: view.shownColumns
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: modelData.width; height: header.height - 1
                    color: view.heat(modelData.pct)
                    Column {
                        // (the last one clear of the list's scroll bar, as its rows are)
                        anchors.right: parent.right; anchors.rightMargin: index === view.numbersShown - 1 ? 18 : 12
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            anchors.right: parent.right
                            text: modelData.total
                            color: view.c.text
                            font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.right: parent.right
                            text: modelData.label + (Monitor.sortBy === modelData.id ? " ▾" : "")
                            color: view.c.muted
                            font.family: view.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    MouseArea { anchors.fill: parent; enabled: modelData.id !== "energy"; onClicked: view.asked("sort:" + modelData.id) }
                    Accessible.role: Accessible.ColumnHeader
                    Accessible.name: modelData.label + " " + modelData.total
                }
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        model: Monitor.processes
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        focus: true
        delegate: Item {
            id: row
            required property int index
            required property string key
            required property string kind
            required property string name
            required property string category
            required property string appId
            required property real cpu
            required property string memText
            required property real mem
            required property string diskText
            required property int count
            required property string note
            required property string energy
            required property string label
            required property string picture   // a Windows app's own icon (its app.json), or ""
            readonly property bool on: key === view.selected
            readonly property var icon: Icons.forRow(appId, category)
            width: list.width
            height: kind === "header" ? 32 : 34

            // Section header
            Text {
                visible: row.kind === "header"
                x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                text: row.label
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }

            Rectangle {
                visible: row.kind === "row"
                anchors.fill: parent
                color: row.on ? view.c.selBg : (mouse.containsMouse ? view.c.hover : "transparent")
                Row {
                    x: 20; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20 - view.numbersWidth
                    spacing: 10
                    Item {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 22; height: 22
                        IconTile { visible: !(drawing.item && drawing.item.illustrated) && ownPicture.status !== Image.Ready; size: 22; path: row.icon.d; fg: row.icon.fg; bg: row.icon.bg }
                        Image {
                            id: ownPicture
                            anchors.fill: parent
                            visible: status === Image.Ready
                            source: row.picture !== "" ? "file://" + row.picture : ""
                            sourceSize: Qt.size(44, 44)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            smooth: true
                        }
                        Loader {
                            id: drawing
                            active: view.drawn.indexOf(row.appId) >= 0
                            sourceComponent: AppIcon { appId: row.appId; size: 22; visible: illustrated }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, Math.min(implicitWidth, parent.width - 40 - (noteChip.visible ? noteChip.width + 10 : 0)))
                        elide: Text.ElideRight
                        text: row.name + (row.count > 1 ? "  (" + row.count + ")" : "")
                        color: row.on ? view.c.selText : view.c.text
                        font.family: view.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Chip {
                        id: noteChip
                        visible: row.note !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.note; kind: "warn"; dot: false
                        // (Mono Inverted: a black pill with a white edge, so the white words show)
                        color: view.c.mono ? view.c.bg : Qt.rgba(view.c.warn.r, view.c.warn.g, view.c.warn.b, 0.16)
                        border.color: view.c.text
                    }
                }
                Row {
                    anchors.right: parent.right; height: parent.height
                    Repeater {
                        model: [
                            { w: 96, text: row.cpu.toFixed(1) + "%", pct: row.cpu },
                            { w: 110, text: row.memText, pct: row.mem / 50e6 },
                            { w: 96, text: row.diskText, pct: 0 },
                            { w: 100, text: row.energy, pct: 0 }
                        ].slice(0, view.numbersShown)
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: modelData.w; height: row.height
                            color: row.on ? "transparent" : view.heat(modelData.pct)
                            Text {
                                // (the last one clear of the scroll bar: "Very low" ran under
                                // it in Gray Classic, 25 Dec 2026)
                                anchors.right: parent.right; anchors.rightMargin: index === view.numbersShown - 1 ? 18 : 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.text
                                color: row.on ? view.c.selText : view.c.text
                                font.family: view.t.font; font.pixelSize: Theme.fs(13)
                            }
                        }
                    }
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (e) => { view.selected = row.key; list.currentIndex = row.index; list.forceActiveFocus() }
                }
                Accessible.role: Accessible.Row
                Accessible.name: row.name
                Accessible.selected: row.on
            }
        }
        onCurrentIndexChanged: {
            const r = Monitor.processes.get(currentIndex)
            if (r && r.kind === "row") view.selected = r.key
        }
        Keys.onDeletePressed: view.endRequested()
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }
}
