import QtQuick
import Ferrix.Ui
import Ferrix.Files

// What's being copied, and what waits for it, along the foot of both folders
// (side by side). The same job as JobPanel.qml shows in a corner of one
// folder, with the first few files as they look. Like there, a quick copy
// doesn't flash it.
Panel {
    id: strip
    kind: "content"
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property var job: FileOps.job
    readonly property var next: FileOps.nextJobs
    // (the job comes anew several times a second; its pictures stay until it's another one)
    property var flying: []
    onJobChanged: {
        const now = job.flying || []
        if (now.length !== flying.length || now.some((f, i) => f.path !== flying[i].path)) flying = now
    }
    readonly property bool wanted: next.length > 0 || (job.active === true && job.seconds > 0.6)
    readonly property bool unsure: job.counting === true || job.finishing === true
    readonly property bool wide: width >= 900
    readonly property int shown: Math.min(2, next.length)
    implicitHeight: column.height + 2
    visible: wanted
    Accessible.role: Accessible.ProgressBar
    Accessible.name: job.title || ""
    Accessible.description: line.text

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: strip.mono ? strip.t.cText : strip.c.divider }

    Column {
        id: column
        x: 1; y: 1
        width: parent.width - 2

        // ---- the one now ----
        Item {
            visible: strip.job.active === true
            width: parent.width
            height: Math.max(62, words.height + 20 + (strip.wide ? 0 : 16))
            Row {
                id: pictures
                x: 14; y: Math.round((parent.height - (strip.wide ? 0 : 14) - height) / 2)
                spacing: -14
                Repeater {
                    model: strip.flying
                    delegate: ItemIcon {
                        required property var modelData
                        required property int index
                        width: 44; height: 38
                        kind: modelData.kind; path: modelData.path; thumb: modelData.thumb; modified: modelData.modified
                        rotation: strip.flying.length > 1 && !strip.square ? [-7, 4, 9][index] : 0
                    }
                }
            }
            Column {
                id: words
                x: pictures.x + pictures.width + (pictures.width > 0 ? 18 : 0)
                y: Math.round((parent.height - (strip.wide ? 0 : 14) - height) / 2)
                width: strip.wide ? Math.min(Math.max(title.implicitWidth, line.implicitWidth), strip.width * 0.5 - x) : buttons.x - x - 10
                spacing: 3
                Text {
                    id: title
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: strip.job.title || ""
                    textFormat: Text.PlainText
                    color: strip.c.text
                    font.family: strip.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    id: line
                    width: parent.width
                    elide: Text.ElideRight
                    text: strip.job.counting ? qsTr("Counting what to copy…")
                        : strip.job.finishing ? qsTr("Finishing… don’t take out the drive yet")
                        : strip.job.paused ? qsTr("Paused · %1").arg(strip.job.amount)
                        : [strip.job.items, strip.job.amount, strip.job.speed ? "\u2066" + strip.job.speed + "\u2069" : "", strip.job.left].filter(x => !!x).join(" · ")
                    color: strip.c.muted
                    font.family: strip.t.font; font.pixelSize: Theme.fs(12)
                    font.features: { "tnum": 1 }
                }
            }
            Rectangle {
                id: track
                x: strip.wide ? Math.max(words.x + words.width + 28, Math.round(strip.width * 0.42)) : 14
                y: strip.wide ? Math.round((parent.height - height) / 2) : parent.height - 16
                width: (strip.wide ? buttons.x - 24 : parent.width - 14) - x
                height: strip.wide ? 8 : 6
                radius: strip.square ? 0 : height / 2
                clip: true
                color: strip.mono ? "transparent" : (strip.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
                border.width: strip.mono ? 1 : 0
                border.color: strip.t.cText
                Rectangle {
                    visible: !strip.unsure
                    width: Math.max(track.height, track.width * (strip.job.fraction || 0)); height: parent.height
                    radius: parent.radius
                    color: strip.mono ? strip.t.cText : (strip.job.paused ? strip.c.muted : strip.t.accent)
                    Behavior on width { NumberAnimation { duration: Theme.durSlow } }
                }
                Rectangle {
                    id: stripe
                    visible: strip.unsure
                    width: track.width * 0.3; height: parent.height
                    radius: parent.radius
                    color: strip.mono ? strip.t.cText : strip.t.accent
                    NumberAnimation on x {
                        running: strip.unsure && strip.visible && !Theme.reduceMotion
                        from: -stripe.width; to: track.width
                        duration: Theme.durRun; loops: Animation.Infinite; easing.type: Easing.InOutQuad
                    }
                }
            }
            Row {
                id: buttons
                visible: !strip.job.finishing
                anchors.right: parent.right; anchors.rightMargin: 12
                y: Math.round((parent.height - (strip.wide ? 0 : 14) - height) / 2)
                spacing: 4
                ToolButton {
                    icon: strip.job.paused ? "M8 5.5v13l10-6.5z" : "M8.5 5.5v13 M15.5 5.5v13"
                    lineWidth: 2.2
                    label: strip.job.paused ? qsTr("Carry on") : qsTr("Pause")
                    onClicked: FileOps.pauseJob(!strip.job.paused)
                }
                ToolButton {
                    icon: "M6.5 6.5l11 11 M17.5 6.5l-11 11"
                    lineWidth: 2.2
                    label: qsTr("Stop")
                    onClicked: FileOps.stopJob()
                }
            }
        }

        // ---- the ones after it ----
        Repeater {
            model: strip.next.slice(0, strip.shown)
            delegate: Item {
                id: later
                required property string modelData
                required property int index
                width: column.width; height: Math.max(36, Theme.fs(12) + 20)
                Line { visible: later.index > 0 || strip.job.active === true; x: 14; width: parent.width - 28 }
                PathIcon {
                    x: 20; anchors.verticalCenter: parent.verticalCenter
                    size: 15; lineWidth: 2
                    path: "M12 4a8 8 0 1 0 0 16a8 8 0 0 0 0-16z M12 8v4.5l3 2"
                    color: strip.c.muted
                }
                Text {
                    x: 46; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 46 - 54 - (more.visible ? more.implicitWidth + 16 : 0)
                    elide: Text.ElideMiddle
                    text: later.modelData
                    textFormat: Text.PlainText
                    color: strip.c.text
                    font.family: strip.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    id: more
                    visible: later.index === strip.shown - 1 && strip.next.length > strip.shown
                    anchors.right: parent.right; anchors.rightMargin: 54; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("and %1 more").arg(strip.next.length - strip.shown)
                    color: strip.c.muted
                    font.family: strip.t.font; font.pixelSize: Theme.fs(12)
                }
                ToolButton {
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    iconSize: 14
                    icon: "M6.5 6.5l11 11 M17.5 6.5l-11 11"
                    label: qsTr("Don’t copy these")
                    onClicked: FileOps.dropNext(later.index)
                }
            }
        }
    }
}
