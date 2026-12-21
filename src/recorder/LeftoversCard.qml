import QtQuick
import Zirah.Ui
import Zirah.Recorder

// A recording the app (or the computer) stopped in the middle of: it was
// saved as it went, so it can be finished now, or put in the Trash.
Rectangle {
    id: card
    readonly property var item: Recorder.leftovers.length > 0 ? Recorder.leftovers[0] : null
    height: col.implicitHeight + 20
    radius: Tokens.r
    color: Tokens.warnSoft
    border.width: 1; border.color: Tokens.mono ? Tokens.monoInk : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.35)
    Column {
        id: col
        x: 12; y: 10; width: parent.width - 24
        spacing: 6
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: card.item ? qsTr("“%1” wasn't finished (%2). Everything up to the stop was kept.").arg(card.item.name).arg(card.item.durationText) : ""
            color: Tokens.sideText
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            spacing: 16
            Text {
                text: qsTr("Finish it"); color: Tokens.sideAccent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (card.item) Recorder.recover(card.item.path) }
            }
            Text {
                text: qsTr("Put in the Trash"); color: Tokens.warn
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (card.item) Recorder.discardLeftover(card.item.path) }
            }
        }
    }
}
