import QtQuick
import Zirah.Ui

// A box the person ticks for themselves, and what it says beside it. (No
// Accessible press or toggle action, as on the answers' cards: another
// program could tick it for the person. A screen reader presses Space.)
Item {
    id: tick
    property bool on: false
    property string title: ""
    property string text: ""
    property real titleSize: 14
    property real textSize: 12.5
    property bool strong: false         // the one about responsibility: its box is drawn harder
    implicitHeight: Math.max(box.height + 2, words.implicitHeight)
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: title
    Accessible.description: text
    Accessible.checked: on
    Keys.onSpacePressed: (e) => { if (!e.isAutoRepeat) tick.on = !tick.on }
    Rectangle {
        id: box
        y: 1
        width: 22; height: 22
        radius: FriendLook.square ? 0 : 5
        color: tick.on ? FriendLook.accent : FriendLook.tile
        border.width: tick.on && !FriendLook.mono ? 0 : tick.strong ? 2 : 1.5
        border.color: FriendLook.mono ? FriendLook.ink : tick.strong ? FriendLook.accent : FriendLook.ringOff
        PathIcon { visible: tick.on; anchors.centerIn: parent; size: 16; lineWidth: 3; path: FriendLook.icons.check; color: FriendLook.onFill }
        Rectangle { visible: tick.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + (parent.radius > 0 ? 3 : 0); color: "transparent"; border.width: 2; border.color: FriendLook.accent }
    }
    TwoLines {
        id: words
        x: box.width + 12; width: parent.width - x
        spacing: 3
        title: tick.title; titleSize: tick.titleSize; titleWeight: Font.DemiBold
        text: tick.text; textSize: tick.textSize
    }
    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: tick.on = !tick.on }
}
