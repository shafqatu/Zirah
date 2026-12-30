import QtQuick
import Zirah.Ui
import Zirah.Lockers

// One container or box in the list: its tile and name, whether it runs,
// a live processor line, memory, where it can be reached, and buttons.
Item {
    id: row
    // The model's roles
    required property string key
    required property string name
    required property string kind
    required property string image
    required property string project
    required property bool running
    required property string since
    required property bool error
    required property real cpu
    required property string cpuText
    required property var cpuHistory
    required property string memText
    required property real memFrac
    required property var ports
    required property string reach
    required property string letter
    required property string hue
    required property string system
    required property string state
    readonly property var rowData: ({ key: key, name: name, kind: kind, image: image, project: project, running: running })

    Rectangle { anchors.fill: parent; color: mouse.containsMouse ? Theme.c.hover : "transparent" }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
    Accessible.role: Accessible.ListItem
    Accessible.name: row.running ? qsTr("%1, running").arg(row.name) : row.name
    Accessible.onPressAction: win.open(row.name)
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: win.open(row.name)
    }

    Row {
        x: 12
        height: parent.height
        spacing: 10
        Tile { anchors.verticalCenter: parent.verticalCenter; size: 30; letter: row.letter; hue: row.hue; box: row.kind === "box" }
        Column {
            width: 168
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: row.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: row.kind === "box" ? qsTr("Linux box · %1").arg(row.system || row.image)
                                         : (row.project !== "" ? qsTr("%1 · in project %2").arg(row.image.replace(/^docker\.io\/(library\/)?/, "")).arg(row.project)
                                                               : row.image.replace(/^docker\.io\/(library\/)?/, ""))
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Row {
            width: 90
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8; height: 8; radius: Look.square ? 0 : 4
                color: row.running ? Look.tone("ok").fill : (row.error ? Look.tone("warn").fill : "transparent")
                border.width: row.running || row.error ? 0 : 1.5
                border.color: Look.mono ? Look.ink : Look.tone("none").fill
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    text: row.running ? qsTr("Running") : (row.state === "created" ? qsTr("Made") : (row.state === "paused" ? qsTr("Paused") : qsTr("Stopped")))
                    color: row.running ? Look.tone("ok").ink : (row.error ? Look.tone("warn").ink : Theme.c.muted)
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Text { width: 76; elide: Text.ElideRight; text: row.since; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
        Row {
            width: 98
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Spark {
                anchors.verticalCenter: parent.verticalCenter
                width: 50; height: 20
                values: row.running ? row.cpuHistory : []
                ceiling: Math.max(2, ...(row.cpuHistory || [0]).map(v => v * 1.3))
                color: row.running ? Look.accentFill : Look.line
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: row.cpuText; color: row.running ? Theme.c.text : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Row {
            width: 92
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 6; radius: 3
                color: Look.track
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Rectangle { width: parent.width * Math.max(0, row.memFrac); height: parent.height; radius: 3; color: Look.accentFill }
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: row.memText; color: row.running ? Theme.c.text : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Item {
            width: row.width - 12 - 30 - 168 - 90 - 98 - 92 - 6 * 10 - 66 - 12
            height: parent.height
            Pill {
                id: reachPill
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width)
                visible: text !== ""
                // (cut short in a narrow window: the tip has it whole)
                HoverHandler { id: reachHover }
                HoverTip { target: reachPill; hovered: reachHover.hovered && reachPill.cut; text: reachPill.text }
                icon: row.kind === "box" ? "box" : (row.reach !== "" ? "plug" : (row.project !== "" ? "lock" : ""))
                tone: row.reach !== "" && row.running ? "info" : "none"
                text: row.reach !== "" ? row.reach : (row.kind === "box" ? qsTr("Apps on this desktop") : (row.project !== "" ? qsTr("Only inside %1").arg(row.project) : ""))
                clip: true
            }
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: row.running ? "stop" : "play"; filled: true
            label: row.running ? qsTr("Stop %1").arg(row.name) : qsTr("Start %1").arg(row.name)
            onClicked: row.running ? Lockers.stop(row.name) : Lockers.start(row.name)
        }
        IconButton {
            id: moreButton
            anchors.verticalCenter: parent.verticalCenter
            icon: "more"
            label: qsTr("More for %1").arg(row.name)
            onClicked: win.itemMenu(moreButton, row.rowData)
        }
    }
}
