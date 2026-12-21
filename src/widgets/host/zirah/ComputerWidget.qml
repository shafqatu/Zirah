import QtQuick
import Zirah.Ui
import Zirah.Widgets

// This computer: how busy the processor is (the last minute, one look each
// 2 s) and how much memory is in use, counted as Task Manager counts it
Widget {
    id: w
    title: qsTr("This computer")
    width: 270
    height: 206
    reads: ["computer"]
    onClicked: ZirahFeeds.open("zirah/computer")

    Computer { id: pc }

    readonly property real memShare: pc.memoryTotal > 0 ? Math.min(1, pc.memoryUsed / pc.memoryTotal) : 0

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        Column {
            width: parent.width
            spacing: 6

            ZirahWidgetHead {
                anchors.left: parent.left
                icon: "M5 19v-6 M10 19V7 M15 19v-4 M20 19V9"
                text: qsTr("This computer")
            }

            // The last minute; a calm line stays low (a quarter at least is the top)
            Spark {
                width: parent.width
                height: 46
                values: pc.cpuHistory || []
                max: Math.max(25, ...(pc.cpuHistory || [0]))
                color: Look.accent
                Accessible.name: qsTr("Processor, the last minute")
            }

            Item {
                width: parent.width
                height: cpuWord.height
                Label { id: cpuWord; anchors.left: parent.left; small: true; text: qsTr("Processor") }
                Label { anchors.right: parent.right; small: true; muted: true; text: Say.number(pc.cpu || 0) + "%" }
            }

            Meter {
                width: parent.width
                value: w.memShare
                color: Look.accent
                Accessible.name: qsTr("Memory in use")
            }

            Item {
                width: parent.width
                height: memWord.height
                Label { id: memWord; anchors.left: parent.left; small: true; text: qsTr("Memory") }
                // "5.1 / 16 GB" reads from the left in every language
                Label { anchors.right: parent.right; small: true; muted: true; text: "\u2066" + Say.digits(pc.memoryText || "") + "\u2069" }
            }
        }
    }
}
