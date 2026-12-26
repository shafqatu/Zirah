import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// A note on the board ("Work mail only takes pictures under 1 MB…"):
// drag it by its top line, type in it, ✕ to take it away.
Rectangle {
    id: note
    required property var modelData
    property bool locked: false
    x: dragX >= 0 ? dragX : modelData.x
    y: dragY >= 0 ? dragY : modelData.y
    property real dragX: -1
    property real dragY: -1
    width: modelData.w
    height: Math.max(56, text.contentHeight + 34)
    radius: Tokens.square ? 0 : 8
    color: Tokens.note
    border.width: 1; border.color: Tokens.noteEdge
    Rectangle {
        visible: !Tokens.mono && !Tokens.classic
        z: -1; y: 3; width: parent.width; height: parent.height; radius: parent.radius
        color: Tokens.dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(146 / 255, 64 / 255, 14 / 255, 0.10)
    }
    Row {
        x: 10; y: 8
        spacing: 6
        PathIcon { path: Icons.pen; size: 13; color: Tokens.noteInk }
        Text { text: qsTr("Note on the board"); color: Tokens.noteInk; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.family: Theme.t.font }
    }
    MouseArea {
        width: parent.width - 30; height: 26
        enabled: !note.locked
        cursorShape: Qt.SizeAllCursor
        property point grab
        onPressed: (m) => grab = Qt.point(m.x, m.y)
        onPositionChanged: (m) => { const p = mapToItem(note.parent, m.x, m.y); note.dragX = Math.max(0, p.x - grab.x); note.dragY = Math.max(0, p.y - grab.y) }
        onReleased: { if (note.dragX >= 0) Workflows.editor.moveNote(note.modelData.id, note.dragX, note.dragY); note.dragX = -1; note.dragY = -1 }
    }
    Item {
        visible: !note.locked
        anchors.right: parent.right; anchors.rightMargin: 6; y: 5
        width: 20; height: 20
        PathIcon { anchors.centerIn: parent; path: Icons.cross; size: 11; color: Tokens.noteInk; lineWidth: 2.4 }
        MouseArea { id: removeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Workflows.editor.removeNote(note.modelData.id); Accessible.name: qsTr("Take the note away"); Accessible.role: Accessible.Button }
        HoverTip { target: removeMouse; hovered: removeMouse.containsMouse; text: qsTr("Take the note away") }
    }
    TextEdit {
        id: text
        x: 10; y: 26
        width: parent.width - 20
        readOnly: note.locked
        wrapMode: TextEdit.Wrap
        text: note.modelData.text
        color: Theme.c.text
        font.pixelSize: Theme.fs(12); font.family: Theme.t.font
        selectByMouse: true
        onActiveFocusChanged: if (!activeFocus && text !== note.modelData.text) Workflows.editor.setNote(note.modelData.id, text)
        Text { visible: parent.text === "" && !parent.activeFocus; text: qsTr("Type a note…"); color: Theme.c.muted; font: parent.font }
        SpellCheck { field: "workflows/note"; place: qsTr("Workflows’ sticky notes"); app: "Workflows" }
    }
}
