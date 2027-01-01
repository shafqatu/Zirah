import QtQuick
import Zirah.Ui

// Under a sidebar that floats over the page in a narrow window (Control
// Panel's way since 0.9.13, the other apps' since 0.9.14, so they fit a small
// screen at 150 %): a click anywhere else in the window puts it away and does
// nothing more, the title bar's buttons too; Esc puts it away; and under the
// sidebar lies its own solid colour with a menu's soft shadow, so the page
// doesn't show through it. Put it beside the sidebar's Panel, in the same
// parent, and give the Panel a z above this one's while it floats:
//
//   readonly property bool narrow: width < 1000
//   property bool sideOpen: false
//   onNarrowChanged: sideOpen = false
//   Panel { id: sidePanel; kind: "side"; visible: !win.narrow || win.sideOpen; z: win.narrow ? 61 : 0 … }
//   SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }
//
// (z 60 and 61: over the page and the title bar, under an app's sheets, cards and menus, 70 and up)
Item {
    id: shade
    required property Item panel
    property bool shown: false
    signal dismissed()
    visible: shown
    z: 60
    x: 0; y: 0
    width: parent ? parent.width : 0; height: parent ? parent.height : 0
    readonly property var t: Theme.t

    // The whole window, wherever this parent sits in it
    property point origin: Qt.point(0, 0)
    onShownChanged: if (shown) origin = mapFromItem(null, 0, 0)
    MouseArea {
        x: shade.origin.x; y: shade.origin.y
        width: shade.Window.width; height: shade.Window.height
        acceptedButtons: Qt.AllButtons
        onPressed: shade.dismissed()
        onWheel: (e) => e.accepted = true
    }
    Item {
        x: shade.panel.x; y: shade.panel.y
        width: shade.panel.width; height: shade.panel.height
        Repeater {
            model: shade.t.hardShadow ? 0 : 3
            delegate: Rectangle {
                required property int index
                x: -index; y: 2 + index * 2
                width: parent.width + 2 * index; height: parent.height + index
                radius: shade.t.panelRadius + index
                color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10 - index * 0.03)
            }
        }
        Rectangle { anchors.fill: parent; radius: shade.t.panelRadius; color: shade.t.sideSolid }
    }
    Shortcut {
        sequence: "Esc"
        enabled: shade.shown
        onActivated: shade.dismissed()
    }
}
