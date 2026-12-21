import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// A small chart for disk health (Hardware › Storage): a line and the area
// under it against a fixed top, three faint grid lines, and an optional
// limit (the warning temperature, the maker's floor for spare blocks) dashed
// with its words. The title and the value now above it, the times below.
Rectangle {
    id: ch
    property string title
    property string now: ""
    property var values: []            // numbers, oldest first
    property real max: 100
    property real limit: -1            // -1: none
    property string limitLabel: ""
    property color ink: tone.acc
    property string from: ""
    property string mid: ""
    property string to: ""
    property string label: ""          // for screen readers
    property real plotHeight: 76
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    HealthTones { id: tone }

    implicitHeight: col.implicitHeight + 22
    radius: c.radius
    color: c.card
    border.width: 1; border.color: c.cardBorder
    Accessible.role: Accessible.Chart
    Accessible.name: title + ". " + label

    function yOf(v, h) { return Math.round((h - 3 - (Math.max(0, Math.min(max, v)) / max) * (h - 8)) * 10) / 10 }
    readonly property string linePath: {
        const n = values.length
        if (n < 2) return ""
        const w = plot.width, h = plot.height, st = w / (n - 1)
        return "M" + values.map((v, i) => (Math.round(i * st * 10) / 10) + " " + yOf(v, h)).join(" L")
    }
    readonly property string areaPath: linePath === "" ? "" : linePath + " L" + plot.width + " " + plot.height + " L0 " + plot.height + " Z"

    Column {
        id: col
        x: 12; y: 11
        width: parent.width - 24
        spacing: 6
        Item {
            width: parent.width
            height: titleText.implicitHeight
            Text { id: titleText; text: ch.title; color: ch.c.text; font.family: ch.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { anchors.right: parent.right; text: ch.now; color: ch.ink; font.family: ch.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
        }
        Item {
            id: plot
            width: parent.width
            height: ch.plotHeight
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: tone.grid; strokeWidth: 1; fillColor: "transparent"
                    PathSvg { path: "M0 " + Math.round(plot.height * 0.25) + "H" + plot.width + " M0 " + Math.round(plot.height * 0.5) + "H" + plot.width + " M0 " + Math.round(plot.height * 0.75) + "H" + plot.width }
                }
                ShapePath {
                    strokeColor: "transparent"
                    fillColor: ch.c.mono ? "transparent" : Paint.alpha(ch.ink, Paint.isDark(ch.c) ? 0.22 : 0.13)
                    PathSvg { path: ch.areaPath }
                }
                ShapePath {
                    strokeColor: ch.ink; strokeWidth: 2; fillColor: "transparent"
                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    PathSvg { path: ch.linePath }
                }
                ShapePath {
                    strokeColor: ch.limit >= 0 ? (ch.c.mono ? ch.c.text : tone.ink("warn")) : "transparent"
                    strokeWidth: 1.2; fillColor: "transparent"
                    strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                    PathSvg { path: ch.limit >= 0 ? "M0 " + ch.yOf(ch.limit, plot.height) + " H" + plot.width : "M0 0" }
                }
            }
            Text {
                visible: ch.limit >= 0 && ch.limitLabel !== ""
                anchors.right: parent.right
                y: Math.max(0, ch.yOf(ch.limit, plot.height) - implicitHeight - 1)
                text: ch.limitLabel
                color: ch.c.mono ? ch.c.text : tone.ink("warn"); font.family: ch.t.font; font.pixelSize: Theme.fs(10)
            }
            Text {
                visible: ch.values.length < 2
                anchors.centerIn: parent
                text: qsTr("Zirah keeps a sample a day; this fills in over time.")
                color: ch.c.muted; font.family: ch.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Item {
            width: parent.width
            height: fromText.implicitHeight
            Text { id: fromText; text: ch.from; color: ch.c.muted; font.family: ch.t.font; font.pixelSize: Theme.fs(10) }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: ch.mid; color: ch.c.muted; font.family: ch.t.font; font.pixelSize: Theme.fs(10) }
            Text { anchors.right: parent.right; text: ch.to; color: ch.c.muted; font.family: ch.t.font; font.pixelSize: Theme.fs(10) }
        }
    }
}
