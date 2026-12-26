import QtQuick
import Zirah.Ui
import Zirah.Shell

// The top bar's » menu on narrow screens: the items that didn't fit. Some
// status items move here at the bar's tightest level (barmodel.js), and the
// bar's own items too when even that has no room (TopBar.movedOff): each does
// here what it does on the bar.
Item {
    id: panel
    readonly property var t: Theme.t
    // The level-3 bar, only for its list of what moved here
    StatusArea { id: narrow; level: 3; measureOnly: true; visible: false }
    readonly property var built: narrow.built
    readonly property var moved: BarItems.movedOff
    width: 320
    height: col.implicitHeight + 20

    function act(action) {
        if (action === "activity") Shell.openTaskManager()
        else if (action === "network") Security.openNetworkMonitor()
        else if (action === "power") Shell.togglePanel("power")
        else if (action === "sharing") Shell.openSettingsPage("sharing")
        else if (action === "screenshared") Shell.togglePanel("screenshared")
        else if (action === "updates") Shell.openSettingsPage("updates")
        else Shell.togglePanel(action)
    }
    // One of the bar's own items, as its button on the bar does (BarSlot.qml)
    function run(id) {
        if (BarItems.isPlugin(id)) { Plugins.menuFor = id; Shell.togglePanel("pluginmenu"); return }
        if (id === "dnd") { Notifications.doNotDisturb = !Notifications.doNotDisturb; return }
        if (id === "flag") { Shell.togglePanel("typing"); return }
        if (id === "professor" && !Guide.wantsFace) { Shell.togglePanel("professor"); return }
        Shell.closePanels()
        if (id === "professor") Guide.faceClicked()
        else if (id === "over" || id === "spaces") Shell.toggleOverview()
        else if (id === "shot") Shell.inputAction("screenshot-bar")
        else if (id === "clip") Shell.openClipboard()
        else if (id === "emoji") Shell.openEmoji()
        else if (id === "search") Shell.inputAction("search")
        else if (id === "desk") Shell.inputAction("desktop")
    }

    Column {
        id: col
        x: 6; y: 10
        width: parent.width - 12
        Text { leftPadding: 8; bottomPadding: 6; text: qsTr("Moved here on this narrow screen"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
        Repeater {
            model: panel.built.overflow
            delegate: Item {
                required property var modelData
                width: col.width; height: 34
                Rectangle { anchors.fill: parent; radius: panel.t.popRadius > 0 ? 6 : 0; color: rowMouse.containsMouse ? panel.t.hover : "transparent" }
                Row {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    BarIcon { visible: modelData.parts.length > 0; parts: modelData.parts; size: 18; anchors.verticalCenter: parent.verticalCenter }
                    Row {
                        visible: (modelData.bars || []).length > 0
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Repeater {
                            model: modelData.bars || []
                            delegate: Rectangle {
                                required property var modelData
                                width: 4; height: 16; radius: panel.t.popRadius > 0 ? 2 : 0
                                color: Qt.alpha(panel.t.text, 0.15); clip: true
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Math.max(2, Math.round(16 * modelData.v / 100)); color: modelData.c }
                            }
                        }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; width: col.width - 52; elide: Text.ElideRight
                           text: modelData.text; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
                }
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.act(modelData.action) }
            }
        }
        Repeater {
            model: panel.moved
            delegate: Item {
                id: own
                required property var modelData
                readonly property var plugin: BarItems.isPlugin(modelData) ? (Plugins.items[modelData] || null) : null
                // Do Not Disturb on: lit, as its button on the bar is
                readonly property bool lit: modelData === "dnd" && Notifications.doNotDisturb
                width: col.width; height: 34
                Rectangle { anchors.fill: parent; radius: panel.t.popRadius > 0 ? 6 : 0
                            color: ownMouse.containsMouse ? panel.t.hover : own.lit ? panel.t.press : "transparent" }
                MouseArea { id: ownMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.run(own.modelData) }
                Row {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 18; lineWidth: 1.9; color: panel.t.text
                        path: own.plugin ? BarItems.symbolPath(own.plugin.symbol) : BarItems.iconOf(own.modelData)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: col.width - 52 - (dots.visible ? dots.width + 8 : 0); elide: Text.ElideRight
                        // (a widget with its words, as on the bar)
                        text: own.plugin && own.plugin.text !== "" ? own.plugin.from + " · " + own.plugin.text : BarItems.name(own.modelData)
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                // Workspaces: a dot for each, the one in use filled; a click goes there
                Row {
                    id: dots
                    visible: own.modelData === "spaces"
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Repeater {
                        model: dots.visible ? Math.max(1, Shell.workspaceCount) : 0
                        delegate: Item {
                            required property int index
                            width: 14; height: 22
                            readonly property bool here: Shell.workspace === index
                            Rectangle {
                                anchors.centerIn: parent
                                width: here ? 9 : 7; height: width
                                radius: panel.t.popRadius > 0 ? width / 2 : 1
                                color: here ? panel.t.text : "transparent"
                                border.width: 1.5; border.color: panel.t.text
                            }
                            MouseArea { id: dotMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.closePanels(); Shell.setWorkspace(index) } }
                            HoverTip { target: dotMouse; hovered: dotMouse.containsMouse; text: qsTr("Workspace %1").arg(index + 1) }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Workspace %1").arg(index + 1)
                        }
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: BarItems.name(own.modelData)
            }
        }
        Rectangle { width: col.width - 16; x: 8; height: 1; color: panel.t.divider; visible: panel.built.overflow.length > 0 || panel.moved.length > 0 }
        Item {
            width: col.width; height: 32
            Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Top bar settings…"); color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
            MouseArea { anchors.fill: parent; onClicked: Shell.openSettingsPage("appearance/topbar") }
        }
    }
}
