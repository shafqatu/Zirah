import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// The start (step 3 on the Ludo board): play here, or join a game nearby.
// Other Zirah computers' waiting rooms show up by themselves on a network
// this one trusts; otherwise the host's address works anywhere on the Wi-Fi.
Item {
    id: page
    property var win
    readonly property var lu: win.lu
    readonly property var join: Ludo.join
    readonly property string status: join.status || ""
    readonly property bool joining: status !== "" && !(status === "closed" && join.why === "left")
    readonly property var room: join.room || ({})
    property int seat: -1
    property string typedWhy: ""
    onStatusChanged: if (status === "room") seat = -1

    Column {
        anchors.fill: parent
        spacing: 12

        // Ludo, and a game of your own
        Row {
            width: parent.width
            spacing: 12
            AppIcon { appId: "org.zirah.Ludo"; size: 40; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 40 - newButton.width - 24
                Words { text: qsTr("Ludo"); size: 18; weight: Font.Bold }
                Words { text: qsTr("Play here, or join a game nearby"); size: 12.5; muted: true }
            }
            PushButton { id: newButton; text: qsTr("New game"); primary: !page.joining; anchors.verticalCenter: parent.verticalCenter; onClicked: Ludo.newGame() }
        }

        Section {
            width: parent.width
            text: Ludo.door.network ? qsTr("Games nearby · on %1").arg(Ludo.door.network) : qsTr("Games nearby")
            note: qsTr("found by themselves")
        }
        Repeater {
            model: Ludo.games
            delegate: Rectangle {
                id: gameRow
                required property var modelData
                readonly property bool open: modelData.open > 0 && !modelData.started
                width: page.width
                height: 56
                radius: win.c.radius
                color: open ? page.lu.fx.red.wash : win.c.card
                border.color: open ? page.lu.fx.red.line : win.c.cardBorder
                border.width: open ? 1.5 : 1
                IconBox { id: gi; x: 12; anchors.verticalCenter: parent.verticalCenter; icon: I.P.dice; hue: gameRow.open ? "red" : "stone"; lu: page.lu; boxSize: 34 }
                Column {
                    x: gi.x + gi.width + 11
                    width: gameTag.x - x - 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Words { text: qsTr("%1’s game").arg(gameRow.modelData.name); size: 13.5; weight: Font.DemiBold; wrapMode: Text.NoWrap; width: parent.width }
                    Words { text: (gameRow.modelData.device ? gameRow.modelData.device + " · " : "") + page.win.kindName(gameRow.modelData.kind); size: 11.5; muted: true; wrapMode: Text.NoWrap; width: parent.width }
                }
                Tag {
                    id: gameTag
                    anchors.right: joinButton.visible ? joinButton.left : parent.right
                    anchors.rightMargin: 11
                    anchors.verticalCenter: parent.verticalCenter
                    lu: page.lu
                    hue: gameRow.open ? "green" : "stone"
                    text: gameRow.modelData.started ? qsTr("Started", "a Ludo game already being played") : gameRow.open ? qsTr("%n seat(s) open", "", gameRow.modelData.open) : qsTr("Full", "a Ludo game with no seat left")
                }
                PushButton {
                    id: joinButton
                    visible: gameRow.open
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Join")
                    primary: true
                    enabled: !page.joining || page.status === "failed" || page.status === "no" || page.status === "closed"
                    onClicked: { page.typedWhy = ""; Ludo.joinGame(gameRow.modelData.id) }
                }
            }
        }
        Words {
            visible: Ludo.games.length === 0
            width: parent.width
            text: Ludo.door.open ? qsTr("No games nearby yet. A game shows here by itself while its host’s waiting room is open.")
                                 : qsTr("Games nearby show here on a network this computer trusts. Here, type the host’s address instead.")
            size: 12.5
            muted: true
        }
        Row {
            width: parent.width
            spacing: 8
            Field {
                id: typed
                width: parent.width - typedJoin.width - 8
                placeholder: qsTr("Address or code word")
                name: qsTr("Address or code word")
                onAccepted: typedJoin.clicked()
            }
            PushButton {
                id: typedJoin
                text: qsTr("Join")
                enabled: typed.text.trim() !== ""
                onClicked: page.typedWhy = Ludo.joinTyped(typed.text)
            }
        }
        Words { visible: page.typedWhy !== ""; width: parent.width; text: page.typedWhy; size: 12; color: page.lu.fx.amber.ink }

        // Joining: a name, a seat, then the host lets you in
        Rectangle {
            id: sheet
            visible: page.joining
            width: parent.width
            height: sheetColumn.implicitHeight + 32
            radius: win.c.radius + 4
            color: win.c.card
            border.color: win.c.cardBorder
            Column {
                id: sheetColumn
                x: 18; y: 16
                width: parent.width - 36
                spacing: 12
                Row {
                    width: parent.width
                    spacing: 8
                    Words {
                        width: parent.width - encryptedTag.width - 8
                        text: page.join.host ? qsTr("Joining %1’s game").arg(page.join.host) : qsTr("Joining %1").arg(page.join.address || "")
                        size: 15
                        weight: Font.Bold
                    }
                    Tag { id: encryptedTag; text: qsTr("Encrypted"); hue: "green"; icon: I.P.lock; lu: page.lu; visible: page.status !== "failed" && page.status !== "connecting" }
                }
                Row {
                    visible: page.status === "room" || page.status === "asking" || page.status === "no"
                    spacing: 22
                    Column {
                        spacing: 4
                        Words { text: qsTr("Your name", "a Ludo player's first name"); size: 12; weight: Font.DemiBold }
                        Field { id: nameField; width: 200; text: Ludo.myName; name: qsTr("Your name", "a Ludo player's first name"); enabled: page.status !== "asking" }
                    }
                    Column {
                        spacing: 4
                        Words { text: qsTr("Pick a seat"); size: 12; weight: Font.DemiBold }
                        Row {
                            spacing: 8
                            Repeater {
                                model: 4
                                SeatTile {
                                    required property int index
                                    readonly property var s: (page.room.seats || [])[index] || ({})
                                    lu: page.lu
                                    colour: index
                                    label: s.name || page.win.colourName(index)
                                    sub: s.state === "free" ? qsTr("free", "a Ludo seat nobody has yet") : s.state === "computer" ? qsTr("computer") : s.state === "asked" ? qsTr("asked for")
                                       : s.state === "empty" ? qsTr("no one") : s.state === "cpu" ? qsTr("computer") : qsTr("taken", "a Ludo seat someone already has")
                                    free: (s.state === "free" || s.state === "computer") && page.status !== "asking"
                                    picked: page.seat === index
                                    onChosen: page.seat = index
                                }
                            }
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 9
                    Item {
                        width: 18; height: 18
                        visible: page.status === "asking" || page.status === "connecting" || page.status === "lost"
                        anchors.verticalCenter: parent.verticalCenter
                        PathIcon {
                            anchors.fill: parent
                            size: 18
                            path: "M12 3a9 9 0 1 0 9 9"
                            color: win.c.accent
                            lineWidth: 2.4
                            RotationAnimation on rotation { from: 0; to: 360; duration: 1100; loops: Animation.Infinite; running: parent.visible && !Theme.reduceMotion }
                        }
                    }
                    Words {
                        width: parent.width - 220
                        anchors.verticalCenter: parent.verticalCenter
                        size: 13
                        weight: Font.DemiBold
                        text: page.status === "connecting" ? qsTr("Reaching the host’s computer…")
                            : page.status === "asking" ? qsTr("Waiting for %1 to let you in…").arg(page.join.host)
                            : page.status === "room" ? (page.seat < 0 ? qsTr("Pick a free seat, then ask.") : qsTr("Ready to ask for %1.").arg(page.win.colourName(page.seat)))
                            : page.status === "in" ? qsTr("You’re in. %1 starts the game when everyone is there.").arg(page.join.host)
                            : page.status === "lost" ? qsTr("The Wi-Fi dropped: finding %1’s game again…").arg(page.join.host)
                            : page.win.whyText(page.join.why, page.join.host)
                    }
                    Item { width: 1; height: 1 }
                    PushButton {
                        visible: page.status === "room" || page.status === "no"
                        text: qsTr("Ask to join")
                        primary: true
                        enabled: page.seat >= 0 && nameField.text.trim() !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Ludo.askSeat(nameField.text, page.seat, "")
                    }
                    PushButton {
                        text: page.status === "failed" || page.status === "no" || page.status === "closed" ? qsTr("Close") : qsTr("Cancel")
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Ludo.cancelJoin()
                    }
                }
                Words {
                    width: parent.width
                    text: qsTr("Zirah to Zirah, the link is encrypted and %1’s computer is checked the way Nearby Share checks it.").arg(page.join.host || qsTr("the host", "the computer that runs a Ludo game"))
                    size: 11.5
                    muted: true
                }
            }
        }
    }
    FactCard {
        anchors.bottom: parent.bottom
        width: parent.width
        lu: page.lu
        icon: I.P.search
        hue: "amber"
        title: qsTr("Don’t see the game?")
        text: qsTr("Both computers need the same Wi-Fi, and on the host it must be a trusted network. Or type the address or code word the host shows.")
    }
}
