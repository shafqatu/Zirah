import QtQuick
import Zirah.Ui
import Zirah.Clouds
import "CloudParts.js" as P

// The strip at the top of a folder in a cloud drive (the board's banner):
// the drive and its account, how full it is (what's in the drive, its bin,
// the rest of the account), and what it's doing now in a pill: up to date,
// uploading, fetching, waiting (metered, paused), offline, needs you.
Rectangle {
    id: banner
    required property var host
    property var drive: ({})
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property var q: drive.quota || ({})
    readonly property real hueMix: t.dark ? 0.16 : 0.08
    readonly property color hue: P.hue(drive.kind)
    height: 58
    radius: c.radius
    color: mono ? c.bg : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, hueMix)
    border.width: 1
    border.color: mono ? c.text : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, t.dark ? 0.35 : 0.25)

    // The pill: what's going on
    readonly property var pill: {
        const d = drive
        const n = P.queuedCount(d)
        const f = P.fetching(d)
        if (d.status === "error" || d.status === "needs") return { words: d.status === "needs" ? qsTr("Sign in again") : qsTr("Needs you"), tone: "warn", icon: P.icon.warn }
        if (d.conflicts && d.conflicts.length) return { words: d.conflicts.length === 1 ? qsTr("1 needs you") : qsTr("%1 need you").arg(d.conflicts.length), tone: "warn", icon: P.icon.warn }
        if (!Clouds.online) return { words: qsTr("Offline"), tone: "muted", icon: P.icon.offline }
        if (d.status === "offline") return { words: qsTr("Can’t reach it"), tone: "muted", icon: P.icon.offline }
        if (f) return { words: qsTr("Fetching"), tone: "info", icon: P.icon.down }
        if (n > 0 && (Clouds.paused || Clouds.metered)) return { words: qsTr("%1 waiting").arg(n), tone: "warn", icon: P.icon.pause }
        if (n > 0) return { words: qsTr("Uploading %1").arg(n), tone: "info", icon: P.icon.up }
        return { words: qsTr("Up to date"), tone: "ok", icon: P.icon.check }
    }

    IconTile {
        id: tile
        x: 12; anchors.verticalCenter: parent.verticalCenter
        size: 34
        path: P.icon.folderCloud
        fg: P.hue(banner.drive.kind)
        bg: P.pastel(banner.drive.kind)
    }
    Column {
        id: who
        anchors.left: tile.right; anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(220, Math.max(120, banner.width * 0.28))
        spacing: 2
        Row {
            spacing: 6
            Text {
                text: banner.drive.name || ""
                color: banner.c.text; font.family: banner.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                elide: Text.ElideRight
                width: Math.min(implicitWidth, who.width - (expTag.visible ? expTag.width + 6 : 0))
            }
            Rectangle {
                id: expTag
                visible: banner.drive.experimental === true
                anchors.verticalCenter: parent.verticalCenter
                width: expText.implicitWidth + 10; height: expText.implicitHeight + 3
                radius: banner.c.chipRadius
                color: banner.mono ? "transparent" : Qt.rgba(0.85, 0.47, 0.02, 0.16)
                border.width: banner.mono ? 1 : 0; border.color: banner.c.text
                Text {
                    id: expText
                    anchors.centerIn: parent
                    text: qsTr("Experimental")
                    color: banner.mono ? banner.c.text : (banner.t.dark ? "#FBBF24" : "#B45309")
                    font.family: banner.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
                }
            }
        }
        Text {
            width: who.width
            elide: Text.ElideRight
            text: P.whoLine(banner.drive)
            color: banner.c.muted; font.family: banner.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // How full, and of what
    Column {
        id: room
        visible: banner.q.total > 0
        anchors.left: who.right; anchors.leftMargin: 14
        anchors.right: pillBox.left; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Item {
            width: parent.width; height: usedText.implicitHeight
            Text {
                id: usedText
                text: qsTr("%1 used").arg(P.size(banner.q.used))
                color: banner.c.text; font.family: banner.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                anchors.right: parent.right; anchors.baseline: usedText.baseline
                text: qsTr("of %1").arg(P.size(banner.q.total))
                color: banner.c.muted; font.family: banner.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        // The drive's files, its bin, the rest of the account (mail, photos)
        Rectangle {
            id: bar
            width: parent.width; height: 6
            radius: banner.c.square ? 0 : 3
            color: banner.mono ? "transparent" : (banner.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
            border.width: banner.mono ? 1 : 0; border.color: banner.c.text
            clip: true
            readonly property real total: Math.max(1, banner.q.total || 1)
            readonly property real trashed: banner.q.trashed || 0
            readonly property real other: banner.q.other || 0
            readonly property real files: Math.max(0, (banner.q.used || 0) - trashed - other)
            Row {
                height: parent.height
                Rectangle { width: bar.width * bar.files / bar.total; height: parent.height; color: banner.mono ? banner.c.text : banner.hue }
                Rectangle { width: bar.width * bar.trashed / bar.total; height: parent.height; color: banner.mono ? banner.c.muted : banner.t.warnDot }
                Rectangle { width: bar.width * bar.other / bar.total; height: parent.height; color: banner.mono ? banner.c.muted : Qt.rgba(Qt.color(banner.hue).r, Qt.color(banner.hue).g, Qt.color(banner.hue).b, 0.45) }
            }
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: {
                const parts = [qsTr("Files %1").arg(P.size(bar.files))]
                if (bar.trashed > 0) parts.push(qsTr("its bin %1").arg(P.size(bar.trashed)))
                if (bar.other > 0) parts.push(qsTr("the rest of the account %1").arg(P.size(bar.other)))
                return parts.join(" · ")
            }
            color: banner.c.muted; font.family: banner.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }

    Rectangle {
        id: pillBox
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: pillRow.implicitWidth + 18; height: pillRow.implicitHeight + 8
        radius: banner.c.square ? 0 : height / 2
        readonly property color tone: banner.pill.tone === "ok" ? banner.c.ok : banner.pill.tone === "warn" ? banner.c.warn
                                    : banner.pill.tone === "info" ? banner.c.accent : banner.c.muted
        color: banner.mono ? (banner.pill.tone === "ok" ? banner.c.bg : banner.c.text) : Qt.rgba(Qt.color(tone).r, Qt.color(tone).g, Qt.color(tone).b, banner.t.dark ? 0.22 : 0.14)
        border.width: banner.mono ? 1 : 0; border.color: banner.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 5
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 13; lineWidth: 2.2
                path: banner.pill.icon
                color: banner.mono ? (banner.pill.tone === "ok" ? banner.c.text : banner.c.bg) : (banner.t.dark ? Qt.lighter(pillBox.tone, 1.3) : Qt.darker(pillBox.tone, 1.25))
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: banner.pill.words
                color: banner.mono ? (banner.pill.tone === "ok" ? banner.c.text : banner.c.bg) : (banner.t.dark ? Qt.lighter(pillBox.tone, 1.3) : Qt.darker(pillBox.tone, 1.25))
                font.family: banner.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: banner.host.showCloudPage("all") }
        Accessible.role: Accessible.Button
        Accessible.name: banner.pill.words
    }
}
