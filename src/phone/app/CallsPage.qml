import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// Calls: who called and who was missed, from the phone's ringing (kept like
// texts, 30 days). Talking through the computer comes later.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var calls: Phone.calls.slice().reverse()
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    Column {
        id: col
        x: 22; y: 20; width: page.width - 44; spacing: 10
        Column {
            width: parent.width; spacing: 3
            Text { text: qsTr("Calls"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                   text: qsTr("Who rang the phone while it was linked. You answer on the phone; talking through this computer comes later.") }
        }
        Rectangle {
            visible: page.calls.length > 0
            width: parent.width; height: list.implicitHeight + 8
            radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
            Column {
                id: list
                x: 4; y: 4; width: parent.width - 8
                Repeater {
                    model: page.calls
                    Item {
                        required property var modelData
                        required property int index
                        width: list.width; height: 50
                        Rectangle { visible: index > 0; x: 50; width: parent.width - 60; height: 1; color: page.c.divider }
                        Rectangle {
                            x: 10; anchors.verticalCenter: parent.verticalCenter; width: 30; height: 30; radius: 15
                            color: page.win.soft(modelData.event === "missed" ? "bad" : "ok", 0.15)
                            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: G.call; color: page.win.tone(modelData.event === "missed" ? "bad" : "ok") }
                        }
                        Column {
                            x: 50; anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.name || modelData.number || qsTr("Unknown number"); color: modelData.event === "missed" ? page.win.tone("bad") : page.c.text
                                   font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { text: (modelData.event === "missed" ? qsTr("Missed") : qsTr("Answered on the phone")) + (modelData.name && modelData.number ? " · " + modelData.number : "")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Text { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                               text: page.win.when(modelData.date); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
        Text {
            visible: page.calls.length === 0
            width: parent.width; topPadding: 30; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            text: qsTr("No calls while it was linked.")
        }
    }
}
