import QtQuick
import Zirah.Ui

// A ring of keys and how many: the small one that comes along, the big one
// that stays.
HeroCard {
    id: card
    property bool big: false
    property int count: 0
    property string text: ""
    readonly property color ink: big ? TravelLook.homeInk : TravelLook.bagInk
    readonly property color line: big ? TravelLook.home.mid : TravelLook.bag.mid
    hue: big ? TravelLook.house : TravelLook.leather
    Accessible.role: Accessible.StaticText
    Accessible.name: card.count + " " + card.text
    Row {
        anchors.verticalCenter: parent.verticalCenter
        x: 18
        spacing: 18
        Item {
            id: art
            readonly property real k: Math.min(1, (card.height - 12) / (card.big ? 176 : 124))
            width: 158 * k; height: (card.big ? 158 : 124) * k
            VirusPath {
                transform: [Translate { x: card.big ? -2 : -8; y: card.big ? -2 : -54 }, Scale { xScale: art.width / (card.big ? 176 : 164); yScale: xScale }]
                d: TravelLook.ring(card.big ? 44 : 30); stroke: card.line; line: card.big ? 6 : 5
            }
            VirusPath {
                transform: [Translate { x: card.big ? -2 : -8; y: card.big ? -2 : -54 }, Scale { xScale: art.width / (card.big ? 176 : 164); yScale: xScale }]
                d: card.big ? TravelLook.keys(Math.min(34, Math.max(card.count, 1)), 46, 34, 0, 6.283 * (1 - 1 / Math.min(34, Math.max(card.count, 1)))) : TravelLook.keys(Math.min(14, Math.max(card.count, 1)), 32, 42, 0.12, card.count < 2 ? 0.12 : 3.02)
                visible: card.count > 0
                stroke: card.line; line: card.big ? 4.5 : 3.8
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            Line { text: Say.digits(String(card.count)); size: 34; font.weight: Font.Bold; color: card.ink }
            Line { text: card.text }
        }
    }
}
