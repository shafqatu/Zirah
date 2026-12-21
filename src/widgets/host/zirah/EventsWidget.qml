import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Next events: what's coming in Zirah Calendar, soonest first, each with its
// calendar's colour
Widget {
    id: w
    title: qsTr("Next events")
    size: Widget.Large
    reads: ["calendar"]
    onClicked: ZirahFeeds.open("zirah/events")

    Events { id: ev }

    readonly property var rows: (ev.list || []).slice(0, 3)   // three fit; the feed has five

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
                icon: "M4 6h16v14H4z M4 10h16 M8 3.5v4 M16 3.5v4"
                text: qsTr("Next")
            }

            Repeater {
                model: w.rows
                // A coloured bar, then the title and when (a Row: turned round in Urdu)
                Row {
                    required property var modelData
                    anchors.left: parent.left
                    width: parent.width
                    spacing: 10
                    topPadding: 4
                    bottomPadding: 4
                    Rectangle {
                        width: 4
                        height: words.height
                        radius: Look.square ? 0 : 2
                        color: Look.mono ? Look.ink : (modelData.color || Look.accent)
                    }
                    Column {
                        id: words
                        width: parent.width - 14
                        spacing: 1
                        Label { width: parent.width; bold: true; elide: Text.ElideRight; text: modelData.title }
                        Label { width: parent.width; small: true; muted: true; elide: Text.ElideRight; text: modelData.when }
                    }
                }
            }

            // Nothing coming, or Calendar not answering
            Label {
                visible: w.rows.length === 0 && ZirahFeeds.calendarState !== ""
                width: parent.width
                topPadding: 4
                wrapMode: Text.Wrap
                muted: true
                text: ZirahFeeds.calendarState === "off" ? qsTr("Zirah Calendar isn’t answering just now.")
                                                         : qsTr("Nothing in the next seven days.")
            }
        }
    }
}
