import QtQuick
import Zirah.Ui
import "AiPaint.js" as AiPaint

// "Things people ask it": the boards' examples as chips, each with a speech
// bubble in the assistant's colour. On Control Panel › AI Assistant (off)
// and Welcome's step 8.
Column {
    id: asks
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    spacing: 10
    Row {
        spacing: 8
        Text { text: qsTr("Things people ask it"); color: asks.c.text; font.family: asks.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
        Text { anchors.baseline: parent.children[0].baseline; text: qsTr("in Ask Professor, from the launcher or the top bar"); color: asks.c.muted; font.family: asks.t.font; font.pixelSize: Theme.fs(11.5) }
    }
    Flow {
        width: parent.width
        spacing: 8
        Repeater {
            model: AiPaint.asks()
            delegate: Rectangle {
                required property string modelData
                width: chipRow.implicitWidth + 24; height: 30
                radius: asks.c.square ? 0 : 7
                color: asks.c.mono ? asks.c.bg : asks.ai.card
                border.width: 1
                border.color: asks.ai.line
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData
                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: AiPaint.icons.chat; color: asks.ai.ink }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData; color: asks.c.text; font.family: asks.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
    }
}
