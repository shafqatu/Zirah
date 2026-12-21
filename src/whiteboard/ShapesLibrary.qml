import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Shapes library (the sidebar's Shapes tab): basic shapes and flowcharts
// to logic, electronics and chip architecture, in folding sections, with a
// search ("nand3", "mux8", "cache"…). Click a shape to put it in the middle
// of the view, or drag it where it goes; Return in the search puts the best
// match. Shapes take the board's style; parts have pins that wires join.
Item {
    id: lib
    objectName: "shapesLibrary"
    property BoardCanvas canvas
    property Item board                  // the item the canvas fills, for dropping
    property string search: ""
    property var folded: ({})            // categories folded away (by name)
    // The shape being dragged: shown over the board where it would land
    property var dragging: null
    property point dropAt: Qt.point(-1, -1)

    readonly property bool sketchy: !canvas || canvas.defaults.style !== "normal"
    readonly property color ink: Tokens.mono ? Tokens.text : (Tokens.dark ? "#E2E8F0" : "#1E293B")
    readonly property var all: canvas ? canvas.shapeItems("") : []
    readonly property var found: canvas && search.trim() !== "" ? canvas.shapeItems(search) : []
    readonly property var sections: {
        const out = []
        const at = {}
        for (const it of all) {
            if (at[it.category] === undefined) {
                at[it.category] = out.length
                out.push({ name: it.category, items: [] })
            }
            out[at[it.category]].items.push(it)
        }
        return out
    }
    readonly property int columns: 4
    readonly property real tileW: Math.floor((width - 20 - (columns - 1) * 4) / columns)

    function focusSearch() {
        field.input.forceActiveFocus()
        field.input.selectAll()
    }
    function place(it, x, y) {
        if (!canvas) return
        canvas.addItem(it.id, x, y, it.settings || {})
        canvas.forceActiveFocus()
    }
    function fold(name) {
        const f = Object.assign({}, folded)
        f[name] = !f[name]
        folded = f
    }

    Field {
        id: field
        objectName: "shapeSearch"
        x: 10; y: 2
        width: parent.width - 20
        placeholder: qsTr("Search: nand3, mux8, cache…")
        name: qsTr("Search shapes")
        onEdited: lib.search = text
        onAccepted: if (lib.found.length) lib.place(lib.found[0], -1, -1)
    }

    Flickable {
        id: flick
        anchors.top: field.bottom; anchors.topMargin: 8
        anchors.bottom: parent.bottom
        width: parent.width
        contentHeight: col.implicitHeight + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: lib.dragging === null

        Column {
            id: col
            x: 10
            width: lib.width - 20
            spacing: 4

            // Search results, best first
            Grid {
                visible: lib.search.trim() !== ""
                columns: lib.columns
                spacing: 4
                Repeater {
                    model: lib.search.trim() !== "" ? lib.found : []
                    delegate: Tile { required property var modelData; item: modelData }
                }
            }
            Text {
                visible: lib.search.trim() !== "" && lib.found.length === 0
                width: parent.width
                topPadding: 12
                wrapMode: Text.Wrap
                text: qsTr("No shapes match “%1”.").arg(lib.search.trim())
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }

            // Everything, by category
            Repeater {
                model: lib.search.trim() === "" ? lib.sections : []
                delegate: Column {
                    id: section
                    required property var modelData
                    readonly property bool open: !lib.folded[modelData.name]
                    width: col.width
                    spacing: 4
                    Item {
                        width: parent.width; height: 30
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTranslate("Whiteboard", section.modelData.name)
                        Accessible.checkable: true
                        Accessible.checked: section.open
                        Rectangle {
                            anchors.fill: parent
                            radius: Tokens.btnRadius
                            color: headMouse.containsMouse ? Tokens.hover : "transparent"
                        }
                        PathIcon {
                            x: 4; anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2.6
                            path: Icons.icons.chevronRight
                            rotation: section.open ? 90 : 0
                            color: Tokens.muted
                        }
                        Text {
                            x: 22; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 60
                            elide: Text.ElideRight
                            text: qsTranslate("Whiteboard", section.modelData.name)
                            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            text: section.modelData.items.length
                            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                        MouseArea {
                            id: headMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: lib.fold(section.modelData.name)
                        }
                    }
                    Grid {
                        visible: section.open
                        columns: section.modelData.name === "Chip templates" ? 2 : lib.columns
                        spacing: 4
                        bottomPadding: 6
                        Repeater {
                            model: section.open ? section.modelData.items : []
                            delegate: Tile { required property var modelData; item: modelData }
                        }
                    }
                }
            }
        }
    }

    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: 1
        y: flick.y; height: flick.height
    }

    // One shape: its picture as it would be placed, its name under it
    component Tile: Item {
        id: tile
        property var item
        readonly property string itemId: item ? item.id : ""
        readonly property string label: item ? qsTranslate("Whiteboard", item.name) : ""
        readonly property bool whole: item ? item.template === true : false     // a chip template: wider
        width: whole ? lib.tileW * 2 + 4 : lib.tileW
        height: whole ? lib.tileW * 1.5 + 14 : lib.tileW + 14
        Accessible.role: Accessible.Button
        Accessible.name: label
        Rectangle {
            anchors.fill: parent
            radius: Tokens.square ? 0 : 7
            color: tileMouse.containsMouse ? Tokens.hover : "transparent"
            border.width: tileMouse.containsMouse ? 1 : 0
            border.color: Tokens.line
        }
        BoardThumb {
            x: 3; y: 3
            width: parent.width - 6; height: parent.height - 20
            paper: false
            padding: 3
            maxScale: 0.62
            item: tile.whole ? "" : tile.itemId
            templateName: tile.whole ? tile.itemId : ""
            itemSettings: tile.item ? tile.item.settings : ({})
            sketchy: lib.sketchy
            hand: lib.sketchy
            ink: lib.ink
            darkPaper: Tokens.dark
            normalFont: Theme.t.font
            handFont: WhiteboardApp.handFont
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - 17
            width: parent.width - 2
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: tile.label
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10)
        }
        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            property bool moved: false
            onPressed: moved = false
            onPositionChanged: (e) => {
                if (!pressed || !lib.board) return
                if (!moved && (Math.abs(e.x - width / 2) > 8 || Math.abs(e.y - height / 2) > 8)) moved = true
                if (moved) {
                    const p = mapToItem(lib.board, e.x, e.y)
                    lib.dragging = tile.item
                    lib.dropAt = Qt.point(p.x, p.y)
                }
            }
            onReleased: (e) => {
                const p = lib.board ? mapToItem(lib.board, e.x, e.y) : Qt.point(-1, -1)
                if (!moved) lib.place(tile.item, -1, -1)
                else if (p.x >= 0 && p.y >= 0 && p.x < lib.board.width && p.y < lib.board.height) lib.place(tile.item, p.x, p.y)
                lib.dragging = null
            }
            onCanceled: lib.dragging = null
        }
        // Its name, after a moment
        Glass {
            kind: "menu"
            visible: tileMouse.containsMouse && tipTimer.done && lib.dragging === null
            z: 100
            x: Math.round((parent.width - width) / 2); y: parent.height + 2
            width: tipText.implicitWidth + 16; height: tipText.implicitHeight + 8
            Text {
                id: tipText
                anchors.centerIn: parent
                text: tile.label
                color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Timer {
            id: tipTimer
            property bool done: false
            interval: 600
            running: tileMouse.containsMouse
            onRunningChanged: if (!running) done = false
            onTriggered: done = true
        }
    }
}
