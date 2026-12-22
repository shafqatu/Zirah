import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Typing on the board: an editor laid exactly over the words being edited,
// in their type, size, colour and turn. Esc or a click elsewhere finishes;
// an empty new text goes away again.
Item {
    id: editor
    property BoardCanvas canvas
    property var info: ({})
    property bool active: canvas && canvas.editingId > 0
    visible: active
    // The element's box on screen, turned around its middle
    x: info.boxX || 0
    y: info.boxY || 0
    width: info.boxW || 0
    height: info.boxH || 0
    rotation: info.rotation || 0
    transformOrigin: Item.Center

    function refresh() {
        if (!canvas || canvas.editingId <= 0) return
        info = canvas.editInfo()
    }
    function finish() {
        if (!active) return
        const text = edit.text
        canvas.finishEdit(text)
        canvas.forceActiveFocus()
    }
    onActiveChanged: {
        if (active) {
            refresh()
            edit.text = info.text || ""
            edit.forceActiveFocus()
            edit.cursorPosition = edit.length
            if (info.type !== "text" && info.type !== "sticky" && edit.length > 0) edit.selectAll()
        }
    }
    Connections {
        target: editor.canvas
        function onViewChanged() { editor.refresh() }
        function onEditingChanged() { editor.refresh() }
    }

    // Frames' names sit on a little card
    Rectangle {
        visible: editor.info.type === "frame"
        anchors.fill: parent
        radius: Tokens.square ? 0 : 5
        color: Tokens.card
        border.width: 1; border.color: Tokens.hi
    }
    TextEdit {
        id: edit
        x: editor.info.textX || 0
        y: (editor.info.valign === "center") ? (editor.info.textY || 0) + Math.max(0, ((editor.info.textH || 0) - contentHeight) / 2)
                                              : (editor.info.textY || 0)
        width: editor.info.type === "text" ? Math.max(40, contentWidth + 20) : (editor.info.textW || 100)
        height: Math.max(contentHeight, 10)
        wrapMode: editor.info.wrap ? TextEdit.Wrap : TextEdit.NoWrap
        horizontalAlignment: editor.info.align === "center" ? TextEdit.AlignHCenter : TextEdit.AlignLeft
        color: editor.info.colour || "black"
        selectionColor: Tokens.hi
        selectedTextColor: "#FFFFFF"
        font.family: editor.info.family || Theme.t.font
        font.pixelSize: Math.max(1, editor.info.pixelSize || 16)
        font.weight: editor.info.bold ? Font.DemiBold : Font.Normal
        persistentSelection: false
        selectByMouse: true
        textFormat: TextEdit.PlainText
        Keys.onEscapePressed: editor.finish()
        Keys.onPressed: (e) => {
            // Ctrl+Enter (and plain Enter for one-line names) finishes
            if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && ((e.modifiers & Qt.ControlModifier) || editor.info.type === "frame")) {
                editor.finish()
                e.accepted = true
            }
            // Tab in a mind map idea: finish, then a branch
            if (e.key === Qt.Key_Tab && editor.canvas.selectionCount === 1) {
                editor.finish()
                editor.canvas.addMindIdea(false)
                e.accepted = true
            }
        }
        onActiveFocusChanged: if (!activeFocus && editor.active && !boardSpell.menuOpen) editor.finish()
        SpellCheck { id: boardSpell; field: "whiteboard/text"; place: qsTr("Whiteboard’s text"); app: "Whiteboard" }
        Rectangle {
            visible: editor.info.type === "text"
            anchors.fill: parent
            anchors.margins: -3
            z: -1
            color: "transparent"
            border.width: 1
            border.color: Tokens.hi
            opacity: 0.6
            radius: Tokens.square ? 0 : 3
        }
    }
}
