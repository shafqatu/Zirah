import QtQuick
import Zirah.Ui
import Zirah.Jobs

// A job's last runs as small bars: height by the time each took, red (or
// solid black in Mono) when it didn't finish.
Item {
    id: bars
    property var history: []
    property color hue: "#2563EB"
    property int count: 14
    property real barWidth: 4
    property real gap: 2
    property bool faded: false
    readonly property var runs: (history || []).slice(-count)
    readonly property real most: Math.max(1, ...runs.map(r => r.end - r.start))
    implicitWidth: count * barWidth + (count - 1) * gap
    implicitHeight: 18
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Last %1 runs").arg(runs.length)
    Row {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: bars.gap
        Repeater {
            model: bars.runs
            delegate: Rectangle {
                required property var modelData
                readonly property bool bad: modelData.result === "failed" || modelData.result === "limit"
                width: bars.barWidth
                height: bad ? bars.height : Math.max(3, Math.round((modelData.end - modelData.start) / bars.most * bars.height))
                anchors.bottom: parent.bottom
                radius: Look.square ? 0 : 1
                opacity: bars.faded ? 0.55 : 1
                color: bad ? Look.tone("bad").fill : (Look.mono ? Look.ink : (modelData.result === "skipped" || modelData.result === "stopped" ? Look.track : (Look.dark ? Look.mix(bars.hue, "#FFFFFF", 0.25) : Look.heroOf(bars.hue).mid)))
                border.width: Look.mono && !bad ? 0 : 0
            }
        }
    }
}
