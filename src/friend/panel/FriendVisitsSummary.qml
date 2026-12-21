import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Security Center's way to the visits: who helped last, and the visit as a
// small bar (pointed, used the mouse, paused).
Rectangle {
    id: sum
    signal opened()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var last: FriendVisits.visits[0] || null
    readonly property string line: !last ? qsTr("Nobody in the last 30 days")
                                 : qsTr("%1, %2, %3").arg(last.name).arg(last.day).arg(last.clock) + " · "
                                   + (last.minutes === 1 ? qsTr("1 minute") : qsTr("%n minutes", "", last.minutes))
    implicitHeight: Math.max(64, texts.implicitHeight + 26)
    radius: c.radius
    color: mouse.containsMouse && !c.mono ? FriendLook.mix(c.card, c.accent, FriendLook.dk ? 0.1 : 0.05) : c.card
    border.width: 1
    border.color: mouse.containsMouse && !c.mono ? Qt.alpha(c.accent, 0.45) : c.cardBorder
    activeFocusOnTab: true
    Keys.onReturnPressed: opened()
    Keys.onSpacePressed: opened()
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Help from a friend") + ". " + line
    Accessible.onPressAction: opened()
    Component.onCompleted: FriendVisits.refresh()
    Rectangle {
        id: mark
        x: 13; anchors.verticalCenter: parent.verticalCenter
        width: 38; height: 38; radius: FriendLook.square ? 0 : 10
        color: FriendLook.hue(FriendLook.teal).soft
        border.width: FriendLook.mono ? 1.5 : 0; border.color: FriendLook.ink
        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 1.9; path: "M8 5a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M2.5 19c0-3.3 2.4-5.5 5.5-5.5 1.2 0 2.3.3 3.2.9 M13 8l8 3.2-3.6 1.2L16.2 16z"; color: FriendLook.samInk }
    }
    Column {
        id: texts
        anchors { left: mark.right; leftMargin: 13; right: bar.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Help from a friend"); color: sum.c.text; font.family: sum.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: sum.line; color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12) }
    }
    Item {
        id: bar
        anchors { right: chevron.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        width: sum.last ? 94 : 0; height: 14
        Repeater {
            model: sum.last ? sum.last.spans : []
            delegate: Rectangle {
                required property var modelData
                x: Math.round(94 * modelData.from); width: Math.max(2, Math.round(94 * modelData.to) - x); height: 14
                color: FriendLook.mono ? (modelData.kind === "use" ? FriendLook.ink : FriendLook.paper) : modelData.kind === "use" ? FriendLook.samFill : modelData.kind === "pause" ? FriendLook.track : FriendLook.hue(FriendLook.teal).soft
                border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.ink
            }
        }
    }
    PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: "M9 6l6 6-6 6"; color: sum.c.muted }
    Rectangle { visible: sum.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: sum.radius + 3; color: "transparent"; border.width: 2; border.color: sum.c.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.opened() }
}
