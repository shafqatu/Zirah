import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Battery: how full it is, whether it's charging, and the time left as the
// top bar's battery says it
Widget {
    id: w
    title: qsTr("Battery")
    size: Widget.Small
    reads: ["battery"]
    onClicked: ZirahFeeds.open("zirah/battery")

    Battery { id: bat }

    readonly property var more: ZirahFeeds.power
    readonly property bool low: bat.present && !bat.charging && bat.percent <= 15

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        ZirahWidgetHead {
            anchors.left: parent.left
            icon: "M5 7.5h12a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2z M21 10.6v2.8"
            text: qsTr("Battery")
        }

        Ring {
            visible: bat.present
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 4
            value: (bat.percent || 0) / 100
            color: Look.mono ? Look.ink : w.low ? "#DC2626" : Look.accent
            Column {
                spacing: 0
                Symbol {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "bolt"
                    size: 14
                    visible: bat.charging && !w.more.full
                }
                Label { anchors.horizontalCenter: parent.horizontalCenter; big: true; text: Say.number(bat.percent || 0) + "%" }
            }
        }

        Label {
            visible: bat.present
            anchors.bottom: parent.bottom
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            small: true
            muted: true
            elide: Text.ElideRight
            text: w.more.full ? qsTr("Full")
                : w.more.left ? w.more.left
                : bat.charging ? qsTr("Charging")
                : w.more.onBattery ? qsTr("On battery") : qsTr("Plugged in")
        }

        // A desktop computer
        Column {
            visible: !bat.present
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: 4
            Label { width: parent.width; bold: true; wrapMode: Text.Wrap; text: qsTr("No battery") }
            Label { width: parent.width; small: true; muted: true; wrapMode: Text.Wrap; text: qsTr("This computer runs from the mains.") }
        }
    }
}
