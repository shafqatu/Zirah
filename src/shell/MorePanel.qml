import QtQuick
import Zirah.Ui
import Zirah.Shell

// The top bar's » menu on narrow screens: the items that didn't fit.
Item {
    id: panel
    readonly property var t: Theme.t
    // The level-3 bar, only for its list of what moved here
    StatusArea { id: narrow; level: 3; measureOnly: true; visible: false }
    readonly property var built: narrow.built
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
        Rectangle { width: col.width - 16; x: 8; height: 1; color: panel.t.divider; visible: panel.built.overflow.length > 0 }
        Item {
            width: col.width; height: 32
            Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Top bar settings…"); color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(13) }
            MouseArea { anchors.fill: parent; onClicked: Shell.openSettingsPage("appearance/topbar") }
        }
    }
}
