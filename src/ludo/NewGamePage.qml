import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// New game (step 1): up to four seats (you, someone here taking turns at this
// computer, someone nearby, the computer at three levels, or empty), the
// rules, and whether people nearby may find the game.
Item {
    id: page
    property var win
    readonly property var lu: win.lu
    readonly property var seats: win.game.seats || []
    readonly property var rules: win.game.rules || ({})
    readonly property bool anyNearby: seats.some(s => s.kind === "nearby")
    // As last chosen (saved when the waiting room opens)
    property bool letNearby: Ludo.door.nearby !== false

    function seatValue(s) { return s.kind === "computer" ? "computer" + (s.level ?? 1) : s.kind }
    readonly property var seatOptions: [
        { value: "you", label: qsTr("You", "a Ludo seat played at this computer") },
        { value: "here", label: qsTr("Someone here") },
        { value: "nearby", label: qsTr("Someone nearby") },
        { value: "computer0", label: qsTr("Computer · Easy") },
        { value: "computer1", label: qsTr("Computer · Normal") },
        { value: "computer2", label: qsTr("Computer · Clever") },
        { value: "empty", label: qsTr("Empty") }]
    function rulesLine(r) {
        if (r.kind === "quick") return qsTr("two pieces each, one starts out")
        if (r.kind === "teams") return qsTr("Red with Yellow, Green with Blue")
        const parts = [r.sixToLeave !== false ? qsTr("a 6 leaves home") : qsTr("any roll leaves home"),
                       r.sixAgain === false ? qsTr("a 6 is just a 6") : r.sixesFirst === true ? qsTr("all 6s are rolled first") : qsTr("a 6 rolls again"),
                       r.safe !== false ? qsTr("stars are safe") : qsTr("no safe squares")]
        return parts.join(" · ")
    }

    Row {
        anchors.fill: parent
        spacing: 26

        Column {
            id: preview
            width: Math.min(540, page.height - 40)
            spacing: 10
            Board {
                width: preview.width; height: width
                game: page.win.game
                lu: page.lu
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                Repeater {
                    model: 4
                    Token { required property int index; colour: index; lu: page.lu; r: 8; anchors.verticalCenter: parent.verticalCenter }
                }
                Words { text: qsTr("each colour has its own shape"); size: 12; muted: true; anchors.verticalCenter: parent.verticalCenter }
            }
        }

        Item {
            width: parent.width - preview.width - 26
            height: parent.height
            // The seats and cards, scrolling above the buttons in a window too short
            // for them (a small screen at 150 %: 960 × 566 between the top bar and the bottom)
            Flickable {
                id: sideFlick
                width: parent.width
                height: parent.height - foot.height - 12
                contentWidth: width
                contentHeight: side.implicitHeight
                clip: contentHeight > height + 0.5
                interactive: contentHeight > height + 0.5
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: side
                    width: sideFlick.width
                    spacing: 10
                    Words { text: qsTr("New game"); size: 20; weight: Font.Bold }
                    Words { width: parent.width; text: qsTr("Up to four seats: people here, people on this network, or the computer."); size: 12.5; muted: true }
                    Section { width: parent.width; text: qsTr("Who plays") }
                    Repeater {
                        model: 4
                        delegate: Rectangle {
                            id: seatRow
                            required property int index
                            readonly property var s: page.seats[index] || ({})
                            width: parent.width
                            height: 54
                            radius: win.c.radius
                            color: win.c.card
                            border.color: win.c.cardBorder
                            Token { id: tk; x: 4; anchors.verticalCenter: parent.verticalCenter; colour: seatRow.index; lu: page.lu; r: 12; robot: seatRow.s.kind === "computer" }
                            Column {
                                id: seatCol
                                x: tk.x + tk.width + 2
                                width: dd.x - x - 10
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Row {
                                    spacing: 6
                                    Words {
                                        text: page.win.colourName(seatRow.index) + " · " + (seatRow.s.kind === "here" ? "" : page.win.seatTitle(seatRow.index, seatRow.s))
                                        size: 13.5; weight: Font.DemiBold; wrapMode: Text.NoWrap
                                        width: Math.min(implicitWidth, seatCol.width - (seatRow.s.kind === "here" ? 136 : 0))
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Field {
                                        visible: seatRow.s.kind === "here"
                                        width: 130; height: 24
                                        text: seatRow.s.name || ""
                                        placeholder: qsTr("their name")
                                        name: qsTr("Name of the one who plays %1").arg(page.win.colourName(seatRow.index))
                                        onEdited: Ludo.setSeat(seatRow.index, "here", 1, text)
                                    }
                                }
                                Row {
                                    spacing: 5
                                    PathIcon { size: 13; path: page.win.whereIcon(seatRow.s); color: win.c.muted; anchors.verticalCenter: parent.verticalCenter }
                                    Words {
                                        size: 12; muted: true; wrapMode: Text.NoWrap
                                        width: Math.min(implicitWidth, seatCol.width - 18)
                                        text: seatRow.s.kind === "you" ? qsTr("you, at this computer") : seatRow.s.kind === "here" ? qsTr("takes turns at this computer")
                                            : seatRow.s.kind === "computer" ? page.win.levelNote(seatRow.s.level) : seatRow.s.kind === "empty" ? qsTr("nobody plays this colour")
                                            : page.win.whereText(seatRow.s)
                                    }
                                }
                            }
                            Dropdown {
                                id: dd
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                width: 176
                                options: page.seatOptions
                                current: page.seatValue(seatRow.s)
                                menu: page.win.menu
                                fontSize: 12.5
                                onPicked: (v) => {
                                    if (String(v).startsWith("computer")) Ludo.setSeat(seatRow.index, "computer", parseInt(String(v).slice(8)))
                                    else Ludo.setSeat(seatRow.index, v, 1)
                                }
                            }
                        }
                    }
                    Words {
                        width: parent.width
                        text: qsTr("Each seat: You · Someone here (take turns at this computer) · Someone nearby · Computer: Easy, Normal or Clever · Empty")
                        size: 11.5; muted: true
                    }
                    FactCard {
                        width: parent.width
                        lu: page.lu
                        icon: I.P.flag
                        hue: "violet"
                        title: page.rules.kind === "quick" ? qsTr("Quick game") : page.rules.kind === "teams" ? qsTr("Teams 2 v 2") : qsTr("Classic rules")
                        text: page.rulesLine(page.rules)
                        LinkText { text: qsTr("Change…"); onClicked: page.win.rulesOpen = true }
                    }
                    FactCard {
                        id: nearbyCard
                        width: parent.width
                        lu: page.lu
                        icon: I.P.wifi
                        hue: "blue"
                        title: qsTr("Let people nearby join")
                        text: !Ludo.door.connected ? qsTr("This computer isn’t on a network now: play here, or connect first.")
                            : Ludo.door.trusted ? qsTr("%1 is a trusted network: others on it can find this game while it waits.").arg(Ludo.door.network)
                            : qsTr("%1 isn’t a trusted network: the waiting room can open Ludo’s door here, for this game only.").arg(Ludo.door.network)
                        Toggle { checked: page.letNearby; name: qsTr("Let people nearby join"); onToggled: (on) => page.letNearby = on }
                    }
                    Row {
                        spacing: 7
                        // (left out of a window too short for it above the buttons: at 980x700 it lay under them)
                        visible: nearbyCard.y + nearbyCard.height + side.spacing + implicitHeight <= sideFlick.height
                        PathIcon { size: 16; path: I.P.keys; color: win.c.muted; anchors.verticalCenter: parent.verticalCenter }
                        Words { text: qsTr("Keys work too: Space rolls, the arrow keys pick a piece, Enter moves it."); size: 12; muted: true; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
            ScrollBar {
                flickable: sideFlick
                anchors.right: sideFlick.right; anchors.rightMargin: -14
                anchors.top: sideFlick.top; anchors.bottom: sideFlick.bottom
            }
            Row {
                id: foot
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 10
                PushButton { text: qsTr("Cancel"); onClicked: Ludo.leave() }
                PushButton { text: qsTr("Play here only"); primary: !page.anyNearby; onClicked: Ludo.playHereOnly() }
                PushButton {
                    text: qsTr("Open the waiting room")
                    primary: page.anyNearby
                    enabled: page.anyNearby && Ludo.door.connected === true
                    onClicked: Ludo.openRoom(page.letNearby)
                }
            }
        }
    }
}
