import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Copies (under Stored): every locker's copies in Zirah Backup, in one place.
// Last night's run and the last 14 nights on a deep card, where the copies
// are, then each locker: what its last copy holds, when, how it went, and
// Put back (or Bring back, for one that's no longer here). copies.h.
Item {
    id: page
    readonly property color hue: "#0F766E"
    readonly property var deep: Look.deepOf(hue)
    readonly property var run: Copies.lastRun
    readonly property var job: Copies.job
    readonly property var prog: Copies.progress
    readonly property var hereRows: Copies.lockers.filter(l => l.here)
    readonly property var goneRows: Copies.lockers.filter(l => !l.here && l.count > 0)
    Component.onCompleted: Copies.refresh()

    function kindWords(k) { return ({ box: qsTr("Linux box"), container: qsTr("Container"), project: qsTr("Project"), vm: qsTr("VM") })[k] || k }
    function kindHue(k) { return ({ box: "#8B5CF6", container: "#0EA5E9", project: "#16A34A", vm: "#0E7490" })[k] || "#64748B" }
    function kindIcon(k) { return ({ box: Look.icons.box, container: Look.icons.cube, project: Look.icons.project, vm: Look.icons.vm })[k] || Look.icons.cube }
    function partHue(key) { return ({ home: "#3B82F6", system: "#8B5CF6", data: "#F59E0B", image: "#64748B", disk: "#0E7490", files: "#16A34A" })[key] || "#94A3B8" }
    function backUpList() {
        if ((page.job.names || []).length) return page.job.names.map(n => n.replace(/^project:/, ""))
        return Copies.lockers.filter(l => l.here && l.count > 0).map(l => l.name)
    }

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: qsTr("Copies", "Lockers: the saved copies (backups) of a locker")
        sub: page.job.id ? qsTr("Lockers kept in Zirah Backup by the job “%1” in Zirah Jobs").arg(page.job.name)
                         : qsTr("Lockers kept in Zirah Backup: make a job to keep them every night")
        PushButton {
            text: qsTr("Back up now")
            enabled: !Copies.busy && page.backUpList().length > 0 && Copies.problem === ""
            readonly property string command: "backUpNow"
            onClicked: win.run(command)
        }
        PushButton { text: page.job.id ? qsTr("Open in Jobs") : qsTr("Schedule…"); primary: true; readonly property string command: "scheduleBackup"; onClicked: win.run(command) }
    }

    Flickable {
        id: flick
        anchors.top: head.bottom; anchors.topMargin: 14
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        contentHeight: col.implicitHeight + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 18; width: flick.width - 36
            spacing: 12

            // ---- Last night (or what's happening now), and the last 14 nights
            Rectangle {
                width: parent.width; height: 148
                radius: Look.heroR
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                border.width: Look.mono ? 1 : 0; border.color: page.deep.border

                Column {
                    id: summary
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 220
                    spacing: 3
                    Text {
                        text: (Copies.busy ? (page.prog.what === "restore" ? qsTr("Putting back") : qsTr("Backing up now"))
                               : page.run.startMs ? Copies.whenWords(page.run.startMs) : qsTr("No copies yet")).toUpperCase()
                        color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: Copies.busy ? (page.prog.as && page.prog.as !== page.prog.name ? qsTr("%1 as %2").arg(page.prog.name).arg(page.prog.as) : (page.prog.name || "…"))
                              : !page.run.startMs ? qsTr("Nothing kept")
                              : page.run.kept === page.run.count ? (page.run.count === 1 ? qsTr("1 locker kept") : qsTr("%1 lockers kept").arg(page.run.count))
                              : qsTr("%1 of %2 kept").arg(page.run.kept).arg(page.run.count)
                        color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: {
                            if (Copies.busy) return page.prog.stage || ""
                            if (!page.run.startMs) return page.job.id ? qsTr("The job keeps them from tonight") : qsTr("Pick lockers and a time in Schedule…")
                            let added = 0
                            for (const r of page.run.rows || []) added += r.added || 0
                            const secs = Math.max(1, Math.round((page.run.endMs - page.run.startMs) / 1000))
                            const took = secs < 60 ? qsTr("%1 s").arg(secs)
                                       : secs < 90 ? qsTr("1 minute") : qsTr("%1 minutes").arg(Math.round(secs / 60))
                            return qsTr("%1 new · took %2").arg(Machines.niceSize(added)).arg(took)
                        }
                        color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Item { width: 1; height: 4 }
                    // While a copy runs: how far into this part
                    Rectangle {
                        visible: Copies.busy
                        width: parent.width; height: 6; radius: 3
                        color: Look.mono ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(1, 1, 1, 0.22)
                        Rectangle {
                            height: parent.height; radius: 3
                            width: parent.width * (page.prog.partTotal > 0 ? Math.min(1, page.prog.partRead / page.prog.partTotal) : 0.08)
                            color: "#FFFFFF"
                        }
                    }
                    Rectangle {
                        visible: !Copies.busy && !!page.job.next
                        height: 22; width: nextText.implicitWidth + 30; radius: Look.pillR
                        color: Qt.rgba(1, 1, 1, Look.mono ? 0 : 0.16)
                        border.width: Look.mono ? 1 : 0; border.color: page.deep.text
                        Row {
                            anchors.centerIn: parent; spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.clock; size: 12; lineWidth: 2.2; color: page.deep.text }
                            Text { id: nextText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Next: %1").arg(Copies.whenWords(page.job.next || 0)); color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                }

                Item {
                    anchors.left: summary.right; anchors.leftMargin: 22
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.top: parent.top; anchors.topMargin: 14
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    readonly property real most: Math.max(1, ...Copies.nights.map(n => n.added))
                    id: chart
                    Text {
                        id: chartTitle
                        text: qsTr("New in each night’s copies, last 14 nights")
                        color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    }
                    Row {
                        anchors.top: chartTitle.bottom; anchors.topMargin: 6
                        anchors.bottom: parent.bottom
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: Copies.nights
                            delegate: Item {
                                id: night
                                required property var modelData
                                width: (chart.width - 13 * 6) / 14
                                height: parent.height
                                readonly property bool none: modelData.added < 0
                                Text {
                                    id: dayText
                                    anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                    text: night.modelData.today ? qsTr("Today") : Qt.formatDate(new Date(night.modelData.day), "ddd").slice(0, 2)
                                    color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5); font.weight: night.modelData.today ? Font.Bold : Font.Normal
                                }
                                Rectangle {
                                    anchors.bottom: dayText.top; anchors.bottomMargin: 3
                                    width: parent.width
                                    height: night.none ? 0 : Math.max(3, (parent.height - 30) * night.modelData.added / chart.most)
                                    radius: Look.square ? 0 : 3
                                    color: night.modelData.today ? "#FFFFFF" : Qt.rgba(1, 1, 1, Look.mono ? 1 : 0.62)
                                }
                                Rectangle {
                                    visible: night.none
                                    anchors.bottom: dayText.top; anchors.bottomMargin: 3
                                    width: parent.width; height: 2; radius: 1
                                    color: Qt.rgba(1, 1, 1, 0.3)
                                }
                            }
                        }
                    }
                }
            }

            // ---- Where they are
            Rectangle {
                width: parent.width; height: 40
                radius: Look.ir
                color: Copies.problem === "" ? Look.card : Look.tone("warn").soft
                border.width: 1; border.color: Copies.problem === "" ? Look.cardBorder : Look.tone("warn").ink
                Rectangle {
                    id: driveIcon
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: Look.square ? 0 : 6
                    color: Look.mono ? Look.paper : Look.heroOf(page.hue).soft
                    PathIcon { anchors.centerIn: parent; path: "M3 14h18v5H3z M5 14l2.5-8h9L19 14 M17 16.5h.01"; size: 15; lineWidth: 2; color: Look.mono ? Look.ink : Look.heroOf(page.hue).ink }
                }
                Text {
                    anchors.left: driveIcon.right; anchors.leftMargin: 10
                    anchors.right: cpLink.left; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    textFormat: Text.StyledText
                    text: Copies.problem === "away" ? qsTr("<b>%1 isn’t plugged in.</b> These are the copies it held; plug it in to put one back.").arg(Copies.where)
                        : Copies.problem === "notSetUp" ? qsTr("<b>Zirah Backup isn’t set up.</b> Copies go where your files are backed up: choose a drive first.")
                        : Copies.problem === "failed" ? qsTr("<b>The backup couldn’t be opened.</b> Control Panel › Backup says why.")
                        : qsTr("<b>In Zirah Backup, on %1</b> · encrypted · only what changed is stored each night").arg(Copies.where || qsTr("your backup drive"))
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    id: cpLink
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Control Panel › Backup")
                    color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    readonly property string command: "backupSettings"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                }
            }

            // ---- Every locker
            Rectangle {
                width: parent.width
                height: rows.implicitHeight
                radius: Look.ir + 2
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                clip: true
                Column {
                    id: rows
                    width: parent.width
                    Repeater {
                        model: page.hereRows.concat(page.goneRows.length ? [{ head: true }] : []).concat(page.goneRows)
                        delegate: Loader {
                            required property var modelData
                            required property int index
                            width: rows.width
                            sourceComponent: modelData.head ? headRow : lockerRow
                            onLoaded: { item.data_ = modelData; item.first = index === 0 }
                        }
                    }
                    Text {
                        visible: Copies.lockers.length === 0
                        width: parent.width; topPadding: 26; bottomPadding: 26
                        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                        text: Copies.loading ? qsTr("Asking the backup which copies it holds…") : qsTr("No lockers yet: copies of boxes, containers, projects and VMs show here.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: parent.bottom; width: 10 }

    Component {
        id: headRow
        Rectangle {
            property var data_: ({})
            property bool first: false
            height: 34
            color: Look.dark ? Qt.rgba(1, 1, 1, 0.04) : (Look.mono ? Look.paper : Look.rgba("#0F172A", 0.035))
            Rectangle { width: parent.width; height: 1; color: Look.line }
            Text {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.StyledText
                text: qsTr("<b>Not on this computer any more</b> · their copies stay until you let them go")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    Component {
        id: lockerRow
        Item {
            id: row
            property var data_: ({})
            property bool first: false
            readonly property bool kept: (data_.count || 0) > 0
            readonly property bool bad: kept && data_.result === "failed"
            readonly property real total: (data_.parts || []).reduce((a, p) => a + p.bytes, 0)
            height: 58
            Rectangle { visible: !row.first; width: parent.width; height: 1; color: Look.line }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: if (row.data_.here) win.openCopies(row.data_.name, row.data_.kind)
                           else win.askPutBack(row.data_.name, row.data_.copies.find(c => c.complete))
                Rectangle { anchors.fill: parent; color: parent.containsMouse ? Look.rgba(Theme.c.text, 0.04) : "transparent" }
            }
            Rectangle {
                id: tile
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; radius: Look.square ? 0 : 8
                color: Look.mono ? Look.paper : Look.heroOf(page.kindHue(row.data_.kind)).soft
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                opacity: row.data_.here ? 1 : 0.7
                PathIcon { anchors.centerIn: parent; path: page.kindIcon(row.data_.kind); size: 17; lineWidth: 2; color: Look.mono ? Look.ink : Look.heroOf(page.kindHue(row.data_.kind)).ink }
            }
            Column {
                id: nameCol
                anchors.left: tile.right; anchors.leftMargin: 11
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(170, row.width * 0.2)
                Text { width: parent.width; elide: Text.ElideRight; text: row.data_.name || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: page.kindWords(row.data_.kind); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
            }
            Column {
                anchors.left: nameCol.right; anchors.leftMargin: 14
                anchors.right: lastCol.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Rectangle {
                    width: parent.width; height: 8; radius: 4
                    color: Look.track
                    clip: true
                    Row {
                        Repeater {
                            model: row.data_.parts || []
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: row.total > 0 ? parent.parent.width * modelData.bytes / Math.max(row.total, 1) : 0
                                height: 8
                                color: Look.mono ? (index % 2 ? Look.rgba(Look.ink, 0.35) : Look.ink) : page.partHue(modelData.key)
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.kept ? qsTr("%1: %2").arg(Machines.niceSize(row.data_.lastBytes)).arg((row.data_.parts || []).map(p => p.label.toLowerCase()).join(qsTr(" and ")))
                                   : row.data_.inJob ? qsTr("In the job: kept tonight") : qsTr("Never kept")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Column {
                id: lastCol
                anchors.right: chip.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 120
                Text { width: parent.width; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; text: row.kept ? Copies.whenWords(row.data_.last) : qsTr("No copies"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                    text: row.kept ? (row.data_.count === 1 ? qsTr("1 copy") : qsTr("%1 copies").arg(row.data_.count)) : (row.data_.inJob ? qsTr("in the job") : qsTr("not in the job"))
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Pill {
                id: chip
                anchors.right: action.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                text: !row.data_.here ? qsTr("Removed") : row.bad ? qsTr("Last try failed") : row.kept ? qsTr("Kept") : qsTr("Not kept")
                icon: !row.data_.here ? "trash" : row.bad ? "warn" : row.kept ? "ok" : ""
                tone: !row.data_.here ? "none" : row.bad ? "warn" : row.kept ? "ok" : "none"
            }
            PushButton {
                id: action
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                width: 112; fontSize: 12
                text: !row.data_.here ? qsTr("Bring back…") : row.kept ? qsTr("Put back…") : row.data_.inJob ? qsTr("Back up now") : qsTr("Add to the job")
                enabled: !Copies.busy || (!row.kept && !row.data_.inJob)
                onClicked: {
                    if (row.kept) win.askPutBack(row.data_.name, row.data_.copies.find(c => c.complete))
                    else if (row.data_.inJob) Copies.backUpNow([row.data_.name])
                    else Copies.addToJob(row.data_.name)
                }
            }
        }
    }
}
