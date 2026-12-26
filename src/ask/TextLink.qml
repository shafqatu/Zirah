import QtQuick
import Zirah.Ui

// Words that act like a button (Edit, Try again, Undo, Control Panel ›
// Professor): the theme's accent, underlined on hover (always in Mono),
// with a small icon before them when given.
Item {
    id: link
    property string text: ""
    property string icon: ""
    property string tip: ""
    property bool small: false
    property bool muted: false
    property color color: muted ? Look.muted : (Look.mono ? Look.ink : Look.accent)
    signal clicked()
    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight
    Accessible.role: Accessible.Button
    Accessible.name: tip !== "" ? tip : text
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()
    Row {
        id: row
        spacing: 5
        PathIcon { visible: link.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: link.small ? 11 : 13; lineWidth: 2; color: link.color; path: link.icon }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: link.text
            color: link.color
            font.family: Theme.t.font; font.pixelSize: Theme.fs(link.small ? 11 : 12.5); font.weight: link.muted ? Font.Normal : Font.DemiBold
            font.underline: mouse.containsMouse || (Look.mono && !link.muted) || link.activeFocus
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent; anchors.margins: -6
        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
        onClicked: link.clicked()
    }
    // Its tip, when it has one (src/ui/HoverTip.qml)
    HoverTip { target: link; hovered: mouse.containsMouse; text: link.tip }
}
