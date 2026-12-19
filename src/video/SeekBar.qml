import QtQuick
import Ferrix.Ui
import Ferrix.Video

// The seek bar: how far it's got, the chapters as gaps, the A–B loop as an
// amber band with its two flags, and, under the pointer, a picture from that
// moment with the time and the chapter's name. Click or drag to go there.
Item {
    id: bar
    property real duration: 0
    property real position: 0
    property var chapters: []
    property real loopA: -1
    property real loopB: -1
    property string path: ""
    property real demoHover: -1                 // --screenshot: the pointer's place, 0..1
    signal seek(real seconds, bool exact)
    implicitHeight: 26

    readonly property real hoverFrac: demoHover >= 0 ? demoHover : (mouse.containsMouse || mouse.pressed ? Math.max(0, Math.min(1, mouse.mouseX / width)) : -1)
    readonly property bool hot: hoverFrac >= 0
    readonly property real frac: duration > 0 ? Math.max(0, Math.min(1, (dragging ? dragFrac : position) / (dragging ? 1 : duration))) : 0
    property bool dragging: false
    property real dragFrac: 0

    function chapterAt(t) {
        let name = ""
        for (let i = 0; i < chapters.length; ++i) if (chapters[i].time <= t + 0.01) name = chapters[i].title
        return name
    }

    // The track, cut at each chapter
    Item {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: bar.hot ? 6 : 4
        Behavior on height { NumberAnimation { duration: Theme.durFast } }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.square ? 0 : height / 2
            color: Tokens.track
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
        }
        Rectangle {
            width: parent.width * bar.frac; height: parent.height
            radius: Tokens.square ? 0 : height / 2
            color: Tokens.accent
        }
        // The A–B loop
        Rectangle {
            visible: bar.loopA >= 0 && bar.duration > 0
            x: parent.width * bar.loopA / Math.max(1, bar.duration)
            width: bar.loopB > bar.loopA ? Math.max(4, parent.width * (bar.loopB - bar.loopA) / Math.max(1, bar.duration)) : 3
            y: -2; height: parent.height + 4
            radius: Tokens.square ? 0 : 3
            color: Tokens.loop
        }
        Repeater {
            model: bar.duration > 0 ? bar.chapters : []
            delegate: Rectangle {
                required property var modelData
                visible: modelData.time > 0.5
                x: track.width * modelData.time / bar.duration - 1
                width: 2; height: track.height
                color: Tokens.barBg === "#FFFFFF" ? "#FFFFFF" : Qt.rgba(0, 0, 0, 0.75)
            }
        }
    }
    // A and B flags
    Repeater {
        model: [{ t: bar.loopA, n: "A" }, { t: bar.loopB, n: "B" }]
        delegate: Rectangle {
            required property var modelData
            visible: modelData.t >= 0 && bar.duration > 0
            x: Math.max(0, Math.min(bar.width - width, bar.width * modelData.t / Math.max(1, bar.duration) - width / 2))
            y: -height - 1
            width: flagText.implicitWidth + 10; height: Math.max(16, flagText.implicitHeight)
            radius: Tokens.square ? 0 : 3
            color: Tokens.loop
            Text {
                id: flagText
                anchors.centerIn: parent
                text: modelData.n + " " + VideoApp.clock(modelData.t)
                color: Tokens.loopInk
                font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
            }
        }
    }
    // The knob
    Rectangle {
        visible: bar.hot || bar.dragging
        x: bar.width * bar.frac - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: 13; height: 13; radius: Tokens.square ? 0 : 7
        color: Tokens.mono ? "#000000" : "#FFFFFF"
        border.width: Tokens.mono ? 0 : 0
    }

    // The picture under the pointer
    Rectangle {
        id: bubble
        visible: bar.hot && bar.duration > 0
        readonly property real at: bar.hoverFrac * bar.duration
        width: 172; height: thumb.visible ? 124 : 30
        x: Math.max(-6, Math.min(bar.width - width + 6, bar.width * bar.hoverFrac - width / 2))
        y: -height - 14
        radius: Tokens.square ? 0 : 10
        color: Tokens.cardBg
        border.width: 1; border.color: Tokens.cardBorder
        Image {
            id: thumb
            visible: status === Image.Ready && bar.path !== ""
            x: 6; y: 6; width: parent.width - 12; height: 90
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            // Ten-second steps, so moving along the bar reuses pictures
            source: bar.path !== "" && bar.duration > 0 ? VideoApp.thumbUrl(bar.path, Math.round(bubble.at / 10) * 10, 192) : ""
        }
        Row {
            anchors.bottom: parent.bottom; anchors.bottomMargin: 7
            x: 10; spacing: 8
            width: parent.width - 20
            Text {
                text: VideoApp.clock(bubble.at)
                color: Tokens.cardInk
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
            }
            Text {
                width: parent.width - x
                elide: Text.ElideRight
                text: bar.chapterAt(bubble.at)
                color: Tokens.cardMuted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        anchors.topMargin: -6; anchors.bottomMargin: -6
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: (e) => { bar.dragging = true; bar.dragFrac = Math.max(0, Math.min(1, e.x / width)); bar.seek(bar.dragFrac * bar.duration, false) }
        onPositionChanged: (e) => { if (pressed) { bar.dragFrac = Math.max(0, Math.min(1, e.x / width)); bar.seek(bar.dragFrac * bar.duration, false) } }
        onReleased: (e) => { bar.seek(Math.max(0, Math.min(1, e.x / width)) * bar.duration, true); bar.dragging = false }
    }
    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Position %1 of %2").arg(VideoApp.clock(position)).arg(VideoApp.clock(duration))
}
