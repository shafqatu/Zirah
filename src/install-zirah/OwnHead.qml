import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// The heading of Choose my own's pages: STEP 2 OF 5 · YOUR OWN PARTS, the
// question, and the three short pages (Room, Parts, Check) as a stepper
Item {
    id: head
    property var host
    property int at: 0                    // 0 Room, 1 Parts, 2 Check
    property string title: ""
    property string sub: ""
    readonly property var k: Look.k
    implicitHeight: Math.max(words.implicitHeight, 30)

    StepHeader {
        id: words
        width: parent.width - steps.width - 16
        eyebrow: head.host ? qsTr("%1 · YOUR OWN PARTS").arg(head.host.eyebrow(2, qsTr("Where"))) : ""
        title: head.title
        sub: head.sub
    }
    Row {
        id: steps
        anchors.right: parent.right
        y: 8
        spacing: 0
        Repeater {
            model: [qsTr("Room"), qsTr("Parts"), qsTr("Check")]
            delegate: Row {
                id: st
                required property string modelData
                required property int index
                readonly property bool done: index < head.at
                readonly property bool now: index === head.at
                spacing: 7
                Rectangle {
                    width: 20; height: 20
                    radius: Look.square ? 0 : 10
                    color: st.done ? Look.tone.ok.fill : st.now ? head.k.accFill : "transparent"
                    border.width: st.done || st.now ? 0 : 1.5
                    border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.35) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.25)
                    PathIcon { visible: st.done; anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                    Text {
                        visible: !st.done
                        anchors.centerIn: parent
                        text: String(st.index + 1)
                        color: st.now ? (Look.mono ? Look.paper : "#FFFFFF") : head.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: st.modelData
                    color: st.now ? head.k.text : head.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: st.now ? Font.DemiBold : Font.Medium
                }
                Rectangle {
                    visible: st.index < 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26 + 9; height: 2
                    color: "transparent"
                    Rectangle { x: 1; width: 26; height: 2; color: st.done ? Look.tone.ok.fill : head.k.line }
                }
            }
        }
    }
}
