import QtQuick
import Zirah.Ui

// One thing in the suitcase or the house: dragged across, or clicked (or
// Space) to go there by itself. A folder with folders in it can be opened, so
// that only some of them stay.
Item {
    id: tile
    property var what: ({})             // {key, label, sub, fx, d, hue, home, fixed, parts, together}
    property Item area: null            // where it may be dragged: the whole page
    property string other: ""           // "house" or "suitcase", for screen readers
    signal sent()
    signal parted()
    readonly property bool held: grip.drag.active
    opacity: held ? 0.999 : 1
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: (tile.what.label || "") + ", " + (tile.what.sub || "")
    Accessible.description: tile.what.fixed ? "" : tile.what.home ? qsTr("Put it in the suitcase") : qsTr("Leave it at home")
    Keys.onSpacePressed: if (!tile.what.fixed) tile.sent()
    Keys.onReturnPressed: if (!tile.what.fixed) tile.sent()
    Keys.onRightPressed: if (tile.what.parts) tile.parted()

    // (the place it was lifted from)
    Rectangle { anchors.fill: parent; visible: tile.held; radius: VirusLook.cardR; color: "transparent"; border.width: 1; border.color: TravelLook.dashed }
    Item {
        id: lifted
        property string key: tile.what.key || ""
        property bool home: !!tile.what.home
        width: tile.width; height: tile.height
        Drag.active: tile.held
        Drag.source: lifted
        Drag.hotSpot.x: width / 2; Drag.hotSpot.y: height / 2
        states: State {
            when: tile.held
            ParentChange { target: lifted; parent: tile.area }
            PropertyChanges { lifted.rotation: -3; lifted.z: 100 }
        }
        Rectangle { visible: tile.held; x: VirusLook.mono ? 4 : 0; y: VirusLook.mono ? 4 : 10; width: parent.width; height: parent.height; radius: VirusLook.cardR; color: VirusLook.mono ? VirusLook.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18) }
        Rectangle {
            anchors.fill: parent
            radius: VirusLook.cardR
            color: hover.hovered && !tile.held && !tile.what.fixed ? Qt.tint(TravelLook.tile, Theme.c.hover) : TravelLook.tile
            border.width: tile.held || tile.activeFocus ? 2 : 1
            border.color: tile.held || tile.activeFocus ? VirusLook.accent : VirusLook.cardBorder
        }
        Column {
            anchors.centerIn: parent
            width: parent.width - 16
            spacing: 8
            TripIcon { anchors.horizontalCenter: parent.horizontalCenter; what: tile.what; size: tile.height < 96 ? 30 : 40 }
            Column {
                width: parent.width
                spacing: 1
                Line { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: tile.what.label || ""; strong: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                Line { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: tile.what.sub || ""; size: 11.5; soft: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
            }
        }
        HoverHandler { id: hover }
    }
    MouseArea {
        id: grip
        anchors.fill: parent
        enabled: !tile.what.fixed
        cursorShape: tile.held ? Qt.ClosedHandCursor : Qt.PointingHandCursor
        drag.target: lifted
        drag.threshold: 6
        property bool dragged: false
        onPressed: dragged = false
        onPositionChanged: if (drag.active) dragged = true
        onReleased: { if (dragged) lifted.Drag.drop() }
        onClicked: if (!dragged) tile.sent()
    }
    // Opened into its folders, or put together again
    Rectangle {
        id: partButton
        visible: !!(tile.what.parts || tile.what.together) && !tile.held
        anchors { right: parent.right; top: parent.top; margins: 4 }
        width: 24; height: 24; radius: VirusLook.square ? 0 : 6
        color: part.containsMouse ? Theme.c.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.4; path: tile.what.together ? TravelLook.icons.minus : TravelLook.icons.down; color: Theme.c.muted }
        Accessible.role: Accessible.Button
        Accessible.name: tile.what.together ? qsTr("As one folder again") : qsTr("Choose folders inside")
        MouseArea { id: part; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tile.parted() }
        HoverTip { target: partButton; hovered: part.containsMouse; text: partButton.Accessible.name }
    }
}
