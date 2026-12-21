import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// How often something was opened just this once in the last seven days, as
// bars: today's in the accent, the days without any as a thin line. On
// Security Center › Just this once with the numbers and the days; `small` is
// the same picture without them, for Security Center's own page.
Row {
    id: chart
    property bool small: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property int most: Math.max(3, ...Once.week.map((d) => d.n))
    readonly property real texts: small ? 0 : Theme.fs(11) * 1.4 + Theme.fs(11.5) * 1.4 + 10
    spacing: small ? 4 : 6
    Accessible.role: Accessible.Graphic
    Accessible.name: Once.week.map((d) => d.day + " " + d.n).join(", ")
    Repeater {
        model: Once.week
        delegate: Item {
            id: day
            required property var modelData
            readonly property bool any: modelData.n > 0
            width: (chart.width - 6 * chart.spacing) / 7; height: chart.height
            Text {
                visible: !chart.small && day.any
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: bar.top; anchors.bottomMargin: 4
                text: Say.number(day.modelData.n)
                color: chart.c.muted; font.family: chart.t.font; font.pixelSize: Theme.fs(11)
            }
            Rectangle {
                id: bar
                anchors.bottom: parent.bottom; anchors.bottomMargin: chart.small ? 0 : dayName.implicitHeight + 6
                width: parent.width
                height: day.any ? Math.max(5, day.modelData.n / chart.most * (chart.height - chart.texts)) : 3
                radius: chart.c.square ? 0 : Math.min(chart.small ? 2 : 4, height / 2)
                color: chart.c.mono ? (day.any && day.modelData.today ? chart.c.text : chart.c.bg)
                     : !day.any ? Paint.alpha(chart.c.text, 0.12)
                     : day.modelData.today ? chart.c.accent : Paint.alpha(chart.c.accent, 0.38)
                border.width: chart.c.mono ? 1 : 0; border.color: chart.c.text
                Behavior on height { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow; easing.type: Easing.OutCubic } }
            }
            Text {
                id: dayName
                visible: !chart.small
                anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                text: day.modelData.day
                color: chart.c.text
                font.family: chart.t.font; font.pixelSize: Theme.fs(11.5); font.weight: day.modelData.today ? Font.Bold : Font.Normal
            }
        }
    }
}
