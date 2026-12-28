import QtQuick
import Zirah.Ui
import Zirah.Chat

// A button with a line icon (and a label, or just the icon), in the look of
// Zirah.Ui's PushButton: primary, secondary or danger (from Zirah Weather).
Item {
    id: button
    property string icon: ""
    property string text: ""
    property string tip: text
    property bool primary: false
    property bool danger: false
    property bool enabled: true
    property bool filled: false        // the play triangle reads better filled
    property string command: ""        // the command it runs (Main.qml's list): its tip, and the check
    property var commands: null        // that list (CommandList), for the tip's words
    property real fontSize: 12.5
    property int padding: text === "" ? 0 : 12
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitWidth: text === "" ? 30 : row.implicitWidth + 2 * padding
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: tip
    activeFocusOnTab: enabled
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()
    readonly property color ink: danger ? "#FFFFFF" : (primary ? t.pText : c.sText)

    Rectangle {
        anchors.fill: parent
        radius: button.primary ? button.t.pRadius : Math.min(button.t.pRadius, 7)
        border.width: button.primary ? (button.t.pBorder === "transparent" ? 0 : 1) : 1
        border.color: button.danger ? button.c.bad : (button.primary ? button.t.pBorder : button.c.sBorder)
        gradient: Gradient {
            GradientStop { position: 0; color: button.danger ? button.c.bad : (button.primary ? button.t.pBg : button.c.sBg) }
            GradientStop { position: 1; color: button.danger ? button.c.bad : (button.primary ? button.t.pBg2 : button.c.sBg2) }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (mouse.containsMouse ? (button.primary || button.danger ? Qt.rgba(1, 1, 1, 0.14) : button.c.hover) : "transparent")
        }
        Rectangle {
            visible: button.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: button.c.accent
        }
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        PathIcon {
            visible: button.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            path: Look.icons[button.icon] || button.icon
            size: button.text === "" ? 13 : 13
            lineWidth: 2.3
            color: button.ink
        }
        Text {
            visible: button.text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: button.text
            color: button.ink
            font.family: button.t.font; font.pixelSize: Theme.fs(button.fontSize)
            font.weight: button.primary ? Font.DemiBold : Font.Normal
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: button.enabled; cursorShape: Qt.PointingHandCursor; onClicked: button.clicked() }
    // An icon: its name (and keys) on hover; a worded button only when its
    // command's name and keys say more than its words
    function saysMore() {
        if (tip !== text) return tip !== ""     // a tip of its own (its key)
        const w = Window.window
        const own = command === "" ? "" : commands && typeof commands.tipOf === "function" ? commands.tipOf(command)
                  : w && typeof w.tipOf === "function" ? w.tipOf(command) : ""
        return own !== "" && own.toLowerCase() !== text.toLowerCase()
    }
    HoverTip { target: button; hovered: mouse.containsMouse && (button.text === "" || button.saysMore()); commands: button.commands; command: button.command; text: button.tip }
}
