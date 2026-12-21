import QtQuick
import Zirah.Ui
import Zirah.Jobs

// Lists of jobs, as on the boards: Your jobs (three tiles, then each job, and
// Import a crontab), System jobs (what they are, the ones you made, Zirah's
// own), Didn't finish and Paused.
Item {
    id: page
    property string mode: "yours"     // yours | system | failed | paused
    readonly property var t: Theme.t
    readonly property real now: Jobs.nowMs
    readonly property var all: Jobs.list || []
    readonly property var rows: {
        let l = []
        if (mode === "yours") l = all.filter(j => j.kind === "yours" || j.kind === "hand")
        else if (mode === "system") l = all.filter(j => j.kind === "system")
        else if (mode === "failed") l = all.filter(j => (j.kind === "yours" || j.kind === "system" || j.kind === "hand") && Look.bad(j.lastResult))
        else l = all.filter(j => j.paused && j.kind !== "own")
        return l.slice().sort((a, b) => a.name.localeCompare(b.name))
    }
    readonly property var own: all.filter(j => j.kind === "own").sort((a, b) => a.name.localeCompare(b.name))
    readonly property var counts: Jobs.counts

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 22; y: 16
            width: flick.width - 44
            spacing: 11

            Item {
                width: parent.width; height: 46
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        text: ({ yours: qsTr("Your jobs"), system: qsTr("System jobs"), failed: qsTr("Didn’t finish"), paused: qsTr("Paused") })[page.mode]
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                    }
                    Text {
                        text: page.mode === "yours" ? (page.rows.length === 1 ? qsTr("1 job in your account") : qsTr("%1 jobs in your account").arg(page.rows.length)) + ((page.counts.inBoxes ?? 0) > 0 ? qsTr(", %1 of them running in Lockers").arg(page.counts.inBoxes) : "")
                            : page.mode === "system" ? qsTr("%1 made by you, %2 of Zirah’s own").arg(page.rows.length).arg(page.own.length)
                            : page.mode === "failed" ? (page.rows.length ? qsTr("Jobs whose last run didn’t finish") : qsTr("Every job’s last run finished."))
                            : (page.rows.length ? qsTr("Paused jobs keep their schedule but don’t run") : qsTr("Nothing is paused."))
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                IconBtn {
                    visible: page.mode === "yours"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    icon: "imp"; text: qsTr("Import a crontab…")
                    command: "importCrontab"
                    onClicked: win.run(command)
                }
            }

            // Your jobs: three tiles
            Row {
                visible: page.mode === "yours"
                width: parent.width
                spacing: 10
                Repeater {
                    model: [{ n: String(page.rows.length), label: (page.counts.paused ?? 0) > 0 ? qsTr("jobs · %1 paused").arg(page.counts.paused) : qsTr("jobs"), icon: "jobs", hue: "#EA580C" },
                            { n: String(page.counts.inBoxes ?? 0), label: qsTr("run in Lockers, in a box or a container"), icon: "box", hue: "#4F46E5" },
                            { n: Look.took(page.counts.weekMs ?? 0), label: qsTr("spent running this week"), icon: "timer", hue: "#0891B2" }]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property var ic: Look.jobIcon(modelData.hue)
                        width: (col.width - 20) / 3; height: 58
                        radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Rectangle {
                            x: 13; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; radius: Look.ir; color: parent.ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: Look.icons[modelData.icon]; size: 17; lineWidth: 2; color: parent.parent.ic.ink }
                        }
                        Column {
                            x: 58; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 66
                            Text { text: modelData.n; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.label; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }

            // System jobs: what they are
            Rectangle {
                id: sysHero
                visible: page.mode === "system"
                width: parent.width; height: 92
                radius: Look.heroR
                readonly property var deep: Look.deepOf("#334155")
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: sysHero.deep.a }
                    GradientStop { position: 1; color: sysHero.deep.b }
                }
                border.width: Look.mono || Look.classic ? 1 : 0
                border.color: deep.border
                Item {
                    id: lockPic
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 92; height: 64
                    readonly property color ink: parent.deep.text
                    Rectangle { x: 6; y: 10; width: 80; height: 46; color: "transparent"; border.width: 1.5; border.color: Qt.rgba(lockPic.ink.r, lockPic.ink.g, lockPic.ink.b, 0.6) }
                    Repeater { model: 3; delegate: Rectangle { required property int index; x: 6; y: 22 + index * 12; width: 80; height: 1; color: Qt.rgba(lockPic.ink.r, lockPic.ink.g, lockPic.ink.b, 0.25) } }
                    Repeater { model: 4; delegate: Rectangle { required property int index; x: 12; y: 14 + index * 12; width: 3; height: 3; radius: 1.5; color: lockPic.ink } }
                    PathIcon { x: 50; y: 26; path: Look.icons.lock; size: 32; lineWidth: 2.4; color: Look.mono ? Look.paper : "#FBBF24" }
                }
                Column {
                    x: 124; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 140
                    spacing: 4
                    Text { text: qsTr("Jobs that run for the whole computer"); color: parent.parent.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                        text: qsTr("System jobs run as the system, for everyone. Making, changing or reading the log of one asks for the administrator’s password. Zirah’s own keep the computer healthy: you can see them and run them, not change them.")
                        color: parent.parent.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Row {
                visible: page.mode === "system"
                x: 8; spacing: 8
                Text { text: qsTr("System jobs"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                Text { text: page.rows.length ? qsTr("· made by you") : qsTr("· none yet: New job › Run it as › The system"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }

            // The jobs
            Column {
                width: parent.width
                Repeater {
                    model: page.rows
                    delegate: JobRow {
                        required property var modelData
                        width: col.width
                        height: page.mode === "yours" ? 48 : 46
                        job: modelData
                        picked: win.pendingDelete === modelData.key
                        onOpen: win.openJob(modelData.key)
                    }
                }
                Text {
                    visible: page.rows.length === 0 && page.mode !== "system"
                    x: 8; topPadding: 6
                    text: page.mode === "yours" ? qsTr("No jobs yet. New job makes one.") : ""
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }

            // Your jobs: import
            Rectangle {
                visible: page.mode === "yours"
                width: parent.width; height: 40
                radius: Look.ir; color: "transparent"
                border.width: 1.5; border.color: Look.mono ? Look.ink : Look.line
                PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.imp; size: 16; lineWidth: 2; color: Theme.c.muted }
                Text { x: 38; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 200; elide: Text.ElideRight; text: qsTr("Have a crontab from another computer? Import it, and each line becomes a job here."); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Import a crontab…"); color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("importCrontab") }
                }
            }

            // Zirah's own
            Rectangle {
                visible: page.mode === "system"
                width: parent.width
                height: ownCol.height
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: ownCol
                    width: parent.width
                    Item {
                        width: parent.width; height: 34
                        Row {
                            x: 13; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                            Mark { size: 18; ink: Theme.c.text; accent: Look.accent; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: qsTr("Zirah’s own"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                            Text { text: qsTr("· %1, part of the sealed system").arg(page.own.length); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Text { x: parent.width - 392; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Every"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        Text { x: parent.width - 252; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Last run"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Repeater {
                        model: page.own
                        delegate: Item {
                            id: ownRow
                            required property var modelData
                            width: ownCol.width; height: 40
                            readonly property var ic: Look.jobIcon("#64748B")
                            Rectangle { width: parent.width; height: 1; color: Look.line }
                            Rectangle {
                                x: 13; anchors.verticalCenter: parent.verticalCenter
                                width: 24; height: 24; radius: Look.square ? 0 : 4; color: ownRow.ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; path: Look.icons[ownRow.modelData.icon] || Look.icons.clock; size: 13; lineWidth: 2.2; color: ownRow.ic.ink }
                            }
                            Column {
                                x: 47; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 47 - 402
                                Text { width: parent.width; elide: Text.ElideRight; text: ownRow.modelData.name; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: (ownRow.modelData.unitName || ownRow.modelData.unit || "") + (ownRow.modelData.user ? qsTr(" · yours") : ""); color: Theme.c.muted; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10.5) }
                            }
                            Text { x: parent.width - 392; width: 132; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: ownRow.modelData.every || ownRow.modelData.words || ""; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                            Row {
                                x: parent.width - 252; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                                PathIcon { visible: ownRow.modelData.last > 0; anchors.verticalCenter: parent.verticalCenter; path: Look.icons[Look.bad(ownRow.modelData.lastResult) ? "warn" : "check"]; size: 12; lineWidth: 2.6; color: Look.tone(Look.bad(ownRow.modelData.lastResult) ? "bad" : "ok").ink }
                                Text { text: ownRow.modelData.last > 0 ? Look.when(ownRow.modelData.last, page.now) : qsTr("Not yet"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                            }
                            Row {
                                anchors.right: parent.right; anchors.rightMargin: 13; anchors.verticalCenter: parent.verticalCenter
                                spacing: 6
                                IconBtn { height: 26; icon: ownRow.modelData.user ? "report" : "key"; text: qsTr("Log"); fontSize: 11.5; onClicked: win.openJob(ownRow.modelData.key) }
                                IconBtn { height: 26; icon: "play"; text: qsTr("Run"); fontSize: 11.5; onClicked: Jobs.runNow(ownRow.modelData.key) }
                            }
                        }
                    }
                    Item {
                        width: parent.width; height: 34
                        Rectangle { width: parent.width; height: 1; color: Look.line }
                        Row {
                            x: 13; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.key; size: 13; lineWidth: 2; color: Theme.c.muted }
                            Text { text: qsTr("Run and Log ask for the administrator’s password, except the ones marked “yours”, which run in your account."); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
