import QtQuick
import Zirah.Ui

// The trim window's timeline (board "ScreenshotRecord", step Trim): a strip
// of frames, the yellow ends that cut the start and the end (what's cut is
// darkened), and the playhead. Click or drag on the strip to seek; drag an
// end to trim. Times in seconds.
Item {
    id: line
    property real duration: 1
    property real start: 0
    property real end: duration
    property real position: 0
    property var thumbnails: []
    property real minLength: Math.min(0.5, duration)
    signal seek(real time)
    signal startMoved(real time)
    signal endMoved(real time)

    readonly property var t: Theme.t
    readonly property bool square: t.winRadius === 0
    readonly property bool mono: t.style === "mono"
    // The board's colours: amber ends, a dark veil over what's cut, a white playhead
    readonly property color trimInk: mono ? (Theme.dark ? "#FFFFFF" : "#000000") : (t.style === "gel" ? "#E0A100" : "#F59E0B")
    readonly property color veil: mono ? (Theme.dark ? Qt.rgba(0, 0, 0, 0.7) : Qt.rgba(1, 1, 1, 0.7)) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.55)
    readonly property color playhead: mono ? (Theme.dark ? "#FFFFFF" : "#000000") : "#FFFFFF"
    readonly property int handleW: 12

    implicitHeight: 54
    function xOf(time) { return duration > 0 ? time / duration * width : 0 }
    function timeAt(x) { return Math.max(0, Math.min(duration, x / Math.max(1, width) * duration)) }

    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Timeline")

    // Frames
    Row {
        id: strip
        y: 4
        width: parent.width
        height: 46
        spacing: 2
        readonly property int count: Math.max(1, line.thumbnails.length)
        Repeater {
            model: line.thumbnails.length > 0 ? line.thumbnails : [""]
            delegate: Rectangle {
                required property string modelData
                width: (strip.width - strip.spacing * (strip.count - 1)) / strip.count
                height: strip.height
                color: line.t.wall
                clip: true
                Image {
                    anchors.fill: parent
                    source: parent.modelData
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.height: 96
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
                }
            }
        }
    }

    // What's cut, darkened
    Rectangle { x: 0; width: line.xOf(line.start); height: parent.height; color: line.veil }
    Rectangle { x: line.xOf(line.end); width: parent.width - x; height: parent.height; color: line.veil }
    // The kept part's top and bottom edges
    Rectangle { x: line.xOf(line.start); width: line.xOf(line.end) - x; y: 0; height: 3; color: line.trimInk }
    Rectangle { x: line.xOf(line.start); width: line.xOf(line.end) - x; y: parent.height - 3; height: 3; color: line.trimInk }

    // Seeking anywhere on the strip
    MouseArea {
        anchors.fill: parent
        onPressed: (e) => line.seek(line.timeAt(e.x))
        onPositionChanged: (e) => { if (pressed) line.seek(line.timeAt(e.x)) }
    }

    // Playhead
    Rectangle {
        x: Math.round(line.xOf(line.position) - 1)
        y: -6
        width: 2
        height: parent.height + 12
        color: line.playhead
    }

    // The two ends: the start's handle sits just outside the kept part, as on the board
    component Handle: Rectangle {
        id: h
        property bool isStart: true
        property string label: ""
        width: line.handleW
        height: line.height
        radius: line.square ? 0 : 4
        color: line.trimInk
        Accessible.role: Accessible.Slider
        Accessible.name: label
        // Grip lines
        Column {
            anchors.centerIn: parent
            spacing: 3
            Repeater { model: 3; delegate: Rectangle { width: 4; height: 1; color: Qt.rgba(0, 0, 0, 0.35) } }
        }
        MouseArea {
            id: handleMouse
            anchors.fill: parent
            anchors.margins: -6        // easier to catch
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            property real grab: 0
            onPressed: (e) => grab = e.x - 6
            onPositionChanged: (e) => {
                if (!pressed) return
                const x = h.x + e.x - 6 - grab + (h.isStart ? line.handleW - 2 : 0)
                const time = line.timeAt(x)
                if (h.isStart) line.startMoved(Math.min(time, line.end - line.minLength))
                else line.endMoved(Math.max(time, line.start + line.minLength))
            }
        }
        // (I and O set them at the playhead)
        HoverTip { target: h; hovered: handleMouse.containsMouse && !handleMouse.pressed; text: h.label + (h.isStart ? " (I)" : " (O)") }
    }
    Handle {
        isStart: true
        label: qsTr("Start", "noun")
        x: line.xOf(line.start) - line.handleW + 2
    }
    Handle {
        isStart: false
        label: qsTr("End")
        x: line.xOf(line.end)
    }
}
