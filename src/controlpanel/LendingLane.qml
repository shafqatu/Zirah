import QtQuick
import Zirah.Ui
import "Paint.js" as Paint
import "LendWords.js" as W

// One lending's time as a lane: brass where it was used (the head's spans,
// the internet's, or each app's), from when it was lent to when it came back.
Rectangle {
    id: lane
    property var head: ({})
    readonly property var c: Theme.c
    readonly property var brass: Paint.hue(W.brass, Theme.t, c)
    readonly property var parts: W.spans(head)
    implicitHeight: 10
    radius: c.square ? 0 : height / 2
    color: c.mono ? c.bg : Paint.alpha(c.text, Paint.isDark(c) ? 0.12 : 0.08)
    border.width: c.mono ? 1 : 0
    border.color: c.text
    Accessible.ignored: true
    Repeater {
        model: lane.parts
        delegate: Rectangle {
            required property var modelData
            x: Math.max(0, Math.min(lane.width - lane.height, Math.round(lane.width * modelData.a)))
            width: Math.min(lane.width - x, Math.max(lane.height, Math.round(lane.width * modelData.b) - x))
            height: lane.height
            radius: lane.radius
            color: lane.c.mono ? lane.c.text : lane.brass.mid
            opacity: lane.c.mono ? 1 : 0.75
        }
    }
}
