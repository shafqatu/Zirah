import QtQuick
import Zirah.Ui

// The menu button beside the window buttons (TitleBar's `commands`): the
// app's own small icon and the top bar's down arrow. It opens the window's
// menu card (CommandList.qml); F10 does the same.
Rectangle {
    id: button
    property var commands: null            // the window's CommandList
    // The arrow's colour: the title bar's (TitleBar sets the top bar's while it shares its row)
    property color ink: t.toolText
    readonly property bool open: !!commands && commands.shown
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool strong: t.appRadius === 0 || t.style === "gel"
    width: 38; height: 26   // (the window row's controls: TitleBar.controlHeight)
    radius: t.appRadius > 0 ? 6 : 0
    color: open ? (strong ? t.cSelBg : c.hover) : (mouse.containsMouse ? c.hover : "transparent")
    border.width: t.bevel || t.style === "mono" || open || mouse.containsMouse ? 1 : 0
    border.color: t.style === "mono" ? t.text : c.segBorder !== undefined && Qt.color(c.segBorder).a > 0 ? c.segBorder : c.divider
    Accessible.role: Accessible.ButtonMenu
    Accessible.name: qsTr("Menus")
    Accessible.description: commands && commands.menuKey ? "F10" : ""

    AppIcon {
        x: 5; anchors.verticalCenter: parent.verticalCenter
        size: 16
        radius: 4
        appId: button.commands ? button.commands.appId : ""
        icon: appId
    }
    PathIcon {
        x: 25; anchors.verticalCenter: parent.verticalCenter
        size: 10; lineWidth: 3
        path: "M5 9l7 7 7-7"
        color: button.open && button.strong ? button.t.cSelText : button.ink
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: { tip.shown = false; if (button.commands) button.commands.toggle(button, false) }
        onEntered: tipTimer.restart()
        onExited: { tipTimer.stop(); tip.shown = false }
    }
    // Its name after a short hover, below it (on the window's top layer, over the page)
    Timer { id: tipTimer; interval: 700; onTriggered: if (!button.open) tip.place() }
    Rectangle {
        id: tip
        property bool shown: false
        function place() {
            const p = button.mapToItem(parent, (button.width - width) / 2, button.height + 6)
            x = Math.max(4, Math.min(p.x, parent.width - width - 4)); y = p.y
            shown = true
        }
        parent: button.Window.window ? button.Window.window.contentItem : button
        visible: shown && mouse.containsMouse && !button.open
        z: 1000
        width: tipText.implicitWidth + 16; height: 22
        radius: button.t.popRadius > 0 ? 5 : 0
        color: button.t.popSolid; border.width: 1; border.color: button.t.popBorder
        Text {
            id: tipText
            anchors.centerIn: parent
            text: button.commands && button.commands.menuKey ? qsTr("Menus (F10)") : qsTr("Menus")
            color: button.t.text
            font.family: button.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
