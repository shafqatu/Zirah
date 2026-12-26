import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The sidebar down the window's left: the board's Pages, or the Shapes
// library, one tab at a time (the toolbar's Pages and Shapes buttons, or
// the tabs here, pick which).
Rectangle {
    id: side
    property string tab: "pages"
    property Board board
    property BoardCanvas canvas
    property Item boardItem               // the item the canvas fills, for dropping shapes
    property bool editable: true
    readonly property alias pages: pagesPanel
    readonly property alias shapes: shapesLib
    signal pickTab(string tab)
    signal pick(int key)
    signal add(int index)
    signal menuAsked(int key, real x, real y)
    width: tab === "shapes" ? 292 : 188
    color: Theme.t.cBg

    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Tokens.line; z: 2 }

    // The tabs
    Row {
        id: tabs
        x: 8; y: 8
        width: parent.width - 17
        height: 30
        Repeater {
            model: [{ id: "pages", name: qsTr("Pages"), key: "" }, { id: "shapes", name: qsTr("Shapes"), key: "S" }]
            delegate: Item {
                id: tabItem
                required property var modelData
                readonly property bool on: side.tab === modelData.id
                objectName: "sideTab-" + modelData.id
                width: tabs.width / 2; height: tabs.height
                activeFocusOnTab: true
                Keys.onSpacePressed: side.pickTab(modelData.id)
                Keys.onReturnPressed: side.pickTab(modelData.id)
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.name
                Accessible.checked: on
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.btnRadius
                    color: tabItem.on ? Tokens.toolOnBg : (tabMouse.containsMouse ? Tokens.hover : "transparent")
                    border.width: tabItem.activeFocus ? 2 : 0
                    border.color: Tokens.hi
                }
                Text {
                    anchors.centerIn: parent
                    text: tabItem.modelData.name
                    color: tabItem.on ? Tokens.toolOnFg : Tokens.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: tabItem.on ? Font.DemiBold : Font.Normal
                }
                MouseArea {
                    id: tabMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: side.pickTab(tabItem.modelData.id)
                }
                // (a tab with a key names it)
                HoverTip { target: tabItem; hovered: tabMouse.containsMouse && tabItem.modelData.key !== ""; text: tabItem.modelData.name + " (" + tabItem.modelData.key + ")" }
            }
        }
    }

    PagesPanel {
        id: pagesPanel
        objectName: "pagesPanel"
        anchors.top: tabs.bottom; anchors.topMargin: 4
        anchors.bottom: parent.bottom
        width: parent.width
        visible: side.tab === "pages"
        titled: false
        board: side.board
        editable: side.editable
        onPick: (key) => side.pick(key)
        onAdd: (index) => side.add(index)
        onMenuAsked: (key, x, y) => side.menuAsked(key, x + pagesPanel.x, y + pagesPanel.y)
    }

    ShapesLibrary {
        id: shapesLib
        anchors.top: tabs.bottom; anchors.topMargin: 10
        anchors.bottom: parent.bottom
        width: parent.width - 1
        visible: side.tab === "shapes"
        canvas: side.canvas
        board: side.boardItem
    }
}
