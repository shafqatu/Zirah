import QtQuick
import Zirah.Ui

// A button on the floating tool bar (PillBar): an icon, a word, or the
// primary Edit button. `on` marks a mode that is switched on (Info, Compare).
// `command`: the id it runs in the window's list; its tip then names the
// command and its keys (the window's tipOf, asked only while it shows).
Item {
    id: b
    property string path: ""
    property string text: ""
    property string label: text
    property string command: ""
    property bool on: false
    property bool primary: false
    property bool enabled: true
    property int iconSize: 16
    signal clicked()
    implicitWidth: primary ? row.implicitWidth + 24 : text !== "" && path === "" ? label_.implicitWidth + 16 : 30
    implicitHeight: 28
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: label
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: b.primary ? Theme.t.pRadius ?? Tokens.ir : (Tokens.square ? 0 : 8)
        color: b.primary ? (Tokens.mono ? Tokens.ink : Tokens.accFill)
             : b.on ? Tokens.pillOn : mouse.pressed ? Qt.darker(Tokens.pillHover, 1.3) : mouse.containsMouse && b.enabled ? Tokens.pillHover : "transparent"
        border.width: b.primary && Tokens.classic ? 1 : 0
        border.color: Tokens.ink
    }
    Rectangle {
        visible: b.activeFocus
        anchors.fill: parent; anchors.margins: -2
        radius: Tokens.square ? 0 : 9
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        PathIcon {
            visible: b.path !== ""
            anchors.verticalCenter: parent.verticalCenter
            size: b.iconSize; lineWidth: 2.0
            path: b.path
            color: b.primary ? (Tokens.mono ? Tokens.paper : "#FFFFFF") : b.on ? Tokens.pillOnInk : Tokens.pillInk
        }
        Text {
            id: label_
            visible: b.text !== "" && (b.primary || b.path === "")
            anchors.verticalCenter: parent.verticalCenter
            text: b.text
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: b.on || b.primary ? Font.DemiBold : Font.Medium
            color: b.primary ? (Tokens.mono ? Tokens.paper : "#FFFFFF") : b.on ? Tokens.pillOnInk : Tokens.pillInk
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: b.enabled; onClicked: b.clicked() }
    ToolTipText {
        readonly property string words: {
            if (!mouse.containsMouse) return ""
            const w = b.Window.window
            const own = b.command !== "" && w && typeof w.tipOf === "function" ? w.tipOf(b.command) : ""
            return own !== "" ? own : (b.text === "" ? b.label : "")
        }
        visible: words !== ""
        text: words
    }

    component ToolTipText: Rectangle {
        property alias text: tipLabel.text
        y: parent.height + 8
        x: (parent.width - width) / 2
        width: tipLabel.implicitWidth + 14; height: 22
        radius: Tokens.square ? 0 : 5
        color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.88)
        z: 100
        Text { id: tipLabel; anchors.centerIn: parent; font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.mono ? Tokens.paper : "#FFFFFF" }
    }
}
