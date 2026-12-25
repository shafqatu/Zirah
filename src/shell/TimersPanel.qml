import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The panel under the top bar's timer pill (Zirah Clocks' board "Timer in
// the bar"): the timer that ends first with +1 min, Pause and Stop, any other
// running ones, the stopwatch, the next alarm, and Open Clocks.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool shown: Shell.openPanel === "timers"
    readonly property bool mono: t.style === "mono"
    width: 320
    height: col.implicitHeight + 28
    readonly property double now: (Clocks.pill, Clocks.state, Date.now())
    readonly property var timers: (Clocks.state.timers || []).filter(x => x.state === "running" || x.state === "paused" || x.state === "ringing")
    readonly property var lead: Clocks.pill.kind === "timer" ? Clocks.pill : null
    function leftOf(x) { return x.state === "running" ? Math.max(0, x.endsAt - now) : x.state === "paused" ? x.left : 0 }
    function clock(ms) {
        const s = Math.ceil(ms / 1000), h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60)
        return h > 0 ? h + ":" + String(m).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0") : m + ":" + String(s % 60).padStart(2, "0")
    }
    component SmallBtn: Rectangle {
        id: b
        property string text: ""
        property bool primary: false
        signal clicked()
        width: bt.implicitWidth + 20; height: 28
        radius: panel.t.popRadius > 0 ? 7 : 0
        color: primary ? panel.t.accent : (bm.containsMouse ? panel.t.hover : "transparent")
        border.width: primary ? 0 : 1; border.color: panel.t.divider
        Text { id: bt; anchors.centerIn: parent; text: b.text; color: b.primary ? panel.t.onAccent : panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: b.text
    }

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 10

        // The timer that ends first
        Row {
            visible: !!panel.lead
            spacing: 12
            Item {
                id: leadRing
                width: 64; height: 64
                readonly property double leftMs: panel.lead ? (panel.lead.ringing ? 0 : panel.lead.paused ? panel.lead.left : Math.max(0, panel.lead.endsAt - panel.now)) : 0
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: Qt.alpha(panel.t.text, 0.12); strokeWidth: 5; fillColor: "transparent"
                        PathAngleArc { centerX: 32; centerY: 32; radiusX: 28; radiusY: 28; startAngle: 0; sweepAngle: 360 }
                    }
                    ShapePath {
                        strokeColor: panel.lead && panel.lead.ringing ? "#D97706" : (panel.mono ? panel.t.text : "#0F766E")
                        strokeWidth: 5; fillColor: "transparent"
                        capStyle: panel.t.popRadius > 0 ? ShapePath.RoundCap : ShapePath.FlatCap
                        PathAngleArc { centerX: 32; centerY: 32; radiusX: 28; radiusY: 28; startAngle: -90; sweepAngle: panel.lead && panel.lead.seconds ? 360 * leadRing.leftMs / (panel.lead.seconds * 1000) : 0 }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    text: panel.clock(leadRing.leftMs)
                    color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; font.features: { "tnum": 1 }
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: col.width - 76
                spacing: 1
                Text {
                    text: !panel.lead ? "" : panel.lead.ringing ? qsTr("Timer · time’s up") : panel.lead.paused ? qsTr("Timer · paused") : qsTr("Timer · ends %1").arg(Say.clock(new Date(panel.lead.endsAt)))
                    color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                }
                Text { width: parent.width; elide: Text.ElideRight; text: panel.lead ? panel.lead.name : ""; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
                Text { text: qsTr("rings over Do Not Disturb"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
        Row {
            visible: !!panel.lead
            spacing: 6
            SmallBtn { text: qsTr("+1 min"); onClicked: Clocks.timer(panel.lead.id, "add", 60) }
            SmallBtn {
                text: panel.lead && panel.lead.paused ? qsTr("Go on") : qsTr("Pause")
                visible: panel.lead && !panel.lead.ringing
                onClicked: Clocks.timer(panel.lead.id, panel.lead.paused ? "start" : "pause")
            }
            SmallBtn { primary: true; text: qsTr("Stop"); onClicked: Clocks.timer(panel.lead.id, "stop") }
        }
        // Others running
        Repeater {
            model: panel.timers.filter(x => !panel.lead || x.id !== panel.lead.id)
            delegate: Row {
                required property var modelData
                width: col.width
                Text { width: parent.width - 60; elide: Text.ElideRight; text: modelData.name; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
                Text { width: 60; horizontalAlignment: Text.AlignRight; text: modelData.state === "ringing" ? "0:00" : panel.clock(panel.leftOf(modelData)); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.features: { "tnum": 1 } }
            }
        }
        Rectangle { visible: !!panel.lead; width: parent.width; height: 1; color: panel.t.divider }
        Row {
            width: parent.width
            readonly property var sw: Clocks.state.stopwatch || {}
            visible: sw.state === "running" || sw.state === "paused"
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; color: panel.t.muted; path: "M12 6.5a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M12 13.5l3-3 M10 2.5h4 M12 2.5v4" }
            Text { leftPadding: 8; width: parent.width - 120; text: qsTr("Stopwatch"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
            Text {
                width: 106; horizontalAlignment: Text.AlignRight
                text: {
                    const ms = (parent.sw.base || 0) + (parent.sw.state === "running" ? Math.max(0, panel.now - parent.sw.runFrom) : 0)
                    const s = Math.floor(ms / 1000)
                    return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") + "." + Math.floor(ms / 100) % 10
                }
                color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
            }
        }
        Row {
            width: parent.width
            visible: !!Clocks.state.next && !!Clocks.state.next.at
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; color: panel.t.muted; path: "M12 5.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0-15z M12 9.5v3.5l2.5 1.5 M4.5 4.5L2.5 6.5 M19.5 4.5l2 2" }
            Text { leftPadding: 8; width: parent.width - 120; text: qsTr("Next alarm"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
            Text {
                width: 106; horizontalAlignment: Text.AlignRight
                text: Clocks.state.next && Clocks.state.next.at ? Say.date(new Date(Clocks.state.next.at), "ddd") + " " + Say.clock(new Date(Clocks.state.next.at)) : ""
                color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
        }
        Text {
            text: qsTr("Open Clocks")
            color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.closePanels(); Clocks.openClocks("timers") } }
            Accessible.role: Accessible.Link
            Accessible.name: text
        }
    }
}
