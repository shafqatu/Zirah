import QtQuick
import Zirah.Ui

// A card on a Doctor page. `tone` (warn, bad, info, ok) or `area` washes it in
// that colour, as the boards' findings are; plain otherwise. Children stack
// inside with the card's padding.
Rectangle {
    id: card
    property string tone: ""
    property string area: ""
    property real padding: 16
    property alias spacing: inner.spacing
    default property alias content: inner.data
    readonly property var toned: tone !== "" ? DoctorLook.tone(tone) : null
    readonly property var hued: area !== "" ? DoctorLook.hue(area) : null
    width: parent ? parent.width : 0
    height: inner.height + 2 * padding
    radius: DoctorLook.cardR
    color: DoctorLook.mono ? DoctorLook.paper : toned ? DoctorLook.mix(DoctorLook.card, toned.fill, DoctorLook.dk ? 0.10 : 0.06)
                                              : hued ? hued.wash : DoctorLook.card
    border.width: 1
    border.color: DoctorLook.mono ? DoctorLook.ink : toned ? toned.line : hued ? hued.line : DoctorLook.cardBorder
    Column {
        id: inner
        x: card.padding; y: card.padding
        width: card.width - 2 * card.padding
        spacing: 10
    }
}
