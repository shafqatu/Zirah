import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Shell

// The shell's printing card (PrintJobs, printjobs.h; canvas board PrintEmail,
// step Printing): the pages on their way to the printer, with Stop and Show
// queue. Drawn with the security questions and Nearby Share's cards, top
// right; it never takes the keyboard.
Rectangle {
    id: card
    property var job: ({})
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool ended: job.state === "done" || job.state === "failed" || job.state === "cancelled"
    function rgba(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    // The printer's hue from the board (the Printers & Scanners icon's teal)
    readonly property color hue: "#0E7490"
    readonly property color ink: mono ? t.text : t.dark ? "#67E8F9" : hue

    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    height: body.implicitHeight + 28
    Accessible.role: Accessible.StatusBar
    Accessible.name: job.heading + ". " + job.line

    Column {
        id: body
        x: 16; y: 14
        width: parent.width - 32
        spacing: 10

        Row {
            width: parent.width
            spacing: 12
            // A printer with a sheet coming out
            Rectangle {
                width: 72; height: 70
                radius: card.square ? 0 : 8
                color: card.mono ? (card.t.dark ? "#000000" : "#FFFFFF") : card.rgba(card.hue, card.t.dark ? 0.22 : 0.10)
                border.width: card.mono ? 1 : 0
                border.color: card.t.text
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: card.ink; strokeWidth: 2.2; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M14 30h44v18H14z M20 30V14h32v16 M22 48v10h28V48 M24 52h18 M24 55h12" }
                    }
                    ShapePath {
                        strokeColor: card.ink; strokeWidth: 1.6; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        PathSvg { path: "M26 62h20 M26 66h14" }
                    }
                }
            }
            Column {
                width: parent.width - 84
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    width: parent.width
                    text: card.job.heading || ""
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    wrapMode: Text.Wrap
                    color: card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: card.job.line || ""
                    elide: Text.ElideRight
                    color: card.job.state === "failed" || card.job.state === "stopped" ? (card.t.danger || card.t.muted) : card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: card.job.sub || ""
                    elide: Text.ElideRight
                    color: card.t.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }

        // How far it's come (moving to and fro while the printer hasn't said)
        Rectangle {
            id: track
            width: parent.width; height: 6
            radius: card.square ? 0 : 3
            color: card.mono ? (card.t.dark ? "#000000" : "#FFFFFF") : card.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
            border.width: card.mono ? 1 : 0
            border.color: card.t.text
            clip: true
            readonly property bool unknown: (card.job.percent ?? -1) < 0 && !card.ended
            Rectangle {
                height: parent.height
                radius: parent.radius
                color: card.mono ? card.t.text : card.t.accent
                width: track.unknown ? parent.width * 0.3 : parent.width * Math.max(0, Math.min(100, card.job.percent ?? 0)) / 100
                Behavior on width { enabled: !track.unknown; NumberAnimation { duration: Theme.dur } }
                SequentialAnimation on x {
                    running: track.unknown && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 0; to: track.width * 0.7; duration: Theme.durRun; easing.type: Easing.InOutQuad }
                    NumberAnimation { from: track.width * 0.7; to: 0; duration: Theme.durRun; easing.type: Easing.InOutQuad }
                }
                x: 0
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton {
                visible: !card.ended
                enabled: !card.job.stopping
                text: card.job.stopping ? qsTr("Stopping…") : qsTr("Stop")
                fontSize: 12.5
                onClicked: PrintJobs.stop(card.job.job)
            }
            PushButton {
                text: qsTr("Show queue")
                fontSize: 12.5
                onClicked: PrintJobs.showQueue()
            }
            PushButton {
                visible: card.ended
                text: qsTr("Close")
                fontSize: 12.5
                onClicked: PrintJobs.dismiss(card.job.job)
            }
        }
    }
}
