import QtQuick
import Zirah.Ui
import Zirah.Jobs

// One job in a list, as on the board: its colour and name, when it runs in
// words, where it runs, its last 14 runs, how the last one went, when it runs
// next, and Run now and Pause.
Rectangle {
    id: row
    property var job: ({})
    property bool hot: false          // a job that didn't finish, at the top of the overview
    property bool picked: false
    signal open()
    readonly property var t: Theme.t
    readonly property color hue: Look.hueFor(job)
    readonly property var ic: Look.jobIcon(hue)
    readonly property var res: Look.resultTag(job)
    readonly property var where: Look.whereTag(job)
    readonly property bool faded: job.paused === true && job.kind !== "own"
    readonly property real now: Jobs.nowMs
    height: 46
    radius: Look.rowR
    color: picked ? Theme.t.selBg : (hot ? Look.tone("bad").soft : (hover.containsMouse ? Theme.c.hover : "transparent"))
    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Look.line; visible: !row.hot }

    MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.open() }

    Row {
        id: left
        anchors.left: parent.left; anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        opacity: row.faded ? 0.62 : 1
        Rectangle {
            width: 30; height: 30
            anchors.verticalCenter: parent.verticalCenter
            radius: Look.ir
            color: row.ic.bg
            border.width: Look.mono ? 1 : 0
            border.color: row.ic.border
            PathIcon { anchors.centerIn: parent; path: Look.icons[row.job.icon || "jobs"] || Look.icons.jobs; size: 16; lineWidth: 2.1; color: row.ic.ink }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(140, Math.min(250, row.width - 560))
            spacing: 1
            Text { width: parent.width; text: row.job.name || ""; elide: Text.ElideRight; color: Theme.c.text; font.family: row.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; text: row.job.words || ""; elide: Text.ElideRight; color: Theme.c.muted; font.family: row.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Tag {
            anchors.verticalCenter: parent.verticalCenter
            kind: "plain"
            text: row.where.text
            letter: row.where.letter
            letterBg: row.where.letterBg
            icon: row.where.icon
        }
    }

    Row {
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Bars {
            anchors.verticalCenter: parent.verticalCenter
            visible: (row.job.history || []).length > 0
            history: row.job.history || []
            hue: row.hue
            faded: row.faded
        }
        Item {
            width: 112; height: 22
            anchors.verticalCenter: parent.verticalCenter
            Tag { anchors.verticalCenter: parent.verticalCenter; kind: row.res.kind; text: row.res.text; icon: row.res.icon }
        }
        Column {
            width: 82
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0
            Text {
                width: parent.width; elide: Text.ElideRight
                text: row.faded ? qsTr("Paused") : (row.job.loginJob ? qsTr("At login") : (row.job.next ? Look.when(row.job.next, row.now) : "—"))
                color: row.faded ? Theme.c.muted : Theme.c.text; font.family: row.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: row.faded ? (row.job.pausedSince ? qsTr("since %1").arg(row.job.pausedSince) : "") : (row.job.next ? Look.inText(row.job.next, row.now) : "")
                color: Theme.c.muted; font.family: row.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        IconBtn {
            anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 26
            icon: row.job.running ? "stop" : "play"
            tip: row.job.running ? qsTr("Stop") : qsTr("Run now")
            enabled: row.job.canRun !== false
            onClicked: row.job.running ? Jobs.stop(row.job.key) : Jobs.runNow(row.job.key)
        }
        IconBtn {
            anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 26
            visible: row.job.canPause === true
            primary: row.faded
            icon: row.faded ? "play" : "pause"
            tip: row.faded ? qsTr("Resume") : qsTr("Pause")
            onClicked: Jobs.pause(row.job.key, !row.faded)
        }
    }
    Accessible.role: Accessible.ListItem
    Accessible.name: (job.name || "") + ", " + (job.words || "") + ", " + res.text
}
