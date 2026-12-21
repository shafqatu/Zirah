import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Quick add (board Whiteboard › Shapes): "/" or Ctrl+K opens a box where the
// pointer is; type a part's name ("nand3", "mux8", "reg16", "soc"), Return
// puts the best match there. The arrow keys pick another; Escape closes.
Popover {
    id: box
    property BoardCanvas canvas
    property real atX: 0             // where it goes (the board item's pixels)
    property real atY: 0
    property var found: []
    property int current: 0
    width: 260
    padding: 8
    spacing: 4
    visible: false
    objectName: "quickAdd"

    function openAt(x, y) {
        atX = x; atY = y
        field.text = ""
        found = []
        current = 0
        visible = true
        Qt.callLater(() => field.input.forceActiveFocus())
    }
    function close() {
        visible = false
        canvas.forceActiveFocus()
    }
    function search(q) {
        found = q.trim() === "" ? [] : canvas.shapeItems(q).slice(0, 7)
        current = 0
    }
    function place(i) {
        const it = found[i]
        if (!it) return
        close()
        canvas.addItem(it.id, atX, atY, it.settings || {})
    }

    Field {
        id: field
        objectName: "quickAddField"
        width: parent.width
        placeholder: qsTr("Add a part: nand3, mux8, reg16, soc…")
        name: qsTr("Quick add")
        onTextChanged: box.search(text)
        onAccepted: box.place(box.current)
        input.Keys.onEscapePressed: box.close()
        input.Keys.onDownPressed: box.current = Math.min(box.found.length - 1, box.current + 1)
        input.Keys.onUpPressed: box.current = Math.max(0, box.current - 1)
        input.onActiveFocusChanged: if (!input.activeFocus && box.visible) Qt.callLater(() => { if (!field.input.activeFocus) box.visible = false })
    }
    Repeater {
        model: box.found
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            width: box.width - 2 * box.padding
            height: 34
            radius: 6
            color: index === box.current ? Tokens.toolOnBg : (rowMouse.containsMouse ? Tokens.hover : "transparent")
            BoardThumb {
                x: 4; y: 3; width: 40; height: 28
                maxScale: 0.6
                item: row.modelData.template ? "" : row.modelData.id
                templateName: row.modelData.template ? row.modelData.id : ""
                itemSettings: row.modelData.settings
            }
            Text {
                x: 52; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 60
                elide: Text.ElideRight
                text: qsTranslate("Whiteboard", row.modelData.name)
                color: index === box.current ? Tokens.toolOnFg : Tokens.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: box.place(row.index)
            }
        }
    }
    Text {
        visible: field.text.trim() !== "" && box.found.length === 0
        text: qsTr("Nothing by that name")
        color: Tokens.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        leftPadding: 4
    }
}
