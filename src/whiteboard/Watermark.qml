import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// A guest's watermark (share.h): their name, as the host decided, and the time,
// tiled faintly across the board, so a photo of the screen says whose it was.
// It takes no clicks and screen readers skip it.
Item {
    id: mark
    property string name
    property string time: Qt.formatTime(new Date(), "HH:mm")
    readonly property string label: name + "  ·  " + time
    readonly property real side: Math.hypot(width, height)
    readonly property int across: Math.ceil(side / 250) + 1
    readonly property int down: Math.ceil(side / 90) + 1
    clip: true
    enabled: false
    Accessible.ignored: true
    Timer {
        interval: 10000; repeat: true; triggeredOnStart: true
        running: mark.visible
        onTriggered: mark.time = Qt.formatTime(new Date(), "HH:mm")
    }
    Item {
        anchors.centerIn: parent
        width: mark.side; height: mark.side
        rotation: -24
        Column {
            anchors.centerIn: parent
            spacing: 56
            Repeater {
                model: mark.down
                delegate: Row {
                    required property int index
                    x: index % 2 ? 125 : 0           // every other row half a step along
                    spacing: 70
                    Repeater {
                        model: mark.across
                        delegate: Text {
                            text: mark.label
                            color: Qt.rgba(0.47, 0.5, 0.56, 0.2)
                            font.family: Theme.t.font; font.pixelSize: 17; font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }
}
