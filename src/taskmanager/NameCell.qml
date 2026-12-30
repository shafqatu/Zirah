import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// A row's name cell: its picture, its name (what the search found in it
// marked) and the line under it; when the search found it another way, a tag
// says how ("what it does", "its programs").
Item {
    id: cell
    property string rowName: ""
    property string rowSub: ""
    property string appId: ""
    property string iconName: ""
    property string picture: ""
    property string glyph: ""
    property string hit: ""            // what, programs: found not by its name
    property int hitStart: -1
    property int hitLength: 0
    property string quote: ""          // what it does, quoted, after the tag
    property bool picked: false
    property bool mono: false          // the line under it is a unit's name
    property int iconSize: 22
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property bool inked: picked && c.mono

    Rectangle { anchors.fill: parent; visible: cell.inked; color: cell.c.text }
    RowIcon {
        id: pic
        x: 8; anchors.verticalCenter: parent.verticalCenter
        size: cell.iconSize
        appId: cell.appId; iconName: cell.iconName; picture: cell.picture; glyph: cell.glyph
    }
    Column {
        anchors.left: pic.right; anchors.leftMargin: 8
        anchors.right: parent.right; anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        Item {
            width: parent.width; height: nameText.implicitHeight
            TextMetrics { id: before; font: nameText.font; text: cell.hitStart > 0 ? cell.rowName.slice(0, cell.hitStart) : "" }
            TextMetrics { id: found; font: nameText.font; text: cell.hitStart >= 0 ? cell.rowName.substr(cell.hitStart, cell.hitLength) : "" }
            Rectangle {   // the search's words, marked
                visible: cell.hitStart >= 0 && cell.hitLength > 0
                x: (cell.hitStart > 0 ? before.advanceWidth : 0) - 1
                width: Math.min(found.advanceWidth + 2, parent.width - x); height: parent.height
                radius: cell.c.square ? 0 : 2
                color: cell.tok.hitBg
            }
            Text {
                id: nameText
                width: parent.width
                elide: Text.ElideRight
                text: cell.rowName
                color: cell.inked ? cell.tok.selInk : cell.c.text
                font.family: cell.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
        }
        Row {
            width: parent.width
            spacing: 6
            Text {
                id: subText
                width: Math.min(implicitWidth, parent.width - (tag.visible ? tag.width + 6 : 0) - (quoteText.visible ? 60 : 0))
                elide: Text.ElideRight
                text: cell.rowSub
                visible: text !== ""
                color: cell.inked ? cell.tok.selInk : cell.c.muted
                font.family: cell.mono ? cell.t.monoFont || "monospace" : cell.t.font
                font.pixelSize: Theme.fs(11)
            }
            Rectangle {
                id: tag
                visible: cell.hit !== ""
                anchors.verticalCenter: parent.verticalCenter
                width: tagText.implicitWidth + 10; height: 15
                radius: cell.c.square ? 0 : 3
                color: cell.tok.hitBg
                Text {
                    id: tagText
                    anchors.centerIn: parent
                    text: cell.hit === "what" ? qsTr("what it does") : qsTr("its programs")
                    color: cell.tok.hitInk
                    font.family: cell.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
                }
            }
            Text {
                id: quoteText
                visible: cell.quote !== ""
                width: Math.max(0, parent.width - subText.width - tag.width - 12)
                elide: Text.ElideRight
                text: cell.quote
                color: cell.c.muted
                font.family: cell.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
