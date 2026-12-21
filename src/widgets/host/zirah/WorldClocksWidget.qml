import QtQuick
import Zirah.Ui
import Zirah.Widgets

// World clocks: the time in Zirah Clocks' cities (those shown in the clock's
// panel), with how far ahead or behind they are
Widget {
    id: w
    title: qsTr("World clocks")
    size: Widget.Small
    reads: ["clocks"]
    onClicked: ZirahFeeds.open("zirah/worldclocks")

    readonly property var cities: ((ZirahFeeds.clocks || {}).world || []).slice(0, 3)

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        Column {
            width: parent.width
            spacing: 8

            ZirahWidgetHead {
                anchors.left: parent.left
                icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3.5 12h17 M12 3c2.5 2.6 3.6 5.7 3.6 9s-1.1 6.4-3.6 9c-2.5-2.6-3.6-5.7-3.6-9s1.1-6.4 3.6-9z"
                text: qsTr("World clocks")
            }

            Repeater {
                model: w.cities
                Item {
                    required property var modelData
                    width: parent.width
                    height: Math.max(names.height, clock.height)
                    Column {
                        id: names
                        anchors.left: parent.left
                        anchors.right: clock.left
                        anchors.rightMargin: 8
                        Label { width: parent.width; bold: true; elide: Text.ElideRight; text: modelData.name }
                        Label {
                            width: parent.width
                            small: true
                            muted: true
                            elide: Text.ElideRight
                            // "Tomorrow · +4 h"
                            text: [modelData.day, modelData.rel].filter(s => s).join(" · ") || qsTr("Same time")
                        }
                    }
                    Label {
                        id: clock
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        big: true
                        text: modelData.time + (modelData.ampm ? " " + modelData.ampm : "")
                    }
                }
            }

            // No cities yet
            Label {
                visible: w.cities.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                muted: true
                text: qsTr("Add cities in Zirah Clocks and they show here.")
            }
        }
    }
}
