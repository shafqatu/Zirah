import QtQuick
import Zirah.Ui
import Zirah.Audio

// How far the song has got; click or drag to go elsewhere in it.
Item {
    id: bar
    property real duration: 0
    property real position: 0
    property color trackColor: Tokens.track
    property color fillColor: Tokens.accent
    property color knobColor: "#FFFFFF"
    signal seek(real seconds)
    implicitHeight: 16

    property bool dragging: false
    property real dragFrac: 0
    readonly property real frac: dragging ? dragFrac : (duration > 0 ? Math.max(0, Math.min(1, position / duration)) : 0)

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width; height: mouse.containsMouse || bar.dragging ? 5 : 4
        radius: Tokens.square ? 0 : height / 2
        color: bar.trackColor
        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
        Rectangle {
            width: parent.width * bar.frac; height: parent.height
            radius: parent.radius
            color: bar.fillColor
        }
    }
    Rectangle {
        visible: bar.duration > 0
        width: 14; height: 14; radius: Tokens.square ? 0 : 7
        x: Math.max(0, Math.min(bar.width - width, bar.width * bar.frac - width / 2))
        anchors.verticalCenter: parent.verticalCenter
        color: bar.knobColor
        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.25)
    }
    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Position")
    Accessible.description: qsTr("%1 of %2 seconds").arg(Math.round(bar.frac * bar.duration)).arg(Math.round(bar.duration))
    MouseArea {
        id: mouse
        anchors.fill: parent
        anchors.topMargin: -6; anchors.bottomMargin: -6
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: bar.duration > 0
        function fracAt(x) { return Math.max(0, Math.min(1, x / bar.width)) }
        onPressed: (e) => { bar.dragging = true; bar.dragFrac = fracAt(e.x) }
        onPositionChanged: (e) => { if (bar.dragging) bar.dragFrac = fracAt(e.x) }
        onReleased: (e) => { bar.dragFrac = fracAt(e.x); bar.dragging = false; bar.seek(bar.dragFrac * bar.duration) }
        onCanceled: bar.dragging = false
    }
    // (its keys: Back 5 Seconds and On 5 Seconds)
    HoverTip { target: bar; hovered: mouse.containsMouse && !bar.dragging; text: qsTr("Go to a point in the song") + " (Left, Right)" }
}
