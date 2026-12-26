import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Calculator
import "Palette.js" as Palette
import "Look.js" as Look

// The worksheet, on the scientific calculator's LCD: lines worked out as you
// type, top to bottom, each sum small with its answer large on the right.
// Names and functions defined on a line (price = 240, f(x) = sin(x)) carry
// down to the lines below; functions go on the graph, in the LCD's ink or
// the colour chosen in their line's menu. Click a line to change it; the
// line being typed is at the foot, its answer live under it. The keys under
// the LCD type into that line (typeText, backspaceKey, clearLine, submit).
Item {
    id: ws
    property ContextMenu menu: null
    signal toast(string text)
    signal clearAsked()
    signal keyTyped(string ch)          // (so the key under the LCD lights up)
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property color glass: Look.glass(t)
    readonly property bool mono: t.style === "mono"
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }
    readonly property string family: Look.lcdFont
    readonly property real size: Theme.fs(14)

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
        if (Calc.demo) draft = "integrate(x^2, 0, 3)"
        loaded = true
        evaluate()
        Qt.callLater(scrollToEnd)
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
    // Lines another app hands over (Ask Professor's "Open in Calculator", --add):
    // after the person's own, worked out at once, kept like the rest
    function addLines(more) {
        if (editing >= 0) cancel()
        lines = lines.concat(more)
        Calc.saveSheet(lines)
        focusInput()
        Qt.callLater(scrollToEnd)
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
    // The list keeps its foot in view (answers arriving make lines taller) until you scroll up
    property bool followEnd: true
    function scrollToEnd() { followEnd = true; flick.contentY = Math.max(0, flick.contentHeight - flick.height) }

    // ---- the keys under the LCD ----
    function typeText(s) {
        const at = input.cursorPosition
        const d = draft
        draft = d.slice(0, at) + s + d.slice(at)
        input.forceActiveFocus()
        input.cursorPosition = at + s.length
        recalled = -1
    }
    function backspaceKey() {
        input.forceActiveFocus()
        if (input.selectedText !== "") { input.remove(input.selectionStart, input.selectionEnd); draft = input.text; return }
        const at = input.cursorPosition
        if (at <= 0) return
        draft = draft.slice(0, at - 1) + draft.slice(at)
        input.cursorPosition = at - 1
    }
    function clearLine() {
        if (draft === "" && editing < 0) return
        cancel()
        focusInput()
    }
    function submit() { input.forceActiveFocus(); commit() }

    // "(red)" after a function's line, "g(x) red" on the graph
    function colourWord(name) {
        return ({ red: qsTr("red"), blue: qsTr("blue"), green: qsTr("green"), orange: qsTr("orange", "colour"), purple: qsTr("purple") })[name] || name
    }
    function colourLabels() {
        return { "": qsTr("Ink"), red: qsTr("Red"), blue: qsTr("Blue"), green: qsTr("Green"), orange: qsTr("Orange"), purple: qsTr("Purple") }
    }
    function openMenu(i, item, x, y) {
        if (!menu) return
        menuLine = i
        const r = resultAt(i)
        const p = item.mapToItem(menu, x, y)
        const entries = [
            { id: "ws:edit", label: qsTr("Change this line") },
            { id: "ws:copy", label: qsTr("Copy answer"), enabled: !!(r && r.result) },
            { id: "ws:copyLine", label: qsTr("Copy line") }
        ]
        if (r && r.kind === "function" && r.colour >= 0) {
            const now = Calc.sheetColours[r.name] || ""
            const check = "M5 12l5 5L20 7"
            const labels = colourLabels()
            entries.push({ separator: true })
            entries.push({ id: "ws:colours", label: qsTr("Line Colour"),
                           submenu: Palette.names.map(n => ({ id: "ws:colour:" + n, label: labels[n], icon: n === now ? check : "" })) })
        }
        entries.push({ separator: true })
        entries.push({ id: "ws:delete", label: qsTr("Delete line"), danger: true })
        menu.menuWidth = 200
        menu.openAt(p.x, p.y, entries, false)
    }
    // A line's command (its right-click menu, or the window's list for the last line: Main.qml run())
    function lineAction(id, i) {
        if (i < 0 || i >= lines.length) return
        const r = resultAt(i)
        if (id === "ws:edit") edit(i)
        else if (id === "ws:copy" && r && r.result) { Clipboard.copy(r.result); toast(qsTr("Copied %1").arg(r.result)) }
        else if (id === "ws:copyLine") { Clipboard.copy(lines[i]); toast(qsTr("Copied the line")) }
        else if (id === "ws:delete") remove(i)
        else if (id.startsWith("ws:colour:") && r && r.name) Calc.setLineColour(r.name, id.slice(10))
    }
    function pasteIn() { focusInput(); input.paste() }

    // A function's line as on the graph: its colour, or the ink and its style
    component Swatch: Row {
        id: sw
        property int colour: -1
        property string name: ""
        readonly property string chosen: Calc.sheetColours[name] || ""
        readonly property int style: Palette.dash(colour, chosen, ws.mono)
        readonly property color lineInk: Palette.color(colour, chosen, ws.ink, ws.mono)
        spacing: style === 0 ? 0 : 3
        Repeater {
            model: sw.style === 0 ? 1 : (sw.style === 1 ? 3 : 6)
            delegate: Rectangle { width: sw.style === 0 ? 22 : (sw.style === 1 ? 6 : 2); height: 3; color: sw.lineInk }
        }
    }

    // ---- what the LCD says along its top -------------------------------------------------
    Row {
        id: status
        spacing: 12
        Text { text: Calc.degrees ? "DEG" : "RAD"; color: ws.faint(0.85); font.family: ws.family; font.pixelSize: Theme.fs(12) }
        Text { text: "M"; color: ws.faint(Calc.memory !== "" ? 0.85 : 0.25); font.family: ws.family; font.pixelSize: Theme.fs(12) }
        Text {
            text: qsTr("WORKSHEET")
            color: ws.faint(0.85)
            font.family: ws.family; font.pixelSize: Theme.fs(12)
        }
    }
    LcdButton {
        visible: ws.lines.length > 0
        anchors.right: parent.right
        anchors.verticalCenter: status.verticalCenter
        text: qsTr("Clear")
        name: qsTr("Clear the worksheet")
        size: Theme.fs(12)
        onClicked: ws.clearAsked()
    }

    // ---- the lines -------------------------------------------------------------------
    Flickable {
        id: flick
        anchors.top: status.bottom; anchors.topMargin: 6
        anchors.bottom: bottomArea.top; anchors.bottomMargin: 4
        width: parent.width
        clip: true
        contentHeight: list.height
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        onHeightChanged: if (ws.followEnd) Qt.callLater(ws.scrollToEnd)
        onContentHeightChanged: if (ws.followEnd) Qt.callLater(ws.scrollToEnd)
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
                ws.followEnd = flick.contentY >= flick.contentHeight - flick.height - 2
            }
        }
        Column {
            id: list
            width: flick.width
            // (few lines: they sit at the foot, over the line being typed, as on a calculator)
            y: Math.max(0, flick.height - height)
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
                    height: rowCol.implicitHeight + 10
                    color: current ? ws.faint(0.14) : (rowMouse.containsMouse ? ws.faint(0.07) : "transparent")
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: ws.faint(0.22) }
                    Rectangle { visible: row.current; width: 3; height: parent.height; color: ws.ink }
                    Column {
                        id: rowCol
                        x: 4; y: 5
                        width: parent.width - 8
                        spacing: 2
                        Text {
                            width: parent.width - 16
                            elide: Text.ElideRight
                            // (a function's chosen line colour after it, faint: "(red)")
                            readonly property string colour: row.kind === "function" && row.result && row.result.name
                                                             ? (Calc.sheetColours[row.result.name] || "") : ""
                            text: (row.kind === "comment" ? row.text.replace(/^(#|\/\/)\s*/, "") : row.text)
                                  + (colour !== "" && !ws.mono ? "    (" + ws.colourWord(colour) + ")" : "")
                            color: row.kind === "comment" ? ws.ink : ws.faint(0.72)
                            font.family: ws.family
                            font.pixelSize: row.kind === "comment" ? ws.size : Math.round(ws.size * 0.92)
                            font.bold: row.kind === "comment"
                        }
                        // the answer, on the right
                        Item {
                            visible: row.kind !== "comment" && row.kind !== "empty"
                            width: parent.width
                            height: answerRow.height
                            Row {
                                id: answerRow
                                anchors.right: parent.right
                                spacing: 8
                                Item {
                                    visible: row.kind === "function" && !!row.result && row.result.colour >= 0
                                    width: 22; height: answer.height
                                    Swatch {
                                        anchors.verticalCenter: parent.verticalCenter
                                        colour: row.result && row.result.colour !== undefined ? row.result.colour : -1
                                        name: row.result && row.result.name ? row.result.name : ""
                                    }
                                }
                                Rectangle {
                                    width: answer.width + (row.kind === "error" ? 10 : 0)
                                    height: answer.height + (row.kind === "error" ? 4 : 0)
                                    color: row.kind === "error" ? ws.ink : "transparent"
                                    Text {
                                        id: answer
                                        anchors.centerIn: parent
                                        width: Math.min(implicitWidth, rowCol.width - 40)
                                        horizontalAlignment: Text.AlignRight
                                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                        text: !row.result ? "…" : (row.kind === "error" ? row.result.error
                                              : (row.kind === "function" ? row.result.result : "= " + row.result.result))
                                        color: row.kind === "error" ? ws.glass : ws.ink
                                        font.family: ws.family
                                        font.pixelSize: row.kind === "error" || row.kind === "function" ? Math.round(ws.size * 1.0) : Math.round(ws.size * 1.18)
                                        font.bold: row.kind !== "error"
                                    }
                                }
                            }
                        }
                        Text {
                            visible: text !== ""
                            width: parent.width
                            horizontalAlignment: Text.AlignRight
                            wrapMode: Text.Wrap
                            text: row.result && row.kind !== "error" ? (row.result.note || "") : ""
                            color: ws.faint(0.6)
                            font.family: ws.family; font.pixelSize: Theme.fs(12)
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
                        anchors.right: parent.right; anchors.rightMargin: 2
                        y: 3
                        text: "×"
                        color: removeMouse.containsMouse ? ws.ink : ws.faint(0.6)
                        font.family: ws.family; font.pixelSize: Theme.fs(15)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Delete line %1").arg(row.index + 1)
                        MouseArea { id: removeMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: ws.remove(row.index) }
                        HoverTip { target: removeMouse; hovered: removeMouse.containsMouse; text: qsTr("Delete line %1").arg(row.index + 1) }
                    }
                }
            }
            Item {
                visible: ws.lines.length === 0
                width: list.width; height: emptyText.implicitHeight + 20
                Text {
                    id: emptyText
                    x: 4; y: 10
                    width: parent.width - 8
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                    text: qsTr("Sums, units, equations and functions all work here: 2 m + 30 cm, x^2 − 5x + 6 = 0, f(x) = x^2 − 2. Press Enter to keep a line.")
                    color: ws.faint(0.65)
                    font.family: ws.family; font.pixelSize: Theme.fs(13)
                }
            }
        }
    }
    // a thin bar in the ink, when there's more than fits
    Rectangle {
        visible: flick.visibleArea.heightRatio < 0.999
        anchors.right: parent.right; anchors.rightMargin: -6
        y: flick.y + flick.visibleArea.yPosition * flick.height
        width: 2; height: Math.max(16, flick.visibleArea.heightRatio * flick.height)
        color: ws.faint(0.5)
    }

    // ---- the line being typed ---------------------------------------------------------
    Item {
        id: bottomArea
        anchors.bottom: parent.bottom
        width: parent.width
        height: inputRow.height + previewText.height + 14
        Rectangle { width: parent.width; height: 2; color: ws.ink }
        Item {
            id: inputRow
            y: 8
            width: parent.width
            height: Math.ceil(input.contentHeight) + 2
            Text {
                id: prompt
                text: ws.editing >= 0 ? (ws.editing + 1) + ">" : ">"
                color: ws.ink
                font: input.font
            }
            TextInput {
                id: input
                anchors.left: prompt.right; anchors.leftMargin: 8
                anchors.right: parent.right
                clip: true
                text: ws.draft
                color: ws.ink
                selectionColor: ws.ink
                selectedTextColor: ws.glass
                selectByMouse: true
                font.family: ws.family
                font.pixelSize: Math.round(ws.size * 1.05)
                Accessible.name: qsTr("Calculation")
                onTextEdited: { ws.recalled = -1; ws.draft = text }
                Keys.onReturnPressed: ws.commit()
                Keys.onEnterPressed: ws.commit()
                Keys.onUpPressed: ws.recall(1)
                Keys.onDownPressed: ws.recall(-1)
                Keys.onEscapePressed: (e) => { if (ws.editing >= 0 || ws.draft !== "") ws.cancel(); else e.accepted = false }
                Keys.onPressed: (e) => { if (e.text !== "") ws.keyTyped(e.text); e.accepted = false }
                cursorDelegate: Rectangle {
                    id: caret
                    width: Math.max(3, Math.round(input.font.pixelSize * 0.45))
                    color: Qt.rgba(ws.ink.r, ws.ink.g, ws.ink.b, 0.72)
                    visible: input.activeFocus
                    SequentialAnimation on opacity {
                        running: input.activeFocus && !Theme.reduceMotion && Qt.styleHints.cursorFlashTime > 0
                        loops: Animation.Infinite
                        // The caret rests lit 10 s after the last key (src/common/caretrest.h)
                        onRunningChanged: if (!running) caret.opacity = 1
                        NumberAnimation { to: 1; duration: 0 }
                        PauseAnimation { duration: 530 }
                        NumberAnimation { to: 0; duration: 0 }
                        PauseAnimation { duration: 530 }
                    }
                }
            }
            Text {
                anchors.fill: input
                visible: input.text === "" && !input.preeditText
                text: ws.editing >= 0 ? qsTr("Line %1 · Enter saves, Esc cancels").arg(ws.editing + 1)
                                      : "15% of 240 · 3 ft in cm · d/dx x^3"
                elide: Text.ElideRight
                color: ws.faint(0.45)
                font: input.font
            }
        }
        // its answer, live
        Text {
            id: previewText
            anchors.top: inputRow.bottom; anchors.topMargin: 2
            anchors.right: parent.right
            width: parent.width
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            readonly property var r: ws.draftResult
            readonly property string kind: r ? r.kind : ""
            text: !ws.drafting ? " " : (!r ? "…" : (kind === "error" ? r.error
                  : (kind === "empty" || kind === "comment" ? " " : (kind === "function" ? r.result : "= " + r.result)
                     + (r.note ? "   " + r.note : ""))))
            color: ws.faint(kind === "error" ? 0.8 : 0.6)
            font.family: ws.family
            font.pixelSize: Math.round(ws.size * 1.15)
        }
    }
}
