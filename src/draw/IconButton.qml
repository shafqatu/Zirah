import QtQuick
import Zirah.Ui

// A secondary button with a line icon, a label or both (the design's Undo,
// Copy text, Pin, Copy, Send). checkable ones show the selection colour
// while on; `menu` adds the little down arrow. A button that runs a command
// of its window's list (`command`) names it and its keys in the tip, the
// window's tipOf(id) asked only while the tip shows (then words and all).
Item {
    id: button
    property string icon: ""
    property string text: ""
    property string tip: text
    property string command: ""
    property bool checked: false
    property bool menu: false
    property bool enabled: true
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool labelled: text !== ""
    implicitWidth: labelled ? row.implicitWidth + 24 : 32
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.checkable: checked
    Accessible.checked: checked
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    readonly property color ink: checked ? c.selText : c.sText

    Rectangle {
        anchors.fill: parent
        radius: button.c.square ? 0 : 6
        border.width: 1
        border.color: button.checked ? (button.c.mono ? button.t.cText : button.c.accent) : button.c.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: button.checked ? button.c.selBg : button.c.sBg }
            GradientStop { position: 1; color: button.checked ? button.c.selBg : button.c.sBg2 }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (mouse.containsMouse && button.enabled ? button.c.hover : "transparent")
        }
        // Raised bevel in Unix Classic
        Item {
            visible: button.t.style === "unix" && !button.checked
            anchors.fill: parent; anchors.margins: 1
            Rectangle { width: parent.width; height: 1; color: button.t.bevelLight }
            Rectangle { width: 1; height: parent.height; color: button.t.bevelLight }
            Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: button.t.bevelDark }
            Rectangle { x: parent.width - 1; width: 1; height: parent.height; color: button.t.bevelDark }
        }
        Rectangle {   // keyboard focus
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
            size: 15
            lineWidth: 2.2
            path: button.icon
            color: button.ink
        }
        Text {
            visible: button.labelled
            anchors.verticalCenter: parent.verticalCenter
            text: button.text
            color: button.ink
            font.family: button.t.font; font.pixelSize: Theme.fs(12.5)
        }
        PathIcon {
            visible: button.menu
            anchors.verticalCenter: parent.verticalCenter
            size: 12
            lineWidth: 2.6
            path: "M6 9l6 6 6-6"
            color: button.ink
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        onClicked: button.clicked()
    }
    Glass {
        id: tipCard
        kind: "menu"
        readonly property bool showing: mouse.containsMouse && tipTimer.done
        readonly property string words: {
            if (!showing) return ""
            const w = button.Window.window
            const own = button.command !== "" && w && typeof w.tipOf === "function" ? w.tipOf(button.command) : ""
            return own !== "" ? own : (button.labelled ? "" : button.tip)
        }
        visible: showing && words !== ""
        z: 50
        x: (parent.width - width) / 2; y: parent.height + 8
        width: tipText.implicitWidth + 16; height: tipText.implicitHeight + 8
        Text {
            id: tipText
            anchors.centerIn: parent
            text: tipCard.words
            color: button.t.text; font.family: button.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Timer {
        id: tipTimer
        property bool done: false
        interval: 600
        running: mouse.containsMouse
        onRunningChanged: if (!running) done = false
        onTriggered: done = true
    }
}
