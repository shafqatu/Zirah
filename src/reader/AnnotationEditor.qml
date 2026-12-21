import QtQuick
import Zirah.Ui

// Typing a note or a text box: a small card where you clicked. New ones are
// added when you press Done (an empty one is simply not added).
Item {
    id: ed
    anchors.fill: parent
    visible: false
    z: 103
    required property var win
    property var req: null                  // { mode: new|edit, type, page, x, y, id, at }
    property int fontSize: 12
    readonly property var t: Theme.t
    readonly property var pane: win.pane
    readonly property bool isText: req !== null && req.type === "text"

    function open(r) {
        req = r
        const a = r.mode === "edit" ? pane.doc.annotation(r.id) : null
        edit.text = a ? a.contents : ""
        fontSize = a && a.fontSize ? Math.round(a.fontSize) : 12
        visible = true
        const at = r.at || Qt.point(width / 2 - 150, height / 3)
        card.x = Math.max(8, Math.min(at.x + 8, width - card.width - 8))
        card.y = Math.max(8, Math.min(at.y + 8, height - card.height - 8))
        Qt.callLater(() => { edit.forceActiveFocus(); edit.cursorPosition = edit.length })
    }
    function close() { visible = false; req = null; win.focusPages() }
    // The size of a text box for its text, in points
    function boxFor(text, size) {
        metrics.font.pixelSize = size
        const lines = text.split("\n")
        let w = 0
        for (let i = 0; i < lines.length; ++i) { metrics.text = lines[i]; w = Math.max(w, metrics.advanceWidth) }
        return { w: w * 1.08 + 10, h: lines.length * size * 1.25 + 8 }
    }
    function done() {
        const r = req
        if (!r) { close(); return }
        const text = edit.text.replace(/\s+$/, "")
        const doc = pane.doc
        const size = pane.pageSizeAt(r.page)
        if (r.mode === "new") {
            if (text !== "") {
                if (r.type === "note") {
                    pane.addAnnotation(r.page, { type: "note", x: Math.min(r.x, 1 - 24 / size.w), y: Math.min(r.y, 1 - 24 / size.h), contents: text })
                } else {
                    const b = boxFor(text, fontSize)
                    pane.addAnnotation(r.page, { type: "text", x: Math.min(r.x, 1 - b.w / size.w), y: Math.min(r.y, 1 - b.h / size.h),
                                                 w: b.w / size.w, h: b.h / size.h, contents: text, fontSize: fontSize, color: win.textColor })
                }
            }
        } else {
            const a = doc.annotation(r.id)
            doc.setAnnotationContents(r.id, text)
            if (a.type === "text" && text !== "") {
                const b = boxFor(text, a.fontSize || 12)
                if (b.w / size.w > a.w || b.h / size.h > a.h) doc.setAnnotationRect(r.id, a.x, a.y, Math.max(a.w, b.w / size.w), Math.max(a.h, b.h / size.h))
            }
        }
        close()
    }

    TextMetrics { id: metrics; font.family: "DejaVu Sans" }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: ed.done() }

    Glass {
        id: card
        kind: "menu"
        width: 300
        height: col.implicitHeight + 28
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        MouseArea { anchors.fill: parent }
        Keys.onEscapePressed: ed.close()

        Column {
            id: col
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Text {
                id: title
                text: ed.req === null ? "" : (ed.req.type === "note" ? qsTr("Note") : (ed.req.type === "text" ? qsTr("Text box") : qsTr("Comment")))
                color: ed.t.text; font.family: ed.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Rectangle {
                width: parent.width
                height: Math.min(180, Math.max(70, edit.contentHeight + 16))
                radius: Theme.c.fieldRadius
                color: ed.t.fieldBg
                border.width: 1
                border.color: edit.activeFocus ? ed.t.accent : ed.t.fieldBorder
                clip: true
                TextEdit {
                    id: edit
                    x: 8; y: 8
                    width: parent.width - 16
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: ed.t.fieldText
                    selectionColor: ed.t.accent
                    selectedTextColor: ed.t.onAccent
                    font.family: ed.t.font; font.pixelSize: Theme.fs(13)
                    Accessible.name: title.text
                    Keys.onPressed: (e) => {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) { ed.done(); e.accepted = true }
                        else if (e.key === Qt.Key_Escape) { ed.close(); e.accepted = true }
                    }
                    Text {
                        visible: edit.text === ""
                        text: ed.isText ? qsTr("Type the text to put on the page") : qsTr("Type your note")
                        color: ed.t.muted; font: edit.font
                    }
                    SpellCheck { field: "reader/notes"; place: qsTr("Reader’s notes"); app: "Reader" }
                }
            }
            Segmented {
                visible: ed.isText && ed.req !== null && ed.req.mode === "new"
                itemHeight: 24
                options: [{ label: qsTr("Small"), value: 10 }, { label: qsTr("Medium"), value: 12 }, { label: qsTr("Large"), value: 16 }, { label: qsTr("Heading"), value: 22 }]
                current: ed.fontSize
                onPicked: (v) => ed.fontSize = v
            }
            Item {
                width: parent.width
                height: 32
                FButton {
                    visible: ed.req !== null && ed.req.mode === "edit"
                    text: qsTr("Delete")
                    onClicked: { const id = ed.req.id; ed.close(); ed.pane.selectedAnnot = ""; ed.pane.doc.removeAnnotation(id) }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); onClicked: ed.close() }
                    FButton { text: qsTr("Done"); primary: true; onClicked: ed.done() }
                }
            }
        }
    }
}
