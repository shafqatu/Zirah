import QtQuick
import Zirah.Ui

// The capture bar's drop-ups (Timer, Options, what to record): rows with a
// check mark, headings and lines between groups. Rows that switch something
// on or off leave the menu open, so several can be set in one go; choosing
// one of a group (a timer, a folder) closes it.
// rows: [{ id, label, checked, heading?, separator?, keepOpen? }]
Item {
    id: menu
    property var rows: []
    property int menuWidth: 248
    signal chosen(string id)
    readonly property var t: Theme.t
    width: menuWidth
    height: col.implicitHeight + 12
    visible: false

    function close() { visible = false }

    Glass {
        anchors.fill: parent
        kind: "menu"
        fill: Look.panel
        radius: Look.square ? 0 : 8
    }
    // Clicks on the menu's own background do nothing (and don't reach the screen below)
    MouseArea { anchors.fill: parent; hoverEnabled: true }

    Column {
        id: col
        x: 6; y: 6
        width: menu.width - 12
        Repeater {
            model: menu.rows
            delegate: Item {
                id: row
                required property var modelData
                width: col.width
                height: modelData.separator ? 9 : (modelData.heading ? 24 : 28)
                Rectangle {
                    visible: !!row.modelData.separator
                    anchors.verticalCenter: parent.verticalCenter
                    x: 4; width: parent.width - 8; height: 1
                    color: menu.t.divider
                }
                Rectangle {
                    visible: !row.modelData.separator && !row.modelData.heading
                    anchors.fill: parent
                    radius: Look.square ? 0 : 5
                    color: rowMouse.containsMouse ? menu.t.hover : "transparent"
                }
                PathIcon {
                    visible: !!row.modelData.checked && !row.modelData.heading && !row.modelData.separator
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14; lineWidth: 2.6
                    path: "M5 12l5 5l9-10"
                    color: menu.t.text
                }
                Text {
                    visible: !row.modelData.separator
                    x: row.modelData.heading ? 8 : 30
                    width: parent.width - x - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.label || ""
                    elide: Text.ElideRight
                    color: row.modelData.heading ? menu.t.muted : menu.t.text
                    font.family: menu.t.font
                    font.pixelSize: Theme.fs(row.modelData.heading ? 11.5 : 12.5)
                    font.weight: row.modelData.heading ? Font.DemiBold : Font.Normal
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !row.modelData.separator && !row.modelData.heading
                    onClicked: {
                        if (!row.modelData.keepOpen) menu.close()
                        menu.chosen(row.modelData.id)
                    }
                }
            }
        }
    }
}
