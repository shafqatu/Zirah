import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Calculator
import "Palette.js" as Palette

// The worksheet: lines worked out as you type, top to bottom. Names and
// functions defined on a line (price = 240, f(x) = sin(x)) carry down to the
// lines below; functions get a colour and go on the graph. Click a line to
// change it; the line being typed is answered live above the input.
Item {
    id: ws
    property ContextMenu menu: null
    signal toast(string text)
    signal clearAsked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color tint: Qt.rgba(Qt.color(c.accent).r, Qt.color(c.accent).g, Qt.color(c.accent).b, 0.10)

    property var lines: []
    property int editing: -1            // the line being changed, or −1: a new line at the bottom
    property string draft: ""
    property int recalled: -1           // how far back in the history Up has gone
    property bool loaded: false
    property int menuLine: -1

    function allLines() {
        if (editing >= 0) {
            const l = lines.slice()
            l[editing] = draft
            return l
        }
        return draft.trim() !== "" ? lines.concat([draft]) : lines
    }
    function evaluate() { if (loaded) Calc.setSheet(allLines()) }
    onLinesChanged: evaluate()
    onDraftChanged: evaluate()
    onEditingChanged: evaluate()
    Component.onCompleted: {
        lines = Calc.savedSheet()
        loaded = true
        evaluate()
    }

    // The answer for line i, once it is the answer to the text shown now
    function resultAt(i) {
        const r = Calc.sheet[i]
        const text = i === editing || i >= lines.length ? draft : lines[i]
        return r && r.input === text ? r : null
    }
    readonly property bool drafting: editing < 0 && draft.trim() !== ""
    readonly property var draftResult: Calc.sheetRevision >= 0 && drafting ? resultAt(lines.length) : null

    function commit() {
        const text = draft.trim()
        if (editing >= 0) {
            const l = lines.slice()
            if (text === "") l.splice(editing, 1)
            else l[editing] = text
            editing = -1
            draft = ""
            lines = l
        } else if (text !== "") {
            const r = resultAt(lines.length)
            if (r && r.result && (r.kind === "value" || r.kind === "equation")) Calc.addHistory(text, r.result)
            draft = ""
            lines = lines.concat([text])
            Qt.callLater(scrollToEnd)
        }
        recalled = -1
        Calc.saveSheet(lines)
    }
    function edit(i) {
        editing = i
        draft = lines[i]
        recalled = -1
        input.forceActiveFocus()
        input.cursorPosition = input.length
    }
    function cancel() {
        editing = -1
        draft = ""
        recalled = -1
    }
    function remove(i) {
        if (editing === i) cancel()
        else if (editing > i) editing = editing - 1
        const l = lines.slice()
        l.splice(i, 1)
        lines = l
        Calc.saveSheet(lines)
    }
    function insert(text) {
        if (editing >= 0) cancel()
        draft = text
        focusInput()
    }
    function clearAll() {
        cancel()
        lines = []
        Calc.saveSheet(lines)
    }
    // Up and Down walk through earlier sums
    function recall(step) {
        const h = Calc.history
        const next = Math.max(-1, Math.min(h.length - 1, recalled + step))
        if (next === recalled) return
        recalled = next
        draft = next < 0 ? "" : h[next].expr
        input.cursorPosition = input.length
    }
    function focusInput() {
        input.forceActiveFocus()
        input.cursorPosition = input.length
    }
    function scrollToEnd() { flick.contentY = Math.max(0, flick.contentHeight - flick.height) }

    function openMenu(i, item, x, y) {
        if (!menu) return
        menuLine = i
        const r = resultAt(i)
        const p = item.mapToItem(menu, x, y)
        menu.menuWidth = 200
        menu.openAt(p.x, p.y, [
            { id: "ws:edit", label: qsTr("Change this line") },
            { id: "ws:copy", label: qsTr("Copy answer"), enabled: !!(r && r.result) },
            { id: "ws:copyLine", label: qsTr("Copy line") },
            { separator: true },
            { id: "ws:delete", label: qsTr("Delete line"), danger: true }
        ], false)
    }
    // A line's command (its right-click menu, or the window's list for the last line: Main.qml run())
    function lineAction(id, i) {
        if (i < 0 || i >= lines.length) return
        const r = resultAt(i)
        if (id === "ws:edit") edit(i)
        else if (id === "ws:copy" && r && r.result) { Clipboard.copy(r.result); toast(qsTr("Copied %1").arg(r.result)) }
        else if (id === "ws:copyLine") { Clipboard.copy(lines[i]); toast(qsTr("Copied the line")) }
        else if (id === "ws:delete") remove(i)
    }
    function pasteIn() { focusInput(); input.paste() }

    // A function's colour and line style, as on the graph
    component Swatch: Row {
        id: sw
        property int colour: -1
        readonly property int style: Palette.dash(colour)
        readonly property color ink: Palette.color(colour, Theme.c, Theme.t)
        spacing: style === 0 ? 0 : 2
        Repeater {
            model: sw.style === 0 ? 1 : (sw.style === 1 ? 2 : 4)
            delegate: Rectangle { width: sw.style === 0 ? 14 : (sw.style === 1 ? 6 : 2); height: 3; color: sw.ink }
        }
    }

    // ---- heading -------------------------------------------------------------------
    Item {
        id: heading
        width: parent.width
        height: 34
        Text {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 28 - (clearLink.visible ? clearLink.width + 10 : 0)
            elide: Text.ElideRight
            text: qsTr("WORKSHEET · answers appear as you type")
            color: ws.c.muted
            font.family: ws.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Text {
            id: clearLink
            visible: ws.lines.length > 0
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Clear")
            color: clearMouse.containsMouse ? ws.c.text : ws.c.muted
            font.family: ws.t.font; font.pixelSize: Theme.fs(11); font.underline: clearMouse.containsMouse
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Clear the worksheet")
            MouseArea { id: clearMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: ws.clearAsked() }
        }
    }

    // ---- the lines -------------------------------------------------------------------
    Flickable {
        id: flick
        anchors.top: heading.bottom
        anchors.bottom: bottomArea.top
        width: parent.width
        clip: true
        contentHeight: list.height
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: list
            width: flick.width
            Repeater {
                model: ws.lines.length
                delegate: Rectangle {
                    id: row
                    required property int index
                    readonly property bool current: ws.editing === index
                    readonly property string text: current ? ws.draft : (ws.lines[index] || "")
                    readonly property var result: Calc.sheetRevision >= 0 ? ws.resultAt(index) : null
                    readonly property string kind: result ? result.kind : ""
                    width: list.width
                    height: rowCol.implicitHeight + 16
                    color: current && !ws.c.mono ? ws.tint : (rowMouse.containsMouse ? ws.c.hover : "transparent")
                    Rectangle { width: parent.width; height: 1; color: ws.c.divider }
                    Rectangle { visible: row.current; width: 3; height: parent.height; color: ws.c.accent }
                    Column {
                        id: rowCol
                        x: 14; y: 8
                        width: parent.width - 28 - 18
                        spacing: 3
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: row.kind === "comment" ? row.text.replace(/^(#|\/\/)\s*/, "") : row.text
                            color: ws.c.muted
                            font.family: row.kind === "comment" ? ws.t.font : ws.t.monoFont
                            font.pixelSize: Theme.fs(row.kind === "comment" ? 13 : 12)
                            font.weight: row.kind === "comment" ? Font.DemiBold : Font.Normal
                        }
                        Flow {
                            visible: row.kind !== "comment" && row.kind !== "empty"
                            width: parent.width
                            spacing: 8
                            Item {
                                visible: row.kind === "function" && row.result.colour >= 0
                                width: 14; height: answer.height
                                Swatch {
                                    anchors.verticalCenter: parent.verticalCenter
                                    colour: row.result && row.result.colour !== undefined ? row.result.colour : -1
                                }
                            }
                            Text {
                                id: answer
                                width: Math.min(implicitWidth, rowCol.width - 24)
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                text: !row.result ? "…" : (row.kind === "error" ? row.result.error : row.result.result)
                                color: row.kind === "error" ? ws.c.bad : (!row.result ? ws.c.muted : ws.c.text)
                                font.family: ws.t.font
                                font.pixelSize: Theme.fs(row.kind === "error" ? 13 : 16)
                                font.weight: row.kind === "error" ? Font.Normal : Font.Medium
                            }
                            Text {
                                visible: text !== ""
                                width: Math.min(implicitWidth, rowCol.width)
                                wrapMode: Text.Wrap
                                height: Math.max(implicitHeight, answer.height)
                                verticalAlignment: Text.AlignVCenter
                                text: row.result && row.kind !== "error" ? (row.result.note || "") : ""
                                color: ws.c.muted
                                font.family: ws.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (e) => {
                            if (e.button === Qt.RightButton) ws.openMenu(row.index, row, e.x, e.y)
                            else ws.edit(row.index)
                        }
                    }
                    // Delete, on hover
                    Text {
                        visible: rowMouse.containsMouse || removeMouse.containsMouse
                        anchors.right: parent.right; anchors.rightMargin: 12
                        y: 8
                        text: "×"
                        color: removeMouse.containsMouse ? ws.c.text : ws.c.muted
                        font.family: ws.t.font; font.pixelSize: Theme.fs(16)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Delete line %1").arg(row.index + 1)
                        MouseArea { id: removeMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: ws.remove(row.index) }
                    }
                }
            }
            Item {
                visible: ws.lines.length === 0
                width: list.width; height: 90
                Rectangle { width: parent.width; height: 1; color: ws.c.divider }
                Text {
                    x: 14; y: 14
                    width: parent.width - 28
                    wrapMode: Text.Wrap
                    lineHeight: 1.3
                    text: qsTr("Sums, units, equations and functions all work here: 2 m + 30 cm, x^2 − 5x + 6 = 0, f(x) = x^2 − 2. Press Enter to keep a line.")
                    color: ws.c.muted
                    font.family: ws.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 1; y: flick.y + 2; height: flick.height - 4 }

    // ---- the line being typed ---------------------------------------------------------
    Item {
        id: bottomArea
        anchors.bottom: parent.bottom
        width: parent.width
        height: preview.height + inputBox.height + 20
        Rectangle { width: parent.width; height: 1; color: ws.c.divider }
        Item {
            id: preview
            width: parent.width
            height: ws.drafting ? previewRow.implicitHeight + 14 : 0
            visible: ws.drafting
            Flow {
                id: previewRow
                x: 14; y: 10
                width: parent.width - 28
                spacing: 8
                readonly property var r: ws.draftResult
                readonly property string kind: r ? r.kind : ""
                Text {
                    id: previewAnswer
                    width: Math.min(implicitWidth, previewRow.width)
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    text: !previewRow.r ? "…" : (previewRow.kind === "error" ? previewRow.r.error
                                                 : (previewRow.kind === "empty" || previewRow.kind === "comment" ? "" : "= " + previewRow.r.result))
                    color: previewRow.kind === "error" ? ws.c.bad : (previewRow.r ? ws.c.text : ws.c.muted)
                    font.family: ws.t.font
                    font.pixelSize: Theme.fs(previewRow.kind === "error" ? 13 : 16)
                    font.weight: previewRow.kind === "error" ? Font.Normal : Font.Medium
                }
                Text {
                    visible: text !== ""
                    width: Math.min(implicitWidth, previewRow.width)
                    height: Math.max(implicitHeight, previewAnswer.height)
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    text: previewRow.r && previewRow.kind !== "error" ? (previewRow.r.note || "") : ""
                    color: ws.c.muted
                    font.family: ws.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Rectangle {
            id: inputBox
            x: 14
            anchors.top: preview.bottom; anchors.topMargin: 10
            width: parent.width - 28
            height: 36
            radius: ws.c.fieldRadius
            color: ws.c.fieldBg
            border.width: input.activeFocus && !ws.c.square ? 2 : 1
            border.color: input.activeFocus ? ws.c.accent : ws.c.fieldBorder
            TextInput {
                id: input
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 12
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                text: ws.draft
                color: ws.c.fieldText
                selectionColor: ws.c.accent
                selectedTextColor: "#FFFFFF"
                selectByMouse: true
                font.family: ws.t.monoFont
                font.pixelSize: Theme.fs(13)
                Accessible.name: qsTr("Calculation")
                onTextEdited: { ws.recalled = -1; ws.draft = text }
                Keys.onReturnPressed: ws.commit()
                Keys.onEnterPressed: ws.commit()
                Keys.onUpPressed: ws.recall(1)
                Keys.onDownPressed: ws.recall(-1)
                Keys.onEscapePressed: (e) => { if (ws.editing >= 0 || ws.draft !== "") ws.cancel(); else e.accepted = false }
            }
            Text {
                anchors.fill: input
                verticalAlignment: Text.AlignVCenter
                visible: input.text === "" && !input.preeditText
                text: ws.editing >= 0 ? qsTr("Line %1 · Enter saves, Esc cancels").arg(ws.editing + 1)
                                      : "15% of 240 · 3 ft in cm · d/dx x^3 · solve x^2 = 2"
                elide: Text.ElideRight
                color: ws.c.muted
                opacity: 0.8
                font: input.font
            }
        }
    }
}
