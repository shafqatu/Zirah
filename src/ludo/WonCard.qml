import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// The game won (step 7): who won, the order, a few numbers, the door shut,
// and the next game
Rectangle {
    id: card
    property var win
    readonly property var lu: win.lu
    readonly property var game: win.game
    readonly property var stats: game.stats || ({})
    readonly property int winner: game.winner ?? -1
    readonly property bool teams: (game.rules || {}).kind === "teams"
    readonly property int pieces: game.pieces || 4
    readonly property int minutes: stats.started ? Math.max(1, Math.round(((stats.ended || Date.now()) - stats.started) / 60000)) : 0
    implicitHeight: col.implicitHeight + 40
    height: implicitHeight
    radius: Theme.c.square ? 0 : 16
    color: lu.sheet
    border.color: lu.sheetLine
    border.width: 1
    function homeOf(c) { return ((game.place || [])[c] || []).filter(p => p >= 56).length }
    function place(i) { return [qsTr("1st"), qsTr("2nd"), qsTr("3rd"), qsTr("4th")][i] || "" }

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 12
        Row {
            width: parent.width
            spacing: 12
            IconBox { icon: I.P.trophy; hue: "amber"; lu: card.lu; boxSize: 46; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: parent.width - 58
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Words {
                    width: parent.width
                    size: 22; weight: Font.ExtraBold
                    text: card.winner < 0 ? qsTr("Game ended")
                        : card.teams ? qsTr("%1 and %2 win!").arg(card.win.seatName(card.winner)).arg(card.win.seatName((card.winner + 2) % 4))
                        : qsTr("%1 wins!").arg(card.win.seatName(card.winner))
                }
                Words {
                    width: parent.width
                    size: 12.5; muted: true
                    text: card.winner < 0 ? qsTr("The host ended it after %n minute(s).", "", card.minutes)
                        : card.pieces === 2 ? qsTr("Both %1 pieces home in %n minute(s).", "", card.minutes).arg(card.win.colourName(card.winner).toLowerCase())
                        : qsTr("All four %1 pieces home in %n minute(s).", "", card.minutes).arg(card.win.colourName(card.winner).toLowerCase())
                }
            }
        }
        Column {
            width: parent.width
            spacing: 2
            Repeater {
                model: card.game.ranking || []
                delegate: Row {
                    required property var modelData
                    required property int index
                    width: col.width
                    height: 30
                    spacing: 9
                    Words { width: 34; anchors.verticalCenter: parent.verticalCenter; text: card.place(index); size: 12.5; weight: Font.ExtraBold; color: index === 0 ? card.lu.fx.amber.ink : card.lu.fx.stone.ink; wrapMode: Text.NoWrap }
                    Token { colour: modelData; lu: card.lu; r: 10; anchors.verticalCenter: parent.verticalCenter }
                    Words { width: parent.width - 34 - 34 - howFar.width - 30; anchors.verticalCenter: parent.verticalCenter; text: card.win.seatTitle(modelData); size: 13; weight: Font.DemiBold; wrapMode: Text.NoWrap }
                    Words {
                        id: howFar
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12; muted: true; wrapMode: Text.NoWrap
                        readonly property int home: card.homeOf(modelData)
                        text: home === card.pieces ? (card.pieces === 2 ? qsTr("both home") : qsTr("all four home")) : qsTr("%n home", "", home)
                    }
                }
            }
        }
        // (three equal columns; a long name takes two lines inside its own, as German's)
        Row {
            id: statsRow
            width: parent.width
            spacing: 22
            Repeater {
                model: [{ n: card.stats.sixes || 0, t: qsTr("sixes rolled"), h: "red" }, { n: card.stats.sent || 0, t: qsTr("sent home"), h: "blue" },
                        { n: card.stats.covered || 0, t: qsTr("drop-out, covered"), h: "amber" }]
                delegate: Column {
                    required property var modelData
                    width: (statsRow.width - 2 * statsRow.spacing) / 3
                    Words { text: modelData.n; size: 20; weight: Font.ExtraBold; color: card.lu.fx[modelData.h].ink }
                    Words { width: parent.width; text: modelData.t; size: 11.5; muted: true; wrapMode: Text.Wrap }
                }
            }
        }
        Strip {
            visible: card.win.role === "host" && Ludo.door.listening !== true
            width: parent.width
            lu: card.lu
            icon: I.P.door
            text: qsTr("The door is closed: Ludo’s port is shut and nobody new can join.")
        }
        // (the two buttons at either end; under each other when their words don't fit side by
        // side, as German's "Noch einmal spielen, gleiche Plätze")
        Item {
            readonly property bool stacked: again.visible && fresh.implicitWidth + again.implicitWidth + 8 > width
            width: parent.width
            height: stacked ? fresh.height + 8 + again.height : Math.max(fresh.height, again.visible ? again.height : 0)
            PushButton { id: fresh; text: card.win.role === "guest" ? qsTr("Back to the start") : qsTr("New game"); onClicked: card.win.role === "guest" ? Ludo.leave() : Ludo.newGame() }
            PushButton { id: again; visible: card.win.role !== "guest"; text: qsTr("Play again, same seats"); primary: true; onClicked: Ludo.again()
                         anchors.right: parent.right; y: parent.stacked ? fresh.height + 8 : 0 }
        }
    }
}
