import QtQuick
import Zirah.Ui

// The classic menu bar: File, Edit, View. Pressing a title opens its menu;
// while one is open, moving across the titles switches menus, and Left/Right
// do the same from the keyboard. In Notes it's in the window's title bar,
// beside the window buttons (inHeader, 0.9.7 "Window headroom"): as high as
// the bar, in its colour (ink), no line under it.
Item {
    id: bar
    required property ContextMenu menu
    property var menus: []                 // [{ title, entries: function() -> list }]
    property int openIndex: -1
    property bool inHeader: false
    property color ink: c.text
    signal chosen(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool strong: t.appRadius === 0 || t.style === "gel"
    height: 34
    implicitWidth: titleRow.width + 16

    function open(i, fromKeyboard) {
        const item = titles.itemAt(i)
        if (!item) return
        openIndex = i
        // (the window's place, as openAt takes it: in Urdu or Pashto the window
        // is turned round, and the menu opens under its own title there too)
        const p = item.mapToItem(null, 0, item.height)
        menu.openAt(p.x, p.y + 1, menus[i].entries(), fromKeyboard)
    }

    // On the page's panel, under its top edge: no band of its own, a line under it
    Rectangle { visible: !bar.inHeader; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }

    Row {
        id: titleRow
        x: bar.inHeader ? 0 : 8; y: bar.inHeader ? Math.round((parent.height - height) / 2) : 4
        height: bar.inHeader ? Math.min(26, parent.height - 8) : parent.height - 9
        Repeater {
            id: titles
            model: bar.menus
            delegate: Rectangle {
                id: title
                required property var modelData
                required property int index
                readonly property bool lit: bar.openIndex === index && bar.menu.visible
                width: label.implicitWidth + 22; height: parent.height
                radius: bar.t.appRadius > 0 ? 6 : 0
                color: lit ? (bar.strong ? bar.t.cSelBg : bar.c.hover)
                           : (mouse.containsMouse ? (bar.inHeader ? Qt.alpha(bar.ink, 0.10) : bar.c.hover) : "transparent")
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.title
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: title.modelData.title
                    color: title.lit && bar.strong ? bar.t.cSelText : bar.ink
                    font.family: bar.t.font; font.pixelSize: Theme.fs(13)
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: {
                        if (title.lit) bar.menu.close()
                        else bar.open(title.index, false)
                    }
                    onEntered: if (bar.menu.visible && bar.openIndex >= 0 && bar.openIndex !== title.index) bar.open(title.index, false)
                }
            }
        }
    }

    Connections {
        target: bar.menu
        function onSideways(step) {
            if (bar.openIndex < 0) return
            bar.open((bar.openIndex + step + bar.menus.length) % bar.menus.length, true)
        }
        function onClosed() { bar.openIndex = -1 }
    }
}
