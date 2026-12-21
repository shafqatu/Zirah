import QtQuick
import Zirah.Ui

// A button that shows the current choice and opens a menu of the others.
// options: [{ value, label }]; menu: the window's ContextMenu.
Item {
    id: dd
    property var options: []
    property var current
    property string text: labelFor(current)
    property ContextMenu menu: null
    property bool enabled: true
    property real fontSize: 13           // real: pages ask for 12.5 (an int refused it, and the page failed to load)
    property bool awaiting: false
    signal picked(var value)
    signal clicked()                      // when there is no menu: the page shows its own picker
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    implicitWidth: 220
    implicitHeight: 30
    opacity: enabled ? 1 : 0.5
    Accessible.role: Accessible.ComboBox
    Accessible.name: text

    function labelFor(v) {
        for (let i = 0; i < options.length; ++i) if (options[i].value === v) return options[i].label
        return ""
    }
    function open() {
        if (!menu) { clicked(); return }
        const p = dd.mapToItem(menu, 0, dd.height + 2)
        menu.menuWidth = Math.max(dd.width, 180)
        awaiting = true
        menu.openAt(p.x, p.y, options.map((o, i) => ({ id: "dd:" + i, label: o.label, checked: o.value === dd.current, enabled: o.enabled !== false })), false)
    }
    Connections {
        target: dd.menu
        enabled: dd.awaiting
        function onChosen(id) {
            dd.awaiting = false
            if (id.startsWith("dd:")) dd.picked(dd.options[parseInt(id.slice(3))].value)
        }
        // (the menu closes before it reports the choice)
        function onClosed() { Qt.callLater(() => dd.awaiting = false) }
    }

    Rectangle {
        anchors.fill: parent
        radius: Math.min(dd.t.pRadius, 7)
        border.width: 1; border.color: dd.c.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: dd.c.sBg }
            GradientStop { position: 1; color: dd.c.sBg2 }
        }
        Rectangle { anchors.fill: parent; radius: parent.radius; color: mouse.containsMouse ? dd.c.hover : "transparent" }
    }
    Text {
        x: 10
        width: parent.width - 34
        anchors.verticalCenter: parent.verticalCenter
        text: dd.text
        elide: Text.ElideRight
        color: dd.c.sText
        font.family: dd.t.font; font.pixelSize: Theme.fs(dd.fontSize)
    }
    PathIcon {
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        size: 12; lineWidth: 2.4
        path: "M6 9l6 6l6-6"
        color: dd.c.sText
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: dd.enabled; onClicked: dd.open() }
}
