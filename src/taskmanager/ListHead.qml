import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// A list's column header: every one sorts, a second click turns the order
// round; the lit one and its arrow show the sort.
Item {
    id: head
    property string label: ""
    property string key: ""
    property bool numeric: true        // numbers sit on the right
    property bool on: false
    property bool up: false
    property string tip: ""
    property bool sortable: true
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    height: 30
    activeFocusOnTab: sortable
    Accessible.role: Accessible.ColumnHeader
    Accessible.name: label
    Keys.onReturnPressed: if (sortable) clicked()
    Keys.onSpacePressed: if (sortable) clicked()

    Rectangle {
        anchors.fill: parent; anchors.topMargin: 2; anchors.bottomMargin: 2
        radius: head.c.square ? 0 : 4
        color: head.on ? head.tok.headOn : (mouse.containsMouse && head.sortable ? head.c.hover : "transparent")
        border.width: head.activeFocus ? 1 : 0
        border.color: head.c.accent
    }
    Row {
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: head.numeric ? parent.right : undefined
        anchors.left: head.numeric ? undefined : parent.left
        anchors.rightMargin: 5; anchors.leftMargin: 5
        spacing: 3
        layoutDirection: head.numeric ? Qt.RightToLeft : Qt.LeftToRight
        Text {
            id: word
            width: Math.min(implicitWidth, head.width - 10 - (arrow.visible ? 14 : 0))
            elide: Text.ElideRight
            text: head.label
            color: head.on ? head.tok.headOnInk : head.c.muted
            font.family: head.t.font; font.pixelSize: Theme.fs(11.5)
            font.weight: head.on ? Font.Bold : Font.DemiBold
        }
        PathIcon {
            id: arrow
            visible: head.on
            anchors.verticalCenter: parent.verticalCenter
            size: 11; lineWidth: 3
            path: head.up ? Tm.glyphs.chevU : Tm.glyphs.chevD
            color: word.color
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: head.sortable
        cursorShape: Qt.PointingHandCursor
        onClicked: head.clicked()
    }
    HoverTip { target: head; hovered: mouse.containsMouse; text: head.tip }
}
