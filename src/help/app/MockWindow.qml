import QtQuick
import Zirah.Ui

// A window in Help's pictures: the theme's frame, buttons and title, drawn
// only (nothing in it can be pressed, or is read out).
Item {
    id: win
    property string title: ""
    property var tools: []              // [{ text, button }] under the title; button false = a plain name
    property var search: null           // words in a field at the right of the tools, null for none
    property int marked: -1             // which of the tools
    property bool searchMarked: false
    signal mark(Item item)
    default property alias content: inside.data
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    Rectangle { x: 0; y: 5; width: parent.width; height: parent.height; radius: win.t.appRadius; color: win.t.shadow; opacity: win.t.hardShadow ? 0 : 0.7 }
    Rectangle { visible: win.t.hardShadow; x: 3; y: 3; width: parent.width; height: parent.height; color: win.t.shadow }
    Rectangle {
        anchors.fill: parent
        radius: win.t.appRadius
        color: win.t.cSolid
        border.width: 1; border.color: win.t.winOutline
    }
    Item {
        id: titleRow
        x: 1; y: 1; width: parent.width - 2; height: 33
        clip: true
        Rectangle {
            width: parent.width; height: parent.height + win.t.appRadius; radius: win.t.appRadius
            gradient: Gradient {
                GradientStop { position: 0; color: win.t.titleClear ? win.t.winSolid : win.t.toolGrad.length === 2 ? win.t.toolGrad[0] : win.t.toolBg }
                GradientStop { position: 1; color: win.t.titleClear ? win.t.winSolid : win.t.toolGrad.length === 2 ? win.t.toolGrad[1] : win.t.toolBg }
            }
        }
        Row {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            spacing: win.t.wbGap
            Repeater {
                model: 3
                Rectangle {
                    width: win.t.wbSize; height: width
                    radius: win.t.wbShape === "circle" ? width / 2 : win.t.wbShape === "rounded" ? win.t.wbRadius : 0
                    color: win.t.wbFill[win.t.wbKind === "radial" ? 1 : 0]
                    border.width: win.t.wbBorder !== "" ? 1 : 0; border.color: win.t.wbBorder !== "" ? win.t.wbBorder : "transparent"
                }
            }
        }
        Text {
            anchors.centerIn: parent
            text: win.title
            color: win.t.titleClear ? win.t.winText : win.t.toolText
            font.family: win.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
    }
    Item {
        id: toolRow
        visible: win.tools.length > 0 || win.search !== null
        x: 1; y: 34; width: parent.width - 2; height: visible ? 46 : 0
        clip: true
        Row {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Repeater {
                model: win.tools
                Rectangle {
                    id: tool
                    required property var modelData
                    required property int index
                    readonly property bool button: modelData.button !== false
                    width: name.implicitWidth + (button ? 22 : 4); height: 30
                    radius: win.c.square ? 0 : Math.min(7, win.t.pRadius)
                    color: button ? win.c.sBg : "transparent"
                    border.width: button ? 1 : 0; border.color: win.c.sBorder
                    Text { id: name; anchors.centerIn: parent; text: tool.modelData.text; color: tool.button ? win.c.sText : win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Component.onCompleted: if (index === win.marked) win.mark(tool)
                }
            }
        }
        Rectangle {
            id: field
            visible: win.search !== null
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            width: 170; height: 30
            radius: win.c.fieldRadius
            color: win.c.fieldBg; border.width: 1; border.color: win.c.fieldBorder
            PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: win.c.muted; path: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0-13 M15.5 15.5L20 20" }
            Text { x: 30; width: parent.width - 36; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: win.search || ""; color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
            Component.onCompleted: if (win.searchMarked) win.mark(field)
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
    }
    Item { id: inside; x: 1; y: 34 + toolRow.height; width: parent.width - 2; height: parent.height - y - 1; clip: true }
}
