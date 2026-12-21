import QtQuick
import Zirah.Ui

// The shelf along the bottom: every version of the file as a little page, the
// oldest left, the file as it is now at the right after a line. Copies from
// the backup stand further left, before a line of their own. A click, a drag
// along it, or the arrow keys pick one.
Item {
    id: shelf
    required property var old           // OlderVersions
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property var entries: old.entries
    implicitHeight: Math.round(84 + labelMetrics.height * 2 + 16)
    FontMetrics { id: labelMetrics; font.family: shelf.t.font; font.pixelSize: Theme.fs(12) }
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Versions, oldest first")

    readonly property real each: Math.min(78, Math.max(62 * Math.max(1, Theme.textScale), entries.length ? Math.floor((width - 24 - 18) / entries.length) : 62))

    function pickAt(x) {
        const at = list.indexAt(x - list.x + list.contentX, 10)
        if (at >= 0) old.index = at
        else if (x - list.x + list.contentX > list.contentWidth - 4) old.index = entries.length - 1
        else if (x < list.x) old.index = 0
    }

    ListView {
        id: list
        x: 12; y: 0
        width: parent.width - 24; height: parent.height
        orientation: ListView.Horizontal
        interactive: false
        clip: true
        cacheBuffer: 0
        model: shelf.entries
        currentIndex: shelf.old.index
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: Qt.callLater(reveal)
        onCountChanged: Qt.callLater(reveal)
        onWidthChanged: Qt.callLater(reveal)
        function reveal() { if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain) }
        delegate: Item {
            id: entry
            required property var modelData
            required property int index
            readonly property bool picked: index === shelf.old.index
            readonly property bool first: modelData.now || (index > 0 && !modelData.backup && shelf.entries[index - 1].backup)
            width: shelf.each + (first && index > 0 ? 9 : 0); height: list.height
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.when + (modelData.backup ? ", " + qsTr("in your backup") : "")
            Accessible.selected: picked

            Rectangle {   // the line before Now, and after the backup's
                visible: entry.first && entry.index > 0
                x: 4; y: 12; width: 1; height: parent.height - 24
                color: shelf.mono ? shelf.t.cText : shelf.c.divider
            }
            Rectangle {
                x: entry.width - shelf.each + 1; y: 6
                width: shelf.each - 2; height: parent.height - 12
                radius: shelf.t.appRadius === 0 ? 0 : 8
                color: entry.picked || (mouse.over === entry.index) ? shelf.c.hover : "transparent"
                LittlePage {
                    id: little
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: entry.picked ? 6 : 10
                    picked: entry.picked
                    source: shelf.old.pageSource(entry.modelData)
                    Behavior on y { NumberAnimation { duration: Theme.durFast } }
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 78
                    width: parent.width
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        text: entry.modelData.day
                        color: shelf.c.text; font.family: shelf.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        text: entry.modelData.backup ? qsTr("backup") : entry.modelData.clock
                        color: shelf.c.muted; font.family: shelf.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent; anchors.bottomMargin: bar.needed ? 12 : 0
        hoverEnabled: true
        property int over: -1
        onPositionChanged: (e) => {
            if (pressed) shelf.pickAt(e.x)
            over = list.indexAt(e.x - list.x + list.contentX, 10)
        }
        onExited: over = -1
        onPressed: (e) => shelf.pickAt(e.x)
    }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        orientation: Qt.Vertical
        onWheel: (e) => {
            const by = e.pixelDelta.x || e.pixelDelta.y || (e.angleDelta.x || e.angleDelta.y) * 0.6
            list.contentX = Math.max(0, Math.min(list.contentWidth - list.width, list.contentX - by))
        }
    }
    ScrollBar {
        id: bar
        flickable: list
        horizontal: true
        anchors.bottom: parent.bottom
        x: 12; width: parent.width - 24
    }
}
