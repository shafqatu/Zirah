import QtQuick
import Zirah.Ui
import "AiPaint.js" as AiPaint

// Memory, drawn: what Zirah and the apps use now, what the model would take
// while it's awake, and what's left (Control Panel › AI Assistant).
Column {
    id: bar
    property real totalGB: 0
    property real usedGB: 0
    property real modelGB: 0
    property string modelLabel: ""
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property real freeGB: Math.max(0, totalGB - usedGB - modelGB)
    readonly property var segs: [
        { label: qsTr("Zirah and your apps"), gb: usedGB, fill: ai.system, hatch: c.mono },
        { label: modelLabel, gb: modelGB, fill: ai.mid, hatch: false },
        { label: qsTr("Left free"), gb: freeGB, fill: ai.track, hatch: false }]
    spacing: 6
    Accessible.role: Accessible.Graphic
    Accessible.name: segs.map((s) => s.label + " " + AiPaint.gb(s.gb)).join(", ") + ", " + qsTr("of %1 memory").arg(AiPaint.gb(totalGB))

    Row {
        width: parent.width; height: 14
        spacing: 2
        Repeater {
            model: bar.segs
            delegate: Rectangle {
                id: seg
                required property var modelData
                required property int index
                readonly property real share: bar.totalGB > 0 ? modelData.gb / Math.max(bar.totalGB, bar.usedGB + bar.modelGB) : (index === 2 ? 1 : 0)
                width: Math.max(0, share * (bar.width - 4))
                height: 14
                radius: bar.c.square ? 0 : 3
                color: modelData.fill
                border.width: bar.c.mono ? 1 : 0; border.color: bar.c.text
                clip: true
                // Mono's hatching for the apps' share
                Repeater {
                    model: seg.modelData.hatch ? Math.ceil(seg.width / 4) + 4 : 0
                    delegate: Rectangle { required property int index; x: index * 4 - 14; y: -2; width: 1.4; height: 22; rotation: 45; color: bar.c.bg }
                }
            }
        }
    }
    Item {
        width: parent.width; height: legend.implicitHeight
        Row {
            id: legend
            spacing: 16
            Repeater {
                model: bar.segs
                delegate: Row {
                    required property var modelData
                    spacing: 5
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: bar.c.square ? 0 : 2; color: modelData.fill; border.width: bar.c.mono ? 1 : 0; border.color: bar.c.text }
                    Text { text: modelData.label; color: bar.c.muted; font.family: bar.t.font; font.pixelSize: Theme.fs(11) }
                    Text { text: AiPaint.gb(modelData.gb); color: bar.c.text; font.family: bar.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
            }
        }
        Text {
            anchors.right: parent.right
            visible: legend.width + implicitWidth + 16 < parent.width
            text: qsTr("of %1 memory").arg(AiPaint.gb(bar.totalGB))
            color: bar.c.muted; font.family: bar.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
