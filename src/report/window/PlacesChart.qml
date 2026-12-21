import QtQuick
import Zirah.Ui

// The places an app went to, day by day, one box each: where it always went,
// the new ones let through, the new ones stopped.
PlainCard {
    id: card
    property var days: []
    property int updated: -99                // the day of its update, from Monday (0); the chart begins three days before
    readonly property int most: { let m = 4; for (const d of days) m = Math.max(m, d.same + d.open + d.stopped); return m }
    readonly property real dayW: (width - 36) / Math.max(1, days.length)
    readonly property real baseY: height - 32
    readonly property real step: Math.min(18, (baseY - 66) / most)
    readonly property int updatedAt: updated + 3
    function box(kind) {
        const L = WeekLook
        if (kind === "same") return { bg: L.mono ? L.paper : L.hue(L.coat).mid, edge: L.mono ? L.ink : "transparent" }
        if (kind === "open") return { bg: L.oddFill, edge: "transparent" }
        return { bg: L.badSoft, edge: L.mono ? L.ink : L.alpha(L.noInk, 0.55) }
    }
    component Unit: Rectangle {
        property string kind: "same"
        readonly property var b: card.box(kind)
        radius: WeekLook.square ? 0 : 3
        color: b.bg
        border.width: b.edge === "transparent" ? 0 : 1; border.color: b.edge
        PathIcon { anchors.centerIn: parent; visible: parent.kind === "stopped" && parent.height > 8; size: Math.min(12, parent.height - 2); lineWidth: 2.6; path: WeekLook.icons.cross; color: WeekLook.noInk }
    }
    Text { id: head; x: 18; y: 12; text: qsTr("Places each day"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    Row {
        anchors { right: parent.right; rightMargin: 18 } y: 14
        spacing: 14
        Repeater {
            model: [{ k: "same", t: qsTr("Where it always went") }, { k: "open", t: qsTr("New, let through", "places") }, { k: "stopped", t: qsTr("New, stopped", "places") }]
            delegate: Row {
                required property var modelData
                spacing: 6
                Unit { anchors.verticalCenter: parent.verticalCenter; width: 13; height: 13; kind: modelData.k }
                Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.t; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    Repeater {
        model: card.days
        delegate: Item {
            id: day
            required property var modelData
            required property int index
            x: 18 + card.dayW * index; width: card.dayW; height: card.height
            // From the ground up: where it always went, the new ones, the stopped ones
            Repeater {
                model: day.modelData.same + day.modelData.open + day.modelData.stopped
                delegate: Unit {
                    required property int index
                    width: Math.min(34, card.dayW - 12); height: Math.max(3, card.step - 3)
                    x: (card.dayW - width) / 2; y: card.baseY - (index + 1) * card.step
                    kind: index < day.modelData.same ? "same" : index < day.modelData.same + day.modelData.open ? "open" : "stopped"
                }
            }
            Text { y: card.baseY + 5; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: day.modelData.day; color: day.modelData.before ? Theme.c.muted : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Accessible.role: Accessible.StaticText
            Accessible.name: day.modelData.day + ": " + (day.modelData.same + day.modelData.open + day.modelData.stopped)
        }
    }
    Item {
        visible: card.updatedAt >= 0 && card.updatedAt < card.days.length
        x: 18 + card.dayW * card.updatedAt; y: 42; height: card.baseY - y
        Canvas {
            width: 2; height: parent.height
            readonly property color ink: WeekLook.heroInk
            onInkChanged: requestPaint()
            onPaint: { const g = getContext("2d"); g.reset(); g.strokeStyle = ink; g.lineWidth = 2; g.setLineDash([3, 2.5]); g.beginPath(); g.moveTo(1, 0); g.lineTo(1, height); g.stroke() }
        }
        Row {
            // Before the line when there's room there
            x: card.updatedAt >= 2 ? -width - 9 : 11; y: 0
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: WeekLook.icons.refresh; color: WeekLook.heroInk }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Updated", "an app, on this day"); color: WeekLook.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        }
    }
}
