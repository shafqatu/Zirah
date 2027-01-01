import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// The waiting room (step 2): how to join (QR code, address, code word), the
// seats filling, who asks to come in, who can find the game, and the door.
Item {
    id: page
    property var win
    readonly property var lu: win.lu
    readonly property var door: Ludo.door
    readonly property var seats: win.game.seats || []
    readonly property var visitors: Ludo.visitors
    readonly property var asking: visitors.filter(v => v.status === "asking")
    readonly property int taken: seats.filter(s => s.kind === "you" || s.kind === "here" || (s.kind === "nearby" && s.filled)).length
    readonly property int open: seats.filter(s => s.kind === "nearby" && !s.filled).length
    readonly property string net: door.network || ""

    // Above the foot, scrolling in a window too short for it all (a small
    // screen at 150 %: 960 × 566 between the top bar and the bottom)
    Flickable {
        id: scroller
        width: parent.width
        height: page.height - foot.height - 12
        contentWidth: width
        contentHeight: top.implicitHeight
        clip: contentHeight > height + 0.5
        interactive: contentHeight > height + 0.5
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: top
            width: scroller.width
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                AppIcon { appId: "org.zirah.Ludo"; size: 40; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 40 - rulesLink.width - 24
                    anchors.verticalCenter: parent.verticalCenter
                    Words { text: qsTr("Waiting room"); size: 18; weight: Font.Bold }
                    Words { text: qsTr("Others can join until you start"); size: 12.5; muted: true }
                }
                LinkText {
                    id: rulesLink
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Rules: %1").arg(page.win.kindName((page.win.game.rules || {}).kind))
                    onClicked: page.win.rulesOpen = true
                }
            }

            Row {
                width: parent.width
                spacing: 20
                // How to join
                Rectangle {
                    id: joinCard
                    width: 430
                    height: joinColumn.implicitHeight + 40
                    radius: win.c.radius + 4
                    color: page.lu.fx.red.hero
                    border.color: page.lu.fx.red.line
                    opacity: page.door.open ? 1 : 0.55
                    Column {
                        id: joinColumn
                        x: 22; y: 20
                        width: parent.width - 44
                        spacing: 14
                        Column {
                            spacing: 2
                            Words { text: qsTr("Join %1’s game").arg(Ludo.myName); size: 20; weight: Font.Bold }
                            Words { text: qsTr("Ludo · %1 · %n seat(s) open", "", page.open).arg(page.win.kindName((page.win.game.rules || {}).kind)); size: 12.5; muted: true }
                        }
                        Row {
                            spacing: 16
                            Rectangle {
                                width: 164; height: 164
                                radius: win.c.square ? 0 : 8
                                color: "#FFFFFF"
                                border.color: win.c.cardBorder
                                QrCode {
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    text: page.door.url || ""
                                    dark: "#0F172A"
                                    light: "#FFFFFF"
                                    quiet: 1
                                }
                            }
                            Column {
                                width: joinColumn.width - 180
                                spacing: 4
                                Words { width: parent.width; text: qsTr("On any phone, tablet or computer"); size: 13; weight: Font.Bold }
                                Words { width: parent.width; text: qsTr("Point its camera at the code, or type the address below, and the game opens in its browser: iPhone, Android, Windows, Mac or Linux. Nothing to install."); size: 12; muted: true }
                                Item { width: 1; height: 6 }
                                Words { width: parent.width; text: qsTr("On another Zirah computer"); size: 13; weight: Font.Bold }
                                // (with "Let people nearby join" off it isn't in their Games nearby)
                                Words { width: parent.width; text: Ludo.door.nearby === false ? qsTr("In Ludo, type the address below.") : qsTr("Ludo › Games nearby shows it by itself."); size: 12; muted: true }
                            }
                        }
                        Column {
                            width: parent.width
                            spacing: 6
                            Words { width: parent.width; text: qsTr("Or type this into any browser on this Wi-Fi, then the code word"); size: 12.5; weight: Font.DemiBold }
                            Rectangle {
                                width: parent.width; height: 38
                                radius: win.c.fieldRadius
                                color: win.c.fieldBg
                                border.color: win.c.cardBorder
                                Text {
                                    x: 12; anchors.verticalCenter: parent.verticalCenter
                                    text: page.door.address || "—"
                                    font.family: Theme.t.monoFont || "monospace"
                                    font.pixelSize: Theme.fs(17)
                                    font.weight: Font.DemiBold
                                    color: win.c.fieldText
                                }
                            }
                        }
                        Row {
                            width: parent.width
                            Column {
                                width: parent.width - letters.width
                                anchors.verticalCenter: parent.verticalCenter
                                Words { text: qsTr("Code word"); size: 12.5; weight: Font.DemiBold }
                                Words { text: qsTr("keeps passers-by out"); size: 11.5; muted: true }
                            }
                            Row {
                                id: letters
                                spacing: 6
                                Repeater {
                                    model: String(page.door.code || "").split("")
                                    Rectangle {
                                        required property string modelData
                                        width: 34; height: 40
                                        radius: win.c.fieldRadius
                                        color: win.c.card
                                        border.color: win.c.cardBorder
                                        Text { anchors.centerIn: parent; text: parent.modelData; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.ExtraBold; color: win.c.text }
                                    }
                                }
                            }
                        }
                    }
                }
                // The seats
                Column {
                    width: parent.width - joinCard.width - 20
                    spacing: 9
                    Section { width: parent.width; text: qsTr("Seats · %1 of 4 taken").arg(page.taken) }
                    Repeater {
                        model: 4
                        delegate: Rectangle {
                            id: seatRow
                            required property int index
                            readonly property var s: page.seats[index] || ({})
                            readonly property var ask: page.asking.find(v => v.colour === index)
                            visible: s.kind !== "empty"
                            width: parent.width
                            height: visible ? (ask ? 52 : 50) : 0
                            radius: win.c.radius
                            color: ask ? page.lu.fx.amber.wash : win.c.card
                            border.color: ask ? page.lu.fx.amber.line : win.c.cardBorder
                            border.width: ask ? 1.5 : 1
                            Token { id: st; x: 4; anchors.verticalCenter: parent.verticalCenter; colour: seatRow.index; lu: page.lu; r: 11; robot: seatRow.s.kind === "computer" }
                            Column {
                                x: st.x + st.width + 2
                                width: ends.x - x - 10
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 1
                                Words {
                                    width: parent.width; wrapMode: Text.NoWrap; size: 13; weight: Font.DemiBold
                                    text: seatRow.ask ? qsTr("%1 wants %2").arg(seatRow.ask.name).arg(page.win.colourName(seatRow.index))
                                        : seatRow.s.kind === "you" ? qsTr("%1 (you)", "a Ludo player's name: the one reading it").arg(seatRow.s.name) : page.win.seatName(seatRow.index, seatRow.s)
                                }
                                Row {
                                    spacing: 5
                                    PathIcon {
                                        size: 13; color: win.c.muted; anchors.verticalCenter: parent.verticalCenter
                                        path: seatRow.ask ? (seatRow.ask.via === "phone" ? I.P.phone : I.P.laptop) : page.win.whereIcon(seatRow.s)
                                    }
                                    Words {
                                        size: 11.5; muted: true; wrapMode: Text.NoWrap
                                        text: seatRow.ask ? (seatRow.ask.via === "phone" ? (seatRow.ask.device === "browser" ? qsTr("a browser · %1") : qsTr("a phone’s browser · %1")).arg(seatRow.ask.address)
                                                                                         : qsTr("%1 · encrypted link").arg(seatRow.ask.device || qsTr("Zirah computer")))
                                            : seatRow.s.kind === "you" ? qsTr("this computer · hosting")
                                            : seatRow.s.kind === "here" ? qsTr("this computer · takes turns")
                                            : seatRow.s.kind === "computer" ? qsTr("%1 · gives the seat up if someone asks").arg(page.win.levelName(seatRow.s.level))
                                            : seatRow.s.filled ? (seatRow.s.via === "phone" ? qsTr("phone browser") : qsTr("%1 · encrypted link").arg(seatRow.s.device || qsTr("Zirah computer")))
                                            : qsTr("open seat · waiting for someone nearby")
                                    }
                                }
                            }
                            Row {
                                id: ends
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8
                                PushButton { visible: !!seatRow.ask; text: qsTr("No"); onClicked: Ludo.letIn(seatRow.ask.id, false) }
                                PushButton { visible: !!seatRow.ask; text: qsTr("Let in"); primary: true; onClicked: Ludo.letIn(seatRow.ask.id, true) }
                                Tag {
                                    visible: !seatRow.ask
                                    lu: page.lu
                                    readonly property bool ready: seatRow.s.kind === "you" || seatRow.s.kind === "here" || seatRow.s.filled
                                    hue: ready ? "green" : "stone"
                                    icon: ready ? I.P.check : ""
                                    text: seatRow.s.kind === "you" || seatRow.s.kind === "here" ? qsTr("Ready") : seatRow.s.filled ? qsTr("Joined", "someone took this Ludo seat")
                                        : seatRow.s.kind === "computer" ? qsTr("Plays", "the computer plays this Ludo seat") : qsTr("Open", "a Ludo seat nobody has yet")
                                }
                            }
                        }
                    }
                    Section { width: parent.width; text: qsTr("Who can find this game") }
                    WhoSees { anchors.horizontalCenter: parent.horizontalCenter; lu: page.lu; network: page.net; open: page.door.open === true }
                }
            }

            // The door
            Strip {
                id: doorStrip
                width: parent.width
                lu: page.lu
                hue: page.door.open ? "green" : "amber"
                icon: page.door.open ? I.P.shield : I.P.warn
                text: !page.door.connected ? qsTr("This computer isn’t on a network: nobody nearby can join. Play with people at this computer instead.")
                    : page.door.open ? qsTr("The door is open on %1 only, for this game: Ludo’s port %2 closes the moment the game ends. Only names, moves and reactions go through it.").arg(page.net).arg(page.door.port || 8150)
                    : qsTr("%1 isn’t a trusted network, so Ludo’s door is shut. Open it here for this game only, or play with the people at this computer.").arg(page.net)
                PushButton {
                    visible: page.door.connected === true && page.door.open !== true && page.door.securityd === true
                    text: qsTr("Open here for this game")
                    primary: true
                    onClicked: Ludo.openHere()
                }
            }
            Row {
                width: parent.width
                spacing: 10
                // (left out of a window too short for them above the foot: they'd lie under its words and buttons)
                visible: doorStrip.y + doorStrip.height + top.spacing + Math.max(fact1.implicitHeight, fact2.implicitHeight, fact3.implicitHeight) <= page.height - foot.height - 12
                FactCard { id: fact1; width: (parent.width - 20) / 3; lu: page.lu; icon: I.P.wifi; hue: "blue"; title: qsTr("No internet"); text: qsTr("the game never leaves this Wi-Fi") }
                FactCard { id: fact2; width: (parent.width - 20) / 3; lu: page.lu; icon: I.P.users; hue: "violet"; title: qsTr("No accounts"); text: qsTr("a first name is all anyone gives") }
                FactCard { id: fact3; width: (parent.width - 20) / 3; lu: page.lu; icon: I.P.dice; hue: "red"; title: qsTr("One referee"); text: qsTr("this computer rolls and checks every move") }
            }
        }
    }
    ScrollBar {
        flickable: scroller
        anchors.right: scroller.right; anchors.rightMargin: -14
        anchors.top: scroller.top; anchors.bottom: scroller.bottom
    }
    Row {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        spacing: 10
        Words {
            width: parent.width - cancel.width - start.width - 20
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("The game starts when you say. Empty seats can go to the computer.")
            size: 12; muted: true
        }
        PushButton { id: cancel; text: qsTr("Cancel"); onClicked: Ludo.endGame() }
        PushButton { id: start; text: qsTr("Start the game"); primary: true; onClicked: Ludo.startGame() }
    }
}
