import QtQuick
import Zirah.Ui
import Zirah.Recorder

// A button on the stage's floating bar: an icon and a word ("Marker",
// "Done", "Trim to selection"). Outlined, or flat for the edit tools; `on`
// lights it (the tool in use).
Item {
    id: b
    property string icon: ""
    property string text: ""
    property string tip: ""
    property string command: ""          // its command in the window's list: the tip shows its name and keys
    property bool outlined: true
    property bool on: false
    property bool enabled: true
    property bool filledIcon: false
    property real size: 36
    signal clicked()
    implicitWidth: row.implicitWidth + (outlined ? 26 : 16)
    implicitHeight: size
    width: implicitWidth; height: implicitHeight
    opacity: enabled ? 1 : 0.4

    Accessible.role: Accessible.Button
    Accessible.name: tip !== "" ? tip : text
    activeFocusOnTab: true
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: Tokens.btnRadius
        color: b.on ? Tokens.onBg : (mouse.containsMouse && b.enabled ? Tokens.hover : "transparent")
        border.width: b.activeFocus ? 2 : (b.outlined && !b.on ? 1 : 0)
        border.color: b.activeFocus ? Tokens.accent : Tokens.btnBorder
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: b.outlined ? 7 : 5
        Item {
            width: b.outlined ? 16 : 14; height: width
            anchors.verticalCenter: parent.verticalCenter
            visible: b.icon !== ""
            PathIcon { anchors.fill: parent; size: parent.width; lineWidth: 2.1; path: b.icon; color: b.on ? Tokens.onInk : Tokens.barInk; visible: !b.filledIcon }
            // Record and stop are solid shapes
            Rectangle {
                visible: b.filledIcon
                anchors.centerIn: parent
                width: 10; height: 10
                color: b.on ? Tokens.onInk : Tokens.barInk
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: b.text
            color: b.on ? Tokens.onInk : Tokens.barInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(b.outlined ? 13.5 : 12); font.weight: b.on || b.outlined ? Font.Bold : Font.Medium
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: b.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (b.enabled) b.clicked()
    }
    HoverTip { target: b; hovered: mouse.containsMouse; command: b.command; text: b.tip !== "" ? b.tip : b.text }
}
