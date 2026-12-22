import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// Waiting to be sent (the board "No internet"): it goes by itself once the
// computer is online; until then it can be stopped.
PageBody {
    id: page
    buttons: [ PushButton { text: qsTr("Done"); primary: true; onClicked: Problems.close() } ]

    Hero {
        Layout.fillWidth: true
        hue: Look.amber
        icon: Look.more.hourglass
        title: qsTr("Waiting to be sent")
        sub: qsTr("Zirah’s report server can’t be reached just now.")
        more: qsTr("The report will be sent when it can be. You can still delete it in Control Panel › Privacy.")
        move: "waiting"
        moveText: qsTr("The professor waits, his hourglass in hand.")
    }

    PlainCard {
        Layout.fillWidth: true
        implicitHeight: waitCol.implicitHeight + 24
        Column {
            id: waitCol
            x: 14; y: 12; width: parent.width - 28
            spacing: 0
            Text { text: qsTr("Waiting on this computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; bottomPadding: 6 }
            Text {
                visible: Problems.waitingList.length === 0
                text: qsTr("Nothing is waiting any more.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Repeater {
                model: Problems.waitingList
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: parent.width; height: 54
                    Rectangle { visible: index > 0; width: parent.width; height: 1; color: Look.line }
                    AppIcon { visible: modelData.appId !== "org.zirah.Desktop"; x: 0; anchors.verticalCenter: parent.verticalCenter; appId: modelData.appId; icon: "application-x-executable"; size: 32 }
                    IconBox { visible: modelData.appId === "org.zirah.Desktop"; x: 0; anchors.verticalCenter: parent.verticalCenter; size: 32; path: Look.more.computer }
                    TwoLines { x: 44; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - 230; title: modelData.title; text: modelData.line; one: true }
                    Rectangle {
                        anchors.right: dont.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        width: pill.implicitWidth + 18; height: 22; radius: Look.pillR
                        color: Look.oddSoft; border.width: 1; border.color: Look.oddLine
                        Text { id: pill; anchors.centerIn: parent; text: qsTr("Waiting"); color: Look.warnInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                    PushButton { id: dont; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Don’t send it"); onClicked: Problems.dontSend(modelData.id) }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [{ i: Look.more.offline, h: Look.blue, t: qsTr("Goes once you’re online"), s: qsTr("Nothing to press") },
                    { i: Look.icons.clock, h: Look.amber, t: qsTr("Unsent after 30 days?"), s: qsTr("Then it’s deleted here") },
                    { i: Look.icons.lock, h: Look.green, t: qsTr("Kept in your home folder"), s: qsTr("On the encrypted disk") }]
            delegate: PlainCard {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: Math.max(66, fact.implicitHeight + 24)
                IconBox { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 34; hue: modelData.h; path: modelData.i }
                TwoLines { id: fact; x: 58; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 70; title: modelData.t; text: modelData.s }
            }
        }
    }
    Item { Layout.fillHeight: true }
}
