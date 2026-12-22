import QtQuick
import Zirah.Ui
import Zirah.Files

// Tabs: several folders in one window, under the toolbar once there are two.
// Each keeps its own folder and history. Files dropped on a tab go into its
// folder. Ctrl+T opens one, Ctrl+W closes it, Ctrl+Tab goes to the next.
Item {
    id: bar
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    height: visible ? 38 : 0

    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }

    Row {
        id: tabsRow
        x: 10; anchors.bottom: parent.bottom
        height: 32
        spacing: 4
        readonly property real each: Math.min(220, (bar.width - 20 - plus.width - 8 - spacing * (bar.host.tabs.length - 1)) / Math.max(1, bar.host.tabs.length))
        Repeater {
            model: bar.host.tabs
            delegate: Rectangle {
                id: tab
                required property var modelData
                required property int index
                readonly property bool on: bar.host.tab === index
                readonly property string title: on ? bar.host.folderTitle : (modelData.title || "")
                readonly property string path: on ? bar.host.folderPath : (modelData.state ? modelData.state.path : "")
                width: tabsRow.each; height: 32
                radius: bar.square ? 0 : 8
                // a tab joins the folder below it
                color: tabDrop.ok ? (bar.mono ? bar.t.cHover : Qt.rgba(Qt.color(bar.t.accent).r, Qt.color(bar.t.accent).g, Qt.color(bar.t.accent).b, 0.16))
                     : on ? (bar.mono ? "transparent" : (bar.t.dark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)))
                     : tabMouse.containsMouse ? (bar.t.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03)) : "transparent"
                border.width: bar.mono && on ? 1 : 0
                border.color: bar.t.cText
                Rectangle {   // the open tab's mark
                    visible: tab.on && !bar.mono
                    anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width - 20; height: 2; radius: 1
                    color: bar.t.accent
                }
                Accessible.role: Accessible.PageTab
                Accessible.name: title
                Accessible.selected: on
                PathIcon {
                    id: tabGlyph
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    size: 14; lineWidth: 1.9
                    path: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
                    color: tab.on ? (bar.mono ? bar.t.cText : bar.t.accent) : bar.c.muted
                }
                Text {
                    anchors.left: tabGlyph.right; anchors.leftMargin: 7
                    anchors.right: close.left; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideMiddle
                    text: tab.title
                    color: tab.on ? bar.c.text : bar.c.muted
                    font.family: bar.t.font; font.pixelSize: Theme.fs(12.5); font.weight: tab.on ? Font.DemiBold : Font.Normal
                }
                MouseArea {
                    id: tabMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                    onClicked: (e) => { if (e.button === Qt.MiddleButton) bar.host.closeTab(tab.index); else bar.host.switchTab(tab.index) }
                }
                Rectangle {
                    id: close
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    width: 20; height: 20; radius: bar.square ? 0 : 10
                    visible: tab.on || tabMouse.containsMouse || closeMouse.containsMouse
                    color: closeMouse.containsMouse ? bar.t.hover : "transparent"
                    PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 2.4; path: "M6.5 6.5l11 11 M17.5 6.5l-11 11"; color: bar.c.muted }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: bar.host.closeTab(tab.index) }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close tab %1").arg(tab.title)
                    // (the open tab's: File › Close Tab, with its keys)
                    HoverTip { target: close; hovered: closeMouse.containsMouse; command: tab.on ? "close" : ""; text: qsTr("Close Tab") }
                }
                DropArea {
                    id: tabDrop
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    property bool ok: false
                    onEntered: (drag) => { ok = tab.path.startsWith("/") && FileOps.canTransfer(FileOps.localPaths(drag.urls), tab.path); if (!ok) drag.accepted = false }
                    onExited: ok = false
                    onDropped: (drop) => { ok = false; if (bar.host.dropInto(drop.urls, tab.path)) drop.accept(Qt.MoveAction) }
                }
            }
        }
    }
    ToolButton {
        id: plus
        anchors.left: tabsRow.right; anchors.leftMargin: 6
        anchors.verticalCenter: tabsRow.verticalCenter
        width: 28; height: 28; iconSize: 14
        icon: "M12 5v14 M5 12h14"
        label: qsTr("New Tab")
        command: "newTab"
        onClicked: bar.host.run("newTab")
    }
}
