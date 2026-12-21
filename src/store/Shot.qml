import QtQuick
import Zirah.Ui
import Zirah.Store

// One of an app's pictures: Flathub's screenshot (fetched and kept in the
// store's cache), or a drawn stand-in for the made-up sample apps.
Item {
    id: shot
    property string source: ""
    readonly property bool mock: source.startsWith("mock:")
    readonly property int variant: mock ? parseInt(source.split(":")[1]) : 0
    readonly property string hue: mock ? source.split(":")[2] : "#0284C7"
    clip: true

    Image {
        id: img
        anchors.fill: parent
        visible: !shot.mock
        source: shot.mock ? "" : shot.source
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        smooth: true
        sourceSize.width: Math.max(320, shot.width * 2)
    }
    Column {
        anchors.centerIn: parent
        visible: !shot.mock && img.status !== Image.Ready
        spacing: 6
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.photo; size: 22; lineWidth: 1.8; color: Theme.c.muted }
        Text {
            text: img.status === Image.Error ? qsTr("The picture didn’t load") : qsTr("Loading the picture…")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // The stand-in: a small window with a list on the left and messages on the right
    Item {
        id: mockArea
        anchors.fill: parent
        visible: shot.mock
        readonly property color line: Look.mono ? "#000000" : (Look.dark ? Qt.rgba(1, 1, 1, 0.22) : "#CBD5E1")
        readonly property color field: Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.08) : "#F1F5F9")
        Rectangle {
            id: mockSide
            width: parent.width * 0.3; height: parent.height
            color: Look.dark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
            border.width: Look.mono ? 1 : 0; border.color: "#000000"
            Column {
                x: 8; y: 10; spacing: 9
                Repeater {
                    model: [70, 55, 80, 45, 60].map((w, i) => w - (shot.variant * 7 + i * 5) % 20)
                    delegate: Row {
                        required property int modelData
                        required property int index
                        spacing: 6
                        Rectangle { width: 7; height: 7; radius: Look.square ? 0 : 4; anchors.verticalCenter: parent.verticalCenter
                                    color: Look.mono ? (index === 0 ? "#000000" : "#FFFFFF") : ["#0284C7", "#DB2777", "#16A34A", "#D97706", "#7C3AED"][index]
                                    border.width: Look.mono ? 1 : 0; border.color: "#000000" }
                        Rectangle { width: mockSide.width * modelData / 120; height: 4; radius: 2; color: mockArea.line; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
        }
        Rectangle {
            x: mockSide.width + 4; width: parent.width - x; height: parent.height
            color: Look.dark ? "#26262A" : "#FFFFFF"
            border.width: Look.mono ? 1 : 0; border.color: "#000000"
            Column {
                x: 8; y: 10; width: parent.width - 16; spacing: 8
                Rectangle { width: parent.width * 0.4; height: 9; radius: 4; color: mockArea.field }
                Repeater {
                    model: [[0, 0.6, 12], [1, 0.48, 12], [0, 0.7, 20], [1, 0.36, 12]].map((b, i) => [(b[0] + shot.variant) % 2, b[1], b[2]])
                    delegate: Item {
                        required property var modelData
                        width: parent.width; height: modelData[2]
                        Rectangle {
                            x: modelData[0] ? parent.width - width : 0
                            width: parent.width * modelData[1]; height: parent.height
                            radius: Look.square ? 0 : 5
                            color: modelData[0] ? (Look.mono ? "#000000" : shot.hue) : (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.12) : "#E2E8F0"))
                            border.width: Look.mono ? 1 : 0; border.color: "#000000"
                        }
                    }
                }
            }
        }
    }
}
