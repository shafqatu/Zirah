import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// The Sort by menu: every order in one place (with Busiest first and Kind,
// which no column has), its direction, and Group by kind. The same orders
// are in View › Sort by.
Item {
    id: menu
    anchors.fill: parent
    visible: false
    z: 60
    property var items: []            // [{ key, label, note }]
    property string current: ""
    property bool up: false
    property bool grouped: true
    property string groupLabel: qsTr("Group by kind")
    property Item anchorItem: null
    property var dirWords: (key, up) => ""
    signal picked(string key)
    signal pickedUp(bool up)
    signal groupToggled()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)

    function open(item) {
        anchorItem = item
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false }

    MouseArea { anchors.fill: parent; onClicked: menu.close() }
    Glass {
        id: card
        kind: "menu"
        width: 286
        height: col.implicitHeight + 12
        x: {
            if (!menu.anchorItem) return 0
            const p = menu.anchorItem.mapToItem(menu, 0, 0)
            return Math.max(8, Math.min(menu.width - width - 8, p.x))
        }
        y: {
            if (!menu.anchorItem) return 0
            const p = menu.anchorItem.mapToItem(menu, 0, menu.anchorItem.height + 4)
            return Math.max(8, Math.min(menu.height - height - 8, p.y))
        }
        focus: true
        Keys.onEscapePressed: menu.close()
        Accessible.role: Accessible.PopupMenu
        Accessible.name: qsTr("Sort by")
        MouseArea { anchors.fill: parent }   // (clicks between the items stay in the menu)
        Column {
            id: col
            x: 6; y: 6
            width: parent.width - 12
            spacing: 1
            Text {
                leftPadding: 10; topPadding: 6; bottomPadding: 4
                text: qsTr("Sort by").toUpperCase()
                color: menu.c.muted
                font.family: menu.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6
            }
            Repeater {
                model: menu.items
                delegate: Rectangle {
                    id: item
                    required property var modelData
                    readonly property bool on: modelData.key === menu.current
                    width: col.width; height: 30
                    radius: menu.c.itemRadius
                    color: on ? (menu.c.mono ? menu.c.text : menu.tok.selRow) : (itemMouse.containsMouse ? menu.c.hover : "transparent")
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    PathIcon {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        visible: item.on
                        size: 14; lineWidth: 2.6
                        path: Tm.glyphs.check
                        color: menu.c.mono ? menu.tok.selInk : menu.c.text
                    }
                    Text {
                        id: itemLabel
                        x: 33; anchors.verticalCenter: parent.verticalCenter
                        text: item.modelData.label
                        color: item.on && menu.c.mono ? menu.tok.selInk : menu.c.text
                        font.family: menu.t.font; font.pixelSize: Theme.fs(13); font.weight: item.on ? Font.Bold : Font.Medium
                    }
                    Text {
                        anchors.left: itemLabel.right; anchors.leftMargin: 8
                        anchors.right: parent.right; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: item.modelData.note || ""
                        color: item.on && menu.c.mono ? menu.tok.selInk : menu.c.muted
                        font.family: menu.t.font; font.pixelSize: Theme.fs(11)
                    }
                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { menu.picked(item.modelData.key); menu.close() }
                    }
                }
            }
            Item {
                width: col.width; height: 11
                Rectangle { x: 6; y: 5; width: parent.width - 12; height: 1; color: menu.c.divider }
            }
            Row {
                x: 4
                width: col.width - 8
                spacing: 4
                Repeater {
                    model: [false, true]
                    delegate: Rectangle {
                        id: dir
                        required property bool modelData
                        readonly property bool on: modelData === menu.up
                        readonly property var info: Tm.tone("info", menu.t, menu.c)
                        width: (parent.width - 4) / 2; height: 28
                        radius: menu.c.segRadius
                        color: on ? (menu.c.mono ? menu.c.text : info.soft) : (dirMouse.containsMouse ? menu.c.hover : "transparent")
                        border.width: 1
                        border.color: on ? (menu.c.mono ? menu.c.text : info.line) : menu.c.divider
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: dirText.text
                        Accessible.checked: on
                        Row {
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                size: 12; lineWidth: 2.6
                                path: dir.modelData ? Tm.glyphs.arrowUp : Tm.glyphs.arrowDown
                                color: dirText.color
                            }
                            Text {
                                id: dirText
                                text: menu.dirWords(menu.current, dir.modelData)
                                color: dir.on ? (menu.c.mono ? menu.tok.selInk : dir.info.ink) : menu.c.muted
                                font.family: menu.t.font; font.pixelSize: Theme.fs(12); font.weight: dir.on ? Font.Bold : Font.Medium
                            }
                        }
                        MouseArea { id: dirMouse; anchors.fill: parent; hoverEnabled: true; onClicked: menu.pickedUp(dir.modelData) }
                    }
                }
            }
            Item { width: 1; height: 2 }
            Item {
                width: col.width; height: 34
                Accessible.role: Accessible.CheckBox
                Accessible.name: menu.groupLabel
                Accessible.checked: menu.grouped
                Text {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    text: menu.groupLabel
                    color: menu.c.text
                    font.family: menu.t.font; font.pixelSize: Theme.fs(13)
                }
                Toggle {
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    checked: menu.grouped
                    name: menu.groupLabel
                    onToggled: menu.groupToggled()
                }
                MouseArea { anchors.fill: parent; anchors.rightMargin: 56; onClicked: menu.groupToggled() }
            }
            Text {
                width: col.width
                leftPadding: 10; rightPadding: 10; bottomPadding: 6
                wrapMode: Text.WordWrap
                text: qsTr("Column headers sort too: click one, click again to reverse.")
                color: menu.c.muted
                font.family: menu.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
            }
        }
    }
}
