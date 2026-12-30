import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// "Sort by Busiest first ↓ ⌄": opens the Sort by menu (SortMenu.qml)
Rectangle {
    id: button
    property string name: ""
    property bool up: false
    property bool open: false
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    height: 30
    width: row.implicitWidth + 20
    radius: c.square ? 0 : t.pRadius
    color: open ? (c.mono ? c.bg : Tm.A(tok.acc, t.dark ? 0.22 : 0.1)) : (mouse.containsMouse ? Qt.tint(c.sBg, c.hover) : c.sBg)
    border.width: 1
    border.color: c.mono ? c.text : c.sBorder
    activeFocusOnTab: true
    Accessible.role: Accessible.ButtonMenu
    Accessible.name: qsTr("Sort by %1").arg(name)
    Keys.onReturnPressed: clicked()
    Keys.onSpacePressed: clicked()
    Rectangle {   // the classic looks' bevel
        visible: button.t.bevel === true
        anchors.fill: parent; anchors.margins: 1
        color: "transparent"; border.width: 1; border.color: button.t.bevelLight
    }
    Row {
        id: row
        x: 10; anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: Tm.glyphs.sort; color: button.c.sText }
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Sort by"); color: button.c.muted; font.family: button.t.font; font.pixelSize: Theme.fs(12.5) }
        Text { anchors.verticalCenter: parent.verticalCenter; text: button.name; color: button.c.sText; font.family: button.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: button.up ? Tm.glyphs.arrowUp : Tm.glyphs.arrowDown; color: button.c.sText }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 14; color: button.c.divider }
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: Tm.glyphs.chevD; color: button.c.sText }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: button.clicked() }
    HoverTip { target: button; hovered: mouse.containsMouse; text: qsTr("Every order, the direction and Group by kind") }
}
