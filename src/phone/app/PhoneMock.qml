import QtQuick
import Zirah.Ui

// A phone drawn in lines, with what its screen shows inside (the linking
// steps show what to tap on the phone). Not a picture of any real phone.
Item {
    id: mock
    property string time: "18:40"
    property string battery: "64%"
    property color screen: Theme.dark ? "#0F172A" : "#FFFFFF"
    property color ink: Theme.dark ? "#E2E8F0" : "#0F172A"
    default property alias content: inner.data
    property string caption: ""
    width: 170; height: 330 + (caption !== "" ? 26 : 0)
    readonly property bool mono: Theme.t.style === "mono"
    Rectangle {
        id: body
        width: parent.width; height: mock.height - (mock.caption !== "" ? 26 : 0)
        radius: mock.mono || Theme.c.square ? 6 : 26
        color: mock.mono ? "#FFFFFF" : "#111827"
        border.width: mock.mono ? 2 : 0; border.color: "#000000"
        Rectangle {
            id: glass
            anchors.fill: parent; anchors.margins: 6
            radius: mock.mono || Theme.c.square ? 3 : 21
            color: mock.screen
            clip: true
            Row {
                x: 12; y: 6; width: parent.width - 24
                Text { width: parent.width / 2; text: mock.time; color: mock.ink; font.family: Theme.t.font; font.pixelSize: 9; font.weight: Font.DemiBold }
                Text { width: parent.width / 2; horizontalAlignment: Text.AlignRight; text: mock.battery; color: mock.ink; font.family: Theme.t.font; font.pixelSize: 9 }
            }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 6; width: Math.min(46, parent.width * 0.3); height: 11; radius: 6; color: mock.mono ? "#000000" : "#111827" }
            Item { id: inner; x: 10; y: 26; width: parent.width - 20; height: parent.height - 34 }
        }
    }
    Text {
        visible: mock.caption !== ""
        y: body.height + 6; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
        text: mock.caption; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
    }
}
