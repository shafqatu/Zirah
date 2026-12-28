import QtQuick
import Zirah.Ui
import Zirah.Ludo

// Someone's device dropped off the Wi-Fi (step 5): the computer plays their
// seat until they're back; the host can wait for them instead
Rectangle {
    id: banner
    property var win
    property int colour: -1
    readonly property var lu: win.lu
    readonly property var seat: (win.game.seats || [])[colour] || ({})
    readonly property string name: seat.name || win.colourName(colour)
    implicitHeight: col.implicitHeight + 28
    height: implicitHeight
    radius: Theme.c.square ? 0 : 16
    color: lu.sheet
    border.color: lu.sheetLine
    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 10
        Row {
            width: parent.width
            spacing: 12
            Token { colour: Math.max(0, banner.colour); lu: banner.lu; r: 15; robot: true; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: parent.width - 56
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Words {
                    width: parent.width; size: 15; weight: Font.Bold
                    text: banner.seat.via === "phone" ? qsTr("%1’s phone dropped off the Wi-Fi").arg(banner.name) : qsTr("%1’s computer dropped off the Wi-Fi").arg(banner.name)
                }
                Words {
                    width: parent.width; size: 12.5; muted: true
                    text: qsTr("The computer plays %1 at Normal until %2 is back, so the game goes on.").arg(banner.win.colourName(banner.colour).toLowerCase()).arg(banner.name)
                }
            }
        }
        Row {
            width: parent.width
            spacing: 8
            Words {
                width: parent.width - waitButton.width - goButton.width - 16
                anchors.verticalCenter: parent.verticalCenter
                size: 12; muted: true
                text: banner.seat.via === "phone" ? qsTr("%1 opens the same page again to take the seat back.").arg(banner.name)
                                                  : qsTr("%1’s Ludo finds the game again by itself.").arg(banner.name)
            }
            PushButton { id: waitButton; text: qsTr("Wait for %1").arg(banner.name); onClicked: Ludo.waitFor(banner.colour) }
            PushButton { id: goButton; text: qsTr("Keep going"); primary: true; onClicked: Ludo.keepGoing(banner.colour) }
        }
    }
}
