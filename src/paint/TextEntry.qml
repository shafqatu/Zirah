import QtQuick
import Zirah.Ui
import Zirah.Paint

// The Text tool's typing, right on the picture at the size and colour it
// will be painted. Enter paints it; Shift+Enter starts a new line; Esc drops it.
Item {
    id: entry
    property var canvas
    property point docPos
    signal done()
    visible: false
    function start(doc, itemPos) {
        docPos = doc
        x = itemPos.x
        y = itemPos.y
        edit.text = ""
        visible = true
        edit.forceActiveFocus()
    }
    function commit() {
        if (!visible) return
        visible = false
        if (edit.text.trim() !== "") PaintApp.drawText(docPos.x, docPos.y, edit.text, Tokens.font)
        done()
    }
    function cancel() { visible = false; done() }
    readonly property real zoom: canvas ? canvas.zoom : 1

    Rectangle {
        x: -3; y: -3
        width: edit.width + 6; height: edit.height + 6
        color: "transparent"
        border.width: 1; border.color: Tokens.acc
    }
    TextEdit {
        id: edit
        width: Math.max(40, contentWidth + 4)
        color: PaintApp.colour
        font.family: Tokens.font
        font.pixelSize: Math.max(4, (PaintApp.settings["text.size"] || 32) * entry.zoom)
        font.bold: PaintApp.settings["text.bold"] === true
        selectByMouse: true
        cursorVisible: true
        Keys.onReturnPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) e.accepted = false; else entry.commit() }
        Keys.onEnterPressed: entry.commit()
        Keys.onEscapePressed: entry.cancel()
        onActiveFocusChanged: if (!activeFocus && entry.visible && !paintSpell.menuOpen) entry.commit()
        Accessible.name: qsTr("Text to paint")
        SpellCheck { id: paintSpell; field: "paint/text"; place: qsTr("Paint’s text"); app: "Paint" }
    }
}
