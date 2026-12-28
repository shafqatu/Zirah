import QtQuick
import Zirah.Ui
import "icons.js" as I

// A player, as the playing page lists them: colour, name, where they play,
// how far their pieces are, and whether their device is there
Rectangle {
    id: pr
    property var win
    property int colour: 0
    property var seat: ({})
    property var places: []
    property int count: 4
    property bool now: false
    property string note: ""
    readonly property var lu: win.lu
    readonly property int fin: places.filter(p => p >= 56).length
    readonly property int out: places.filter(p => p >= 0 && p < 56).length
    readonly property bool away: seat.kind === "nearby" && seat.connected === false
    implicitHeight: Math.max(col.implicitHeight + 16, 46)
    implicitWidth: 380
    radius: Theme.c.radius
    color: now ? lu.fx.red.wash : Theme.c.card
    border.color: now ? lu.fx.red.line : Theme.c.cardBorder
    border.width: now ? 1.5 : 1
    Token {
        id: mini
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        colour: pr.colour
        lu: pr.lu
        r: 11
        robot: pr.seat.kind === "computer" || pr.away || pr.seat.handed === true
    }
    Column {
        id: col
        x: mini.x + mini.width + 2
        width: ends.x - x - 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        Row {
            spacing: 6
            Words { text: pr.win.seatTitle(pr.colour, pr.seat); size: 13; weight: pr.now ? Font.Bold : Font.DemiBold; wrapMode: Text.NoWrap; width: Math.min(implicitWidth, col.width - (nowTag.visible ? nowTag.width + 6 : 0)) }
            Tag { id: nowTag; visible: pr.now; text: qsTr("Now"); hue: "red"; lu: pr.lu; anchors.verticalCenter: parent.verticalCenter }
        }
        Row {
            spacing: 4
            PathIcon { size: 12; path: pr.win.whereIcon(pr.seat); color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
            Words { text: pr.win.whereText(pr.seat); size: 11.5; muted: true; wrapMode: Text.NoWrap; width: Math.min(implicitWidth, col.width - 16) }
        }
        Words { visible: pr.note !== ""; text: pr.note; size: 11.5; color: pr.lu.fx.amber.ink; width: col.width }
    }
    Column {
        id: ends
        anchors.right: sig.left
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3
        Row {
            anchors.right: parent.right
            spacing: 3
            Repeater {
                model: pr.count
                Rectangle {
                    required property int index
                    width: 9; height: 9; radius: 4.5
                    readonly property bool done: index < pr.fin
                    readonly property bool onBoard: index >= pr.fin && index < pr.fin + pr.out
                    color: done ? pr.lu[pr.colour].tok : onBoard ? pr.lu[pr.colour].soft : "transparent"
                    border.color: done || onBoard ? pr.lu[pr.colour].tokLine : Theme.c.muted
                    border.width: 1.5
                    opacity: done || onBoard ? 1 : 0.6
                }
            }
        }
        Words {
            anchors.right: parent.right
            size: 10.5
            muted: true
            wrapMode: Text.NoWrap
            text: pr.fin ? qsTr("%n home", "", pr.fin) : pr.out ? qsTr("%n out", "pieces out of the yard", pr.out) : qsTr("all in the yard")
        }
    }
    PathIcon {
        id: sig
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        size: 15
        readonly property string kind: pr.seat.kind === "computer" ? "cpu" : pr.away ? "away" : pr.seat.kind === "nearby" ? "good" : "here"
        path: kind === "cpu" ? I.P.robot : kind === "away" ? I.P.warn : kind === "good" ? I.P.wifi : I.P.display
        color: kind === "good" ? pr.lu.fx.green.ink : kind === "away" ? pr.lu.fx.amber.ink : Theme.c.muted
    }
    // The host's choices for this player ("Let the computer play for NAME"),
    // or a player's own seat back
    property bool choosable: false
    signal picked(real x, real y)
    activeFocusOnTab: choosable
    Accessible.role: choosable ? Accessible.Button : Accessible.ListItem
    Accessible.name: win.seatTitle(colour, seat)
    Keys.onReturnPressed: if (choosable) picked(width / 2, height)
    Keys.onSpacePressed: if (choosable) picked(width / 2, height)
    MouseArea {
        anchors.fill: parent
        enabled: pr.choosable
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => pr.picked(m.x, m.y)
    }
}
