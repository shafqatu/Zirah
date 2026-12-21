import QtQuick
import Zirah.Ui

// The camera, the microphone and the screen: a dot for each day one was on,
// the longer the bigger.
PlainCard {
    id: card
    property var used: ({})
    property var days: []
    FontMetrics { id: wide; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
    readonly property real nameW: { let w = 96; for (const r of used.rows || []) w = Math.max(w, wide.advanceWidth(r.name) + 28); return Math.min(Math.round(w), width * 0.42) }
    readonly property real dayW: (width - 26 - nameW) / 7
    implicitHeight: Math.max(178, 122 + says.implicitHeight + 12)
    readonly property var looks: [{ path: WeekLook.icons.camera, hue: WeekLook.green }, { path: WeekLook.icons.mic, hue: WeekLook.pink }, { path: WeekLook.icons.screen, hue: WeekLook.blue }]
    Text { x: 13; y: 10; width: card.nameW - 4; elide: Text.ElideRight; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9; text: qsTr("Used", "a card's title: when the camera, the microphone and the screen were used"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
    Repeater {
        model: card.days
        delegate: Text { required property string modelData; required property int index; x: 13 + card.nameW + card.dayW * index; y: 12; width: card.dayW; horizontalAlignment: Text.AlignHCenter; text: modelData; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }
    Repeater {
        model: card.used.rows || []
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            x: 13; y: 36 + index * 26; width: card.width - 26; height: 24
            PathIcon { id: sign; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: card.looks[row.index].path; color: WeekLook.hue(card.looks[row.index].hue).ink }
            Text { anchors { left: sign.right; leftMargin: 6; verticalCenter: parent.verticalCenter } width: card.nameW - 22; elide: Text.ElideRight; text: row.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Repeater {
                model: row.modelData.secs
                delegate: Rectangle {
                    required property real modelData
                    required property int index
                    readonly property real z2: modelData > 0 ? Math.round(Math.min(21, 7 + Math.sqrt(modelData / 60) * 1.8)) : 4
                    width: z2; height: z2; radius: z2 / 2
                    x: card.nameW + card.dayW * (index + 0.5) - z2 / 2; y: 12 - z2 / 2
                    color: modelData <= 0 ? (WeekLook.mono ? WeekLook.paper : WeekLook.track) : WeekLook.mono ? WeekLook.ink : WeekLook.dk || WeekLook.classic ? WeekLook.hue(card.looks[row.index].hue).mid : card.looks[row.index].hue
                    border.width: modelData <= 0 && WeekLook.mono ? 1 : 0; border.color: WeekLook.ink
                }
            }
        }
    }
    Text {
        id: says
        x: 13; y: Math.max(122, card.height - implicitHeight - 12); width: card.width - 26
        text: card.used.text || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; lineHeight: 1.15
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
