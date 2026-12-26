import QtQuick
import Zirah.Ui

// The backups, a tick for each day one was made.
PlainCard {
    id: card
    property var files: ({})
    property var days: []
    readonly property real dayW: (width - 26) / 7
    implicitHeight: Math.max(178, (card.files.on ? 96 : 76) + says.implicitHeight + 12)
    Text { x: 13; y: 10; text: qsTr("Your files"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
    Repeater {
        model: card.files.on ? card.files.days || [] : []
        delegate: Column {
            id: day
            required property string modelData
            required property int index
            readonly property bool ok: modelData === "ok"
            x: 13 + card.dayW * index; y: 38; width: card.dayW
            spacing: 4
            Item {
                id: dayMark
                anchors.horizontalCenter: parent.horizontalCenter
                width: 26; height: 26
                Accessible.role: Accessible.StaticText
                Accessible.name: (card.days[day.index] || "") + ": " + dayTip.text
                HoverHandler { id: dayHover }
                HoverTip {
                    id: dayTip
                    target: dayMark; hovered: dayHover.hovered
                    text: day.ok ? qsTr("Backed up") : day.modelData === "failed" ? qsTr("Backup failed") : qsTr("No backup")
                }
                Rectangle {
                    anchors.fill: parent
                    visible: day.ok
                    radius: WeekLook.square ? 0 : 5
                    color: WeekLook.mono ? WeekLook.ink : WeekLook.okSoft
                }
                Canvas {      // a day without one: an empty square, dashed
                    anchors.fill: parent
                    visible: !day.ok
                    readonly property color edge: day.modelData === "failed" ? WeekLook.badInk : WeekLook.mono ? WeekLook.ink : Theme.c.muted
                    onEdgeChanged: requestPaint()
                    onPaint: { const g = getContext("2d"); g.reset(); g.strokeStyle = edge; g.globalAlpha = 0.7; g.lineWidth = 1; g.setLineDash([3, 2]); g.strokeRect(1, 1, width - 2, height - 2) }
                }
                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.6; path: day.ok ? WeekLook.icons.check : day.modelData === "failed" ? WeekLook.icons.cross : WeekLook.icons.dash; color: day.ok ? (WeekLook.mono ? WeekLook.paper : WeekLook.okInk) : day.modelData === "failed" ? WeekLook.badInk : Theme.c.muted }
            }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8; text: card.days[day.index] || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    LinkText { visible: !card.files.on; x: 13; y: 44; text: qsTr("Set up backups…"); onClicked: Weekly.open("page:backup") }
    Text {
        id: says
        x: 13; y: Math.max(card.files.on ? 96 : 76, card.height - implicitHeight - 12); width: card.width - 26
        text: card.files.text || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; lineHeight: 1.15
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
