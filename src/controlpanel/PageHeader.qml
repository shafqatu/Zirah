import QtQuick
import Zirah.Ui
import Zirah.App

// The top of a page: its tile, its name and what it's for.
Item {
    id: header
    property var item: null
    // A page's own buttons at the right (a page sets headerTools: Software's Open Zirah Store)
    property Component tools: null
    readonly property var c: Theme.c
    implicitHeight: Math.max(44, texts.implicitHeight)
    Tile { id: tile; item: header.item; size: 44; anchors.verticalCenter: parent.verticalCenter }
    Column {
        id: texts
        anchors.left: tile.right; anchors.leftMargin: 14
        anchors.right: toolsLoader.left; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        // A page inside another one: the way back (Notifications › The professor's weekly report)
        Text {
            id: crumb
            visible: !!(header.item && header.item.crumb)
            text: visible ? header.item.crumb : ""
            color: crumbMouse.containsMouse || activeFocus ? header.c.accent : header.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            font.underline: activeFocus || (header.c.mono && crumbMouse.containsMouse)
            activeFocusOnTab: visible
            Accessible.role: Accessible.Link
            Accessible.name: text
            Accessible.onPressAction: header.item.back()
            Keys.onReturnPressed: header.item.back()
            Keys.onSpacePressed: header.item.back()
            MouseArea { id: crumbMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: header.item.back() }
        }
        Text {
            width: parent.width
            text: header.item ? header.item.label : ""
            wrapMode: Text.Wrap
            color: header.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: header.item ? header.item.long : ""
            wrapMode: Text.Wrap
            color: header.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    Loader {
        id: toolsLoader
        anchors.right: help.left; anchors.rightMargin: item ? 10 : 0
        anchors.verticalCenter: parent.verticalCenter
        width: item ? item.implicitWidth : 0
        sourceComponent: header.tools
    }
    // Zirah Help about this page, as F1 opens it
    Rectangle {
        id: help
        visible: header.item !== null
        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        width: 32; height: 32; radius: header.c.square ? 0 : 16
        color: helpMouse.pressed ? Theme.t.press : helpMouse.containsMouse ? header.c.hover : "transparent"
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus ? header.c.accent : header.c.sBorder
        activeFocusOnTab: true
        function open() { Appearance.openHelp("page:" + header.item.id) }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Help about this page")
        Accessible.onPressAction: open()
        Keys.onReturnPressed: open()
        Keys.onSpacePressed: open()
        Text { anchors.centerIn: parent; text: "?"; color: header.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        MouseArea { id: helpMouse; anchors.fill: parent; hoverEnabled: true; onClicked: help.open() }
        HoverTip { target: help; hovered: helpMouse.containsMouse; text: qsTr("Help about this page") + " (F1)" }
    }
}
