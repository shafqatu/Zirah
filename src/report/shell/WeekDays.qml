import QtQuick
import Zirah.Ui

// An app's seven days as bars, the busiest one named: under the professor's
// answer about a week (ProfessorPanel.qml).
Rectangle {
    id: chart
    property var of: ({})                    // { name, days: [{ day, bytes, size }], peak }
    readonly property var days: of.days || []
    readonly property real most: { let m = 1; for (const d of days) m = Math.max(m, d.bytes); return m }
    readonly property bool mono: Theme.t.style === "mono"
    height: 136
    radius: Math.min(10, Math.max(0, Theme.t.popRadius) * 1.4)
    color: "transparent"
    border.width: 1; border.color: mono ? Theme.t.text : Theme.t.divider
    Accessible.role: Accessible.Graphic
    Accessible.name: (of.name || "") + ": " + days.map(d => d.day + " " + d.size).join(", ")
    Repeater {
        model: chart.days
        delegate: Item {
            id: day
            required property var modelData
            required property int index
            readonly property bool peak: index === chart.of.peak
            x: 8 + (chart.width - 16) / 7 * index; width: (chart.width - 16) / 7; height: chart.height
            Rectangle {
                id: bar
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(27, parent.width * 0.5); height: Math.max(3, 74 * day.modelData.bytes / chart.most)
                y: 108 - height
                topLeftRadius: Theme.t.popRadius === 0 ? 0 : 3; topRightRadius: topLeftRadius
                color: chart.mono ? (day.peak ? Theme.t.text : Theme.t.popSolid) : day.peak ? Theme.t.accent : WeekLook.hue(WeekLook.coat).mid
                opacity: chart.mono || day.peak ? 1 : 0.5
                border.width: chart.mono ? 1 : 0; border.color: Theme.t.text
            }
            Text { visible: day.peak; anchors { horizontalCenter: parent.horizontalCenter; bottom: bar.top; bottomMargin: 3 } text: day.modelData.size; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; y: 112; text: day.modelData.day; color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }
}
