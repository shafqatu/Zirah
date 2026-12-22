import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// One device in the room: its picture in a ring that fills as files go,
// its name, what is happening, and its platform. Files dropped on it go to
// it; a click sends what's picked, or picks files for it.
Item {
    id: bubble
    property var peer: ({})
    readonly property var job: peer.job || null
    readonly property var t: win.t
    readonly property var c: win.c
    readonly property real progress: !job ? 0 : job.state === "done" ? 1 : job.total > 0 ? job.sent / job.total : 0
    readonly property string kind: !job ? (dropArea.containsDrag || mouse.containsMouse && Nearby.pending.length > 0 ? "accent" : "none")
                                 : job.state === "done" ? "ok" : job.state === "sending" || job.state === "asking" ? "accent" : "warn"
    readonly property color hue: G.hueOf(peer.type, peer.kind)
    width: 140; height: 128

    Accessible.role: Accessible.Button
    Accessible.name: win.deviceName(peer) + ", " + status.text

    Item {
        id: ringBox
        anchors.horizontalCenter: parent.horizontalCenter
        width: 62; height: 62
        Canvas {
            id: ring
            anchors.fill: parent
            property real p: bubble.progress
            property color ink: bubble.kind === "none" ? "transparent" : win.fill(bubble.kind)
            onPChanged: requestPaint()
            onInkChanged: requestPaint()
            onPaint: {
                const g = getContext("2d")
                g.reset()
                g.lineWidth = 3
                g.strokeStyle = win.mono ? "rgba(0,0,0,0.15)" : (win.dark ? "rgba(255,255,255,0.12)" : "rgba(15,23,42,0.08)")
                g.beginPath(); g.arc(31, 31, 29, 0, Math.PI * 2); g.stroke()
                const whole = !bubble.job || bubble.job.state !== "sending"
                g.strokeStyle = ink
                g.lineCap = "round"
                g.beginPath()
                g.arc(31, 31, 29, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * (whole ? 1 : Math.max(0.02, p)))
                g.stroke()
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: 50; height: 50
            radius: win.c.square ? 0 : 25
            gradient: Gradient {
                GradientStop { position: 0; color: win.mono ? "#FFFFFF" : Qt.lighter(bubble.hue, win.dark ? 1.1 : 1.22) }
                GradientStop { position: 1; color: win.mono ? "#FFFFFF" : Qt.darker(bubble.hue, win.dark ? 1.35 : 1.15) }
            }
            border.width: win.mono ? 1.5 : 0
            border.color: c.text
            PathIcon { anchors.centerIn: parent; size: 26; lineWidth: 1.8; path: G.device(bubble.peer.type, bubble.peer.kind); color: win.mono ? c.text : "#FFFFFF" }
        }
    }
    Text {
        id: nameText
        anchors.top: ringBox.bottom; anchors.topMargin: 4
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
        text: win.deviceName(bubble.peer); color: c.text
        font.family: t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Rectangle {
        id: pill
        anchors.top: nameText.bottom; anchors.topMargin: 3
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width, status.implicitWidth + 14); height: 18
        radius: win.c.square ? 0 : 9
        color: bubble.kind === "none" ? "transparent" : win.soft(bubble.kind)
        border.width: win.mono && bubble.kind !== "none" ? 1 : 0; border.color: c.text
        Text {
            id: status
            anchors.centerIn: parent
            width: Math.min(implicitWidth, bubble.width - 14); elide: Text.ElideRight
            readonly property var j: bubble.job
            text: !j ? (dropArea.containsDrag ? qsTr("Drop to send") : bubble.peer.known ? qsTr("A device you know") : bubble.peer.proven ? qsTr("Key checked") : qsTr("Not checked yet"))
                : j.state === "asking" ? qsTr("Waiting for an answer")
                : j.state === "code" ? qsTr("Asks for its code")
                : j.state === "sending" ? qsTr("Sending · %1%").arg(Math.round(bubble.progress * 100))
                : j.state === "done" ? (j.text ? qsTr("Sent") : win.plural(j.count, qsTr("Sent %1 item"), qsTr("Sent %1 items")))
                : j.state === "declined" ? qsTr("Said no")
                : j.state === "busy" ? qsTr("Busy")
                : j.state === "stopped" ? qsTr("Stopped") : qsTr("Didn’t go")
            color: bubble.kind === "none" ? c.muted : win.tone(bubble.kind)
            font.family: t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        }
    }
    Text {
        anchors.top: pill.bottom; anchors.topMargin: 2
        anchors.horizontalCenter: parent.horizontalCenter
        text: bubble.job && bubble.job.error ? bubble.job.error : (bubble.peer.platform || "")
        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
        color: c.muted; font.family: t.font; font.pixelSize: Theme.fs(10.5)
    }

    // A click: stops what's going to it, else sends what's picked (or picks files for it)
    readonly property bool going: !!job && (job.state === "asking" || job.state === "sending")
    readonly property string command: going ? "stop:" + job.id : "sendTo:" + (peer.id || "")
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: win.run(bubble.command)
    }
    // What a click does, after a short hover (stopping a send has no button of its own)
    HoverTip {
        target: bubble
        hovered: mouse.containsMouse
        text: bubble.going ? qsTr("Stop Sending to %1").arg(win.deviceName(bubble.peer))
            : Nearby.pending.length > 0 ? qsTr("Send to %1").arg(win.deviceName(bubble.peer))
            : qsTr("Pick Files for %1").arg(win.deviceName(bubble.peer))
    }
    DropArea {
        id: dropArea
        anchors.fill: parent
        onDropped: (drop) => {
            if (!drop.hasUrls) return
            Nearby.sendFiles(bubble.peer.id, drop.urls)
            drop.accept()
        }
    }
}
