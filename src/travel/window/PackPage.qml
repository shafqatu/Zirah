import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "What can stay at home?": the suitcase and the house.
StepPage {
    id: page
    property var win: null
    readonly property var plan: win.plan
    leastHeight: 560
    noteItems: [
        Line { text: qsTr("Back on %1").arg(Travel.dayText(page.plan.back)) + " ·"; size: 12; soft: true },
        LinkText { text: qsTr("Change…"); font.pixelSize: Theme.fs(12); property string command: "tripName"; onClicked: page.win.run(command) }
    ]
    note: page.plan.homeAccounts.indexOf("clouds") >= 0 && page.plan.kind === "cloud" ? qsTr("Your cloud drive stays home, so the rest can’t wait in it.") : ""
    buttons: [
        PushButton { height: 32; text: qsTr("Cancel"); onClicked: page.win.close() },
        PushButton { height: 32; primary: true; enabled: page.plan.something; text: page.plan.keysStay ? qsTr("Next: passwords") : qsTr("Next: where it waits"); property string command: "next"; onClicked: page.win.run(command) }
    ]
    StepHead { step: 1; title: qsTr("What can stay at home?"); text: qsTr("Drag it to the house. It leaves this computer until you’re back.") }
    Item {
        id: floor
        Layout.fillWidth: true; Layout.fillHeight: true
        readonly property real half: (width - 26) / 2
        SuitcaseFrame {
            width: floor.half; height: parent.height
            DropArea { anchors.fill: parent; anchors.margins: -20; onDropped: (d) => { if (d.source.home) page.plan.put(d.source.key, false) } }
            Item {
                id: bagHead
                width: parent.width; height: bagTitle.implicitHeight
                Line { id: bagTitle; wrapMode: Text.NoWrap; text: qsTr("Comes along"); size: 16; font.weight: Font.Bold; color: TravelLook.bagInk }
                Line { anchors.right: parent.right; anchors.baseline: bagTitle.baseline; text: Travel.sizeText(page.plan.alongBytes); strong: true }
            }
            TileGrid {
                anchors { top: bagHead.bottom; topMargin: 13; left: parent.left; right: parent.right; bottom: bagFoot.top; bottomMargin: 12 }
                tiles: page.plan.along; area: floor; other: "house"
                onSent: (key) => page.plan.put(key, true)
                onParted: (key) => page.plan.part(key)
            }
            Row {
                id: bagFoot
                anchors.bottom: parent.bottom
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.6; path: TravelLook.icons.plus; color: Theme.c.muted }
                Line { text: qsTr("New files you make on the way are here too"); size: 11.5; soft: true }
            }
        }
        HouseFrame {
            x: floor.half + 26; width: floor.half; height: parent.height
            DropArea { anchors.fill: parent; anchors.margins: -18; onDropped: (d) => { if (!d.source.home) page.plan.put(d.source.key, true) } }
            Item {
                id: houseHead
                width: parent.width; height: houseTitle.implicitHeight
                Line { id: houseTitle; wrapMode: Text.NoWrap; text: qsTr("Stays home"); size: 16; font.weight: Font.Bold; color: TravelLook.homeInk }
                Line { anchors.right: parent.right; anchors.baseline: houseTitle.baseline; text: Travel.sizeText(page.plan.homeBytes); strong: true }
            }
            TileGrid {
                anchors { top: houseHead.bottom; topMargin: 13; left: parent.left; right: parent.right; bottom: houseFoot.top; bottomMargin: 12 }
                tiles: page.plan.stay; area: floor; other: "suitcase"; holes: true
                onSent: (key) => page.plan.put(key, false)
                onParted: (key) => page.plan.part(key)
            }
            Row {
                id: houseFoot
                anchors.bottom: parent.bottom
                width: parent.width
                spacing: 12
                Door { id: door; size: 60; anchors.verticalCenter: parent.verticalCenter }
                Line { width: parent.width - door.width - 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Sealed with a password only you know, on a drive or computer you pick."); size: 12; soft: true; lineHeight: 1.2 }
            }
        }
    }
}
