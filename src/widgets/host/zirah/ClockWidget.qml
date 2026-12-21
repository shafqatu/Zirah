import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Clock: the time, the long date, and two of Zirah Clocks' world clocks
// (those shown in the clock's panel)
Widget {
    id: w
    title: qsTr("Clock")
    size: Widget.Medium
    reads: ["clocks"]
    onClicked: ZirahFeeds.open("zirah/clock")

    readonly property var c: ZirahFeeds.clocks

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        Column {
            width: parent.width
            spacing: 6
            Row {
                anchors.left: parent.left
                spacing: 6
                Label {
                    id: time
                    huge: true
                    text: w.c.time || ""
                }
                Label {
                    anchors.baseline: time.baseline
                    muted: true
                    text: w.c.ampm || ""
                    visible: text !== ""
                }
            }
            Label {
                width: parent.width
                muted: true
                elide: Text.ElideRight
                text: w.c.date || ""
            }
        }

        // Two world clocks: the time, then the city
        Row {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            spacing: 14
            Repeater {
                model: (w.c.world || []).slice(0, 2)
                Row {
                    required property var modelData
                    spacing: 5
                    Label { small: true; bold: true; text: modelData.time + (modelData.ampm ? " " + modelData.ampm : "") }
                    Label { small: true; muted: true; text: modelData.name }
                }
            }
        }
    }
}
