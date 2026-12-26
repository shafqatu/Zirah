import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// Up next: the song playing and what follows, with Shuffle and Repeat; drag
// a song by its handle to move it, right-click to take it out.
Item {
    id: panel
    signal songMenu(int index, Item from, real x, real y)
    readonly property var queue: AudioApp.queue

    Text {
        x: 16; y: 16
        text: qsTr("Up next")
        color: Tokens.sideText
        font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
    }
    Text {
        anchors.right: parent.right; anchors.rightMargin: 16
        y: 20
        width: parent.width - 130; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
        visible: AudioApp.queueFrom !== ""
        text: qsTr("from %1").arg(AudioApp.queueFrom)
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        id: chips
        x: 16; y: 48
        spacing: 6
        ChoiceChip { text: qsTr("Shuffle"); on: panel.queue.shuffle; onClicked: panel.queue.shuffle = !panel.queue.shuffle }
        ChoiceChip { text: qsTr("Repeat all"); on: panel.queue.repeat === "all"; onClicked: panel.queue.repeat = panel.queue.repeat === "all" ? "off" : "all" }
        ChoiceChip { text: qsTr("Repeat one"); on: panel.queue.repeat === "one"; onClicked: panel.queue.repeat = panel.queue.repeat === "one" ? "off" : "one" }
    }

    ListView {
        id: list
        x: 8; y: chips.y + chips.height + 12
        width: parent.width - 16
        height: foot.y - y - 8
        clip: true
        model: panel.queue
        boundsBehavior: Flickable.StopAtBounds
        property int dragFrom: -1
        property int dragTo: -1
        delegate: Item {
            id: row
            required property int index
            required property string title
            required property string artist
            required property string artUrl
            required property bool current
            required property bool played
            required property bool addedByYou
            // Songs already played aren't shown; the one playing leads
            width: list.width
            height: played ? 0 : 50
            visible: !played
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Tokens.square ? 0 : 8
                color: row.current ? Tokens.sideAccentSoft : (mouse.containsMouse ? Tokens.rowHover : "transparent")
                border.width: row.current && Tokens.mono ? 1 : 0; border.color: "#000000"
            }
            Rectangle {
                visible: list.dragTo === row.index && list.dragFrom !== row.index
                width: parent.width; height: 2
                y: list.dragFrom < row.index ? parent.height - 1 : -1
                color: Tokens.sideAccent
            }
            Cover { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 36; height: 36; radius: Tokens.square ? 0 : 4; source: row.artUrl }
            Column {
                x: 54; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 54 - 34
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.title
                    color: Tokens.sideText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.current ? qsTr("Playing · %1 of %2").arg(AudioApp.clock(AudioApp.position)).arg(AudioApp.clock(AudioApp.duration))
                        : row.addedByYou ? qsTr("You added it · plays next") : row.artist
                    color: row.current || row.addedByYou ? Tokens.sideAccent : Tokens.sideMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Accessible.role: Accessible.ListItem
            Accessible.name: row.current ? qsTr("Playing: %1").arg(row.title) : row.title
            Accessible.onPressAction: panel.queue.playIndex(row.index)
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (e) => { if (e.button === Qt.RightButton) panel.songMenu(row.index, row, e.x, e.y) }
                onDoubleClicked: panel.queue.playIndex(row.index)
            }
            // The handle: drag to move the song
            Item {
                id: handle
                visible: !row.current
                anchors.right: parent.right; anchors.rightMargin: 4
                width: 28; height: parent.height
                PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.6; path: Icons.handle; color: Tokens.sideMuted }
                Accessible.role: Accessible.Grip
                Accessible.name: qsTr("Drag to move %1").arg(row.title)
                // (a passive hover: the row keeps its own)
                HoverHandler { id: handleHover }
                HoverTip { target: handle; hovered: handleHover.hovered && !handleMouse.pressed; text: handle.Accessible.name }
                MouseArea {
                    id: handleMouse
                    anchors.fill: parent
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    preventStealing: true
                    onPressed: { list.dragFrom = row.index; list.dragTo = row.index }
                    onPositionChanged: (e) => {
                        const p = mapToItem(list.contentItem, e.x, e.y)
                        const at = list.indexAt(10, p.y)
                        if (at > panel.queue.currentIndex) list.dragTo = at
                    }
                    onReleased: {
                        if (list.dragTo >= 0 && list.dragTo !== list.dragFrom) panel.queue.move(list.dragFrom, list.dragTo)
                        list.dragFrom = list.dragTo = -1
                    }
                    onCanceled: list.dragFrom = list.dragTo = -1
                }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: list.top; anchors.bottom: list.bottom }

    Text {
        visible: panel.queue.count === 0
        x: 16; y: list.y + 10
        width: parent.width - 32; wrapMode: Text.WordWrap
        text: qsTr("Nothing is queued. Play an album or a song, or right-click one and choose Play next.")
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Text {
        id: foot
        x: 16; width: parent.width - 32
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        wrapMode: Text.WordWrap
        text: (panel.queue.repeat === "all" ? qsTr("Then the queue starts again.") : panel.queue.repeat === "one" ? qsTr("This song plays again and again.")
                                                                                 : panel.queue.upNextText + ".")
              + " " + qsTr("The queue and where you were are kept when Zirah Audio closes.")
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
}
