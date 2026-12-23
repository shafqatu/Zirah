import QtQuick
import Zirah.Ui
import Zirah.Shell

// "Sign-in sent to Quillmate" (0.9.7, the board "Doors for Linux boxes",
// step "It comes back"): a link of a box app's own kind went into the Linux
// box whose app asked for it. Drawn with the other cards top right
// (SecurityPrompts.qml); goes by itself after a few seconds.
Rectangle {
    id: card
    property var item: ({})
    readonly property var t: Theme.t
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    height: body.implicitHeight + 28
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text

    Row {
        id: body
        x: 14; y: 14
        width: parent.width - 28
        spacing: 12
        BoxBadge { letter: card.item.letter || "?"; hue: card.item.hue || "#64748B" }
        Column {
            width: parent.width - 46
            spacing: 3
            Text {
                textFormat: Text.PlainText
                id: title
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Sign-in sent to %1").arg(card.item.app || "")
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("In the Linux box “%1”, which asked for it. Only %2’s own links go into a box.").arg(SignIns.title(card.item.box || "")).arg(card.item.app || "")
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1
            }
        }
    }
}
