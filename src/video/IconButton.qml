import QtQuick
import Zirah.Ui
import Zirah.Video

// A button with a stroke icon (or a short text, like "1×"), for the control
// bar over the video and the panels. `on` keeps it lit (a panel it opens is open).
Item {
    id: b
    property string icon: ""
    property string text: ""
    property string tip: ""
    property string command: ""          // its command in the window's list: the tip shows its name and keys
    property string tipCommand: command  // "" when the tip's own words say more (a switch: Mute, Unmute)…
    property string tipKey: ""           // …and then its key, after them
    property bool on: false
    property bool enabled: true
    property real size: 32
    property real iconSize: 18
    property color ink: Tokens.barInk
    property color onInk: Tokens.onInk
    property color onBg: Tokens.onBg
    property color hoverBg: Tokens.hover
    property bool round: false
    signal clicked()
    implicitWidth: text !== "" ? Math.max(size, label.implicitWidth + 16) : size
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
        radius: b.round ? width / 2 : (Tokens.square ? 0 : 8)
        color: b.on ? b.onBg : (mouse.containsMouse && b.enabled ? b.hoverBg : "transparent")
        border.width: b.activeFocus ? 2 : (b.on ? Tokens.onBorder : 0)
        border.color: b.activeFocus ? Tokens.accent : "#000000"
    }
    PathIcon {
        visible: b.text === ""
        anchors.centerIn: parent
        size: b.iconSize
        lineWidth: 2.1
        path: b.icon
        color: b.on ? b.onInk : b.ink
    }
    Text {
        id: label
        visible: b.text !== ""
        anchors.centerIn: parent
        text: b.text
        color: b.on ? b.onInk : b.ink
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: b.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (b.enabled) b.clicked()
    }
    HoverTip { target: b; hovered: mouse.containsMouse; command: b.tipCommand; text: (b.tip !== "" ? b.tip : b.text) + (b.tipKey !== "" ? " (" + b.tipKey + ")" : "") }
}
