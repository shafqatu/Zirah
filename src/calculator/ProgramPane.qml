import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// Program, on the computer's LCD: a small language for numbers, lists and
// tables of numbers, with if/for/while, functions and plots. The program
// (line numbers, keywords marked, % comments faint), its variables, what it
// printed with a >> line to try one command in the kept workspace, and what
// it plotted. A mistake marks its line and says what's wrong. Programs run
// on their own thread (Calc.runProgram); the text is kept across starts, and
// opens and saves as plain text (.calc).
Item {
    id: pane
    property ContextMenu menu: null
    signal toast(string text)
    signal confirm(string title, string body, string action, var accept)
    readonly property var t: Theme.t
    readonly property color ink: Look.ink(t)
    readonly property color glass: Look.glass(t)
    readonly property bool mono: t.style === "mono"
    readonly property string family: Look.lcdFont
    readonly property real size: Theme.fs(14)
    function faint(k) { return Qt.rgba(ink.r, ink.g, ink.b, k) }

    property string path: ""                // the file it came from or was saved to
    property string savedText: ""           // as it was opened or saved: what's changed since
    property int markedLine: 0              // the mistake's line, until the program is changed
    property var commands: []               // the >> line's earlier commands, newest last
    property int recalled: -1
    readonly property string fileName: path === "" ? "" : path.split("/").pop()
    readonly property bool dirty: edit.text !== savedText && edit.text.trim() !== ""
    readonly property bool running: Calc.programRunning
    readonly property alias text: edit.text

    Component.onCompleted: {
        const saved = Calc.savedProgram()
        edit.text = saved.text || ""
        path = saved.path || ""
        savedText = edit.text
        if (Calc.demo && edit.text !== "") Qt.callLater(run)
    }
    Timer { id: keepTimer; interval: 700; onTriggered: Calc.saveProgram(edit.text, pane.path) }
    Connections {
        target: Calc
        function onProgramChanged() {
            if (Calc.programErrorLine !== pane.markedLine) {
                pane.markedLine = Calc.programErrorLine
                if (pane.markedLine > 0) pane.showLine(pane.markedLine)
            }
        }
        function onProgramFileChosen(save, chosen) {
            if (save) pane.saveTo(chosen)
            else pane.openFrom(chosen)
        }
    }

    // ---- commands (the buttons, the keys and the window's list: Main.qml run()) ----
    function run() { markedLine = 0; Calc.runProgram(edit.text) }
    function stop() { Calc.stopProgram() }
    function focusEditor() { edit.forceActiveFocus() }
    function load(text, from) {
        edit.text = text
        path = from
        savedText = text
        markedLine = 0
        edit.cursorPosition = 0
        flick.contentY = 0
        Calc.saveProgram(edit.text, path)
    }
    function replacing(then) {
        if (!dirty) { then(); return }
        confirm(qsTr("Replace your program?"),
                fileName !== "" ? qsTr("Your changes to %1 aren't saved.").arg(fileName) : qsTr("Your program isn't saved."),
                qsTr("Replace"), then)
    }
    function openExamples(from) {
        if (!menu) return
        const list = Calc.programExamples
        const p = from.mapToItem(menu, 0, from.height + 4)
        menu.menuWidth = 240
        menu.openAt(p.x, p.y, list.map((e, i) => ({ id: "prog:example:" + i, label: e.title })), false)
    }
    function action(id) {
        if (id.startsWith("prog:example:")) {
            const e = Calc.programExamples[parseInt(id.slice(13))]
            if (e) replacing(() => { pane.load(e.text, ""); pane.focusEditor() })
        } else if (id === "prog:open") {
            replacing(() => Calc.chooseProgramFile(false, ""))
        } else if (id === "prog:save") {
            if (path.startsWith("/")) saveTo(path)
            else Calc.chooseProgramFile(true, fileName)
        } else if (id === "prog:saveAs") {
            Calc.chooseProgramFile(true, fileName)
        } else if (id === "prog:run") {
            run()
        } else if (id === "prog:stop") {
            stop()
        }
    }
    function openFrom(file) {
        const r = Calc.readProgramFile(file)
        if (!r.ok) { toast(r.error); return }
        load(r.text, file)
        focusEditor()
    }
    function saveTo(file) {
        const r = Calc.writeProgramFile(file, edit.text)
        if (!r.ok) { toast(r.error); return }
        path = r.path
        savedText = edit.text
        Calc.saveProgram(edit.text, path)
        toast(qsTr("Saved %1").arg(fileName))
    }
    // The editor shows a line (a mistake's)
    function showLine(n) {
        const y = (n - 1) * editor.lineH
        if (y < flick.contentY || y + editor.lineH > flick.contentY + flick.height)
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, y - flick.height / 3))
    }

    // ---- the editor's keys ----
    function indent(back) {
        const all = edit.text, s = edit.selectionStart, e = edit.selectionEnd
        if (!back && s === e) { edit.insert(s, "  "); return }
        const a = all.lastIndexOf("\n", s - 1) + 1
        let b = all.indexOf("\n", e > s ? e - 1 : e)
        if (b < 0) b = all.length
        const block = all.slice(a, b).split("\n").map(l => back ? l.replace(/^ {1,2}/, "") : "  " + l).join("\n")
        edit.remove(a, b)
        edit.insert(a, block)
        if (e > s) edit.select(a, a + block.length)
        else edit.cursorPosition = Math.max(a, s - (all.slice(a, b).length - block.length))
    }
    // Enter keeps the line's indent, and goes in one step after if, for, while, function, else;
    // a line of end, else or elseif first goes back out to where its if, for… began
    readonly property var opens: /^\s*(if|for|while|function|else|elseif)\b/
    function newLine() {
        const all = edit.text, at = edit.cursorPosition
        const lineStart = all.lastIndexOf("\n", at - 1) + 1
        let line = all.slice(lineStart, at)
        let lead = line.match(/^\s*/)[0]
        if (edit.selectionStart === edit.selectionEnd && /^ {2}\s*(end|else|elseif)\b/.test(line)) {
            // (only while it still sits as deep as the lines above it: one already moved stays put)
            let p = lineStart - 1, above = ""
            while (p > 0) {
                const s = all.lastIndexOf("\n", p - 1) + 1, l = all.slice(s, p)
                if (l.trim() !== "") { above = l; break }
                p = s - 1
            }
            const aboveLead = above.match(/^\s*/)[0].length
            const opener = pane.opens.test(above) && !/\bend\s*;?\s*$/.test(above)
            if (lead.length > (opener ? aboveLead : aboveLead - 2)) {
                edit.remove(lineStart, lineStart + 2)
                lead = lead.slice(2); line = line.slice(2)
            }
        }
        if (pane.opens.test(line) && !/\bend\s*;?\s*$/.test(line)) lead += "  "
        edit.remove(edit.selectionStart, edit.selectionEnd)
        edit.insert(edit.cursorPosition, "\n" + lead)
    }

    // ---- the heading ----
    Item {
        id: header
        width: parent.width
        height: 26
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            PaneTitle { word: qsTr("Program") }
            Text {
                anchors.baseline: parent.children[0].baseline
                text: pane.fileName + (pane.dirty && pane.fileName !== "" ? " •" : "")
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(15)
            }
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            LcdButton {
                id: examplesButton
                text: qsTr("Examples") + " ▾"
                name: qsTr("Examples")
                enabled: Calc.programExamples.length > 0
                onClicked: pane.openExamples(examplesButton)
            }
            LcdButton {
                command: "prog:open"
                tip: qsTr("Open")          // (Open Program, Ctrl+O)
                text: qsTr("Open")
                onClicked: pane.action("prog:open")
            }
            LcdButton {
                command: "prog:save"
                tip: qsTr("Save")          // (Save Program, Ctrl+S)
                text: qsTr("Save")
                onClicked: pane.action("prog:save")
            }
            LcdButton {
                command: pane.running ? "prog:stop" : "prog:run"
                text: pane.running ? "■ " + qsTr("Stop") + " Esc" : "▶ " + qsTr("Run") + " F5"
                name: pane.running ? qsTr("Stop") : qsTr("Run")
                bold: true
                onClicked: pane.running ? pane.stop() : pane.run()
            }
        }
    }

    // ---- the program ----
    Rectangle {
        id: editor
        anchors.top: header.bottom; anchors.topMargin: 8
        width: parent.width
        height: Math.round((pane.height - header.height) * 0.5)
        color: "transparent"
        border.width: edit.activeFocus ? 2 : 1
        border.color: edit.activeFocus ? pane.ink : pane.faint(0.35)
        readonly property real lineH: edit.lineCount > 0 ? edit.contentHeight / edit.lineCount : fm.height
        FontMetrics { id: fm; font: edit.font }
        Flickable {
            id: flick
            anchors.fill: parent; anchors.margins: 6
            clip: true
            contentWidth: Math.max(width, gutter.width + edit.contentWidth + 16)
            contentHeight: Math.max(edit.contentHeight, height)
            boundsBehavior: Flickable.StopAtBounds
            interactive: false
            WheelHandler {
                // Qt on Wayland reports every wheel as a touchpad's
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => {
                    const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                    const dx = e.pixelDelta.x !== 0 ? e.pixelDelta.x : e.angleDelta.x / 120 * 60
                    flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
                    flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - dx))
                }
            }
            // keep the cursor in view
            function follow(r) {
                const x = gutter.width + 8 + r.x, y = r.y
                if (y < contentY) contentY = y
                else if (y + r.height > contentY + height) contentY = y + r.height - height
                if (x < contentX + gutter.width + 8) contentX = Math.max(0, x - gutter.width - 8)
                else if (x + 8 > contentX + width) contentX = x + 8 - width
            }
            // the mistake's line, inverted
            Rectangle {
                visible: pane.markedLine > 0
                x: -6; y: (pane.markedLine - 1) * editor.lineH
                width: flick.contentWidth + 12; height: editor.lineH
                color: pane.ink
            }
            Column {
                id: gutter
                width: Math.max(26, fm.advanceWidth("0000"))
                Repeater {
                    model: edit.lineCount
                    delegate: Text {
                        required property int index
                        width: gutter.width; height: editor.lineH
                        horizontalAlignment: Text.AlignRight
                        verticalAlignment: Text.AlignVCenter
                        text: index + 1
                        color: index + 1 === pane.markedLine ? pane.glass : pane.faint(0.45)
                        font.family: pane.family; font.pixelSize: pane.size - 1
                    }
                }
            }
            TextEdit {
                id: edit
                x: gutter.width + 8
                width: Math.max(flick.width - x, contentWidth + 8)
                // the whole box, not only its lines: a click under the last line
                // (in an empty program, anywhere below the first) types here too
                height: Math.max(flick.height, contentHeight)
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.NoWrap
                // (native text: the keywords' bold is drawn; IBM 3270 has no bold face of its own)
                renderType: TextEdit.NativeRendering
                selectByMouse: true
                persistentSelection: true
                color: pane.ink
                selectionColor: pane.ink
                selectedTextColor: pane.glass
                font.family: pane.family
                font.pixelSize: pane.size
                tabStopDistance: fm.advanceWidth("  ")
                Accessible.name: qsTr("Program")
                // (the marks' own changes come here too: only a change to the words counts)
                property string lastText: ""
                onTextChanged: {
                    if (text === lastText) return
                    const typed = lastText !== "" && activeFocus
                    lastText = text
                    if (typed && pane.markedLine > 0) pane.markedLine = 0
                    keepTimer.restart()
                }
                onCursorRectangleChanged: flick.follow(cursorRectangle)
                Keys.onPressed: (e) => {
                    const ctrl = (e.modifiers & Qt.ControlModifier) !== 0
                    if (e.key === Qt.Key_F5 || (ctrl && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter))) { pane.run(); e.accepted = true }
                    else if (e.key === Qt.Key_Escape && pane.running) { pane.stop(); e.accepted = true }
                    else if (e.key === Qt.Key_Tab && !ctrl) { pane.indent(false); e.accepted = true }
                    else if (e.key === Qt.Key_Backtab) { pane.indent(true); e.accepted = true }
                    else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !ctrl && !(e.modifiers & Qt.ShiftModifier)) { pane.newLine(); e.accepted = true }
                }
                cursorDelegate: Rectangle {
                    width: 2
                    color: pane.ink
                    visible: edit.activeFocus
                }
            }
            // the keywords again, a pixel to the right: bold
            TextEdit {
                id: boldPass
                visible: edit.selectedText === ""      // (selected words are inverted)
                x: edit.x + 1; y: edit.y
                width: edit.width
                text: edit.text
                readOnly: true
                enabled: false
                activeFocusOnPress: false
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.NoWrap
                renderType: TextEdit.NativeRendering
                color: "transparent"
                font: edit.font
                tabStopDistance: edit.tabStopDistance
                Accessible.ignored: true
            }
            ProgramMarks {
                document: boldPass.textDocument
                keywordsOnly: true
                ink: pane.ink
                faint: pane.faint(0.55)
                glass: pane.glass
                errorLine: pane.markedLine
            }
            Text {
                x: edit.x
                visible: edit.text === "" && !edit.activeFocus
                width: flick.width - x
                wrapMode: Text.Wrap
                text: qsTr("Write a program here, or pick one from Examples.")
                color: pane.faint(0.5)
                font: edit.font
            }
            ProgramMarks {
                document: edit.textDocument
                ink: pane.ink
                faint: pane.faint(0.55)
                glass: pane.glass
                errorLine: pane.markedLine
            }
        }
    }

    // ---- its variables ----
    Item {
        id: vars
        anchors.top: editor.bottom; anchors.topMargin: 10
        width: parent.width
        height: 24
        clip: true
        Row {
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: Calc.caps(qsTr("Variables"))
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(13); font.bold: true
                Accessible.role: Accessible.Heading
            }
            Repeater {
                model: Calc.programVariables
                delegate: LcdButton {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    outlined: true
                    size: Theme.fs(12)
                    text: modelData.name + " " + modelData.rows + "×" + modelData.cols + " " + modelData.preview
                    onClicked: { commandLine.text = commandLine.text + modelData.name; commandLine.forceActiveFocus() }
                }
            }
        }
    }

    // ---- what it printed, and the >> line ----
    Rectangle {
        id: outBox
        anchors.top: vars.bottom; anchors.topMargin: 10
        anchors.bottom: parent.bottom
        width: Math.round(parent.width * 0.48)
        color: "transparent"
        border.width: commandLine.activeFocus ? 2 : 1
        border.color: commandLine.activeFocus ? pane.ink : pane.faint(0.35)
        // a click anywhere here is for the >> line
        MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: commandLine.forceActiveFocus() }
        ListView {
            id: output
            x: 6; y: 6
            width: parent.width - 12
            // (the >> line follows what was printed, as in a terminal)
            height: Math.min(contentHeight, parent.height - 14 - commandRow.height)
            clip: true
            model: Calc.programOutput
            boundsBehavior: Flickable.StopAtBounds
            interactive: false
            onCountChanged: Qt.callLater(positionViewAtEnd)
            Accessible.name: qsTr("Output")
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => {
                    const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                    output.contentY = Math.max(output.originY, Math.min(output.originY + output.contentHeight - output.height, output.contentY - dy))
                }
            }
            delegate: Text {
                required property var modelData
                width: output.width
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere   // (a long word or number still breaks)
                text: modelData.text
                color: modelData.kind === "in" ? pane.faint(0.75) : pane.ink
                font.family: pane.family
                font.pixelSize: pane.size - 1
                font.bold: modelData.kind === "error"
            }
        }
        Item {
            id: commandRow
            x: 6
            y: output.y + output.height + 2
            width: parent.width - 12
            height: Math.ceil(commandLine.contentHeight) + 2
            Text {
                id: commandPrompt
                text: ">>"
                color: pane.ink
                font: commandLine.font
            }
            TextInput {
                id: commandLine
                anchors.left: commandPrompt.right; anchors.leftMargin: 6
                anchors.right: parent.right
                clip: true
                color: pane.ink
                selectionColor: pane.ink
                selectedTextColor: pane.glass
                selectByMouse: true
                font.family: pane.family
                font.pixelSize: pane.size - 1
                Accessible.name: qsTr("Command")
                Keys.onReturnPressed: send()
                Keys.onEnterPressed: send()
                Keys.onUpPressed: recall(1)
                Keys.onDownPressed: recall(-1)
                Keys.onEscapePressed: (e) => { if (pane.running) pane.stop(); else if (text !== "") text = ""; else e.accepted = false }
                Keys.onPressed: (e) => { if (e.key === Qt.Key_F5) { pane.run(); e.accepted = true } }
                function send() {
                    const cmd = text.trim()
                    if (cmd === "") return
                    pane.commands = pane.commands.concat([cmd]).slice(-100)
                    pane.recalled = -1
                    text = ""
                    Calc.runCommand(cmd)
                }
                function recall(step) {
                    const list = pane.commands
                    const next = Math.max(-1, Math.min(list.length - 1, pane.recalled + step))
                    if (next === pane.recalled) return
                    pane.recalled = next
                    text = next < 0 ? "" : list[list.length - 1 - next]
                    cursorPosition = length
                }
                cursorDelegate: Rectangle {
                    width: Math.max(3, Math.round(commandLine.font.pixelSize * 0.45))
                    color: Qt.rgba(pane.ink.r, pane.ink.g, pane.ink.b, 0.72)
                    visible: commandLine.activeFocus
                }
            }
            // (where the cursor waits when the line doesn't have the keyboard)
            Rectangle {
                visible: !commandLine.activeFocus && commandLine.text === ""
                anchors.left: commandLine.left
                anchors.verticalCenter: commandLine.verticalCenter
                width: Math.max(3, Math.round(commandLine.font.pixelSize * 0.45)); height: commandLine.font.pixelSize
                color: pane.faint(0.6)
            }
        }
    }

    // ---- what it plotted ----
    Rectangle {
        id: plotBox
        anchors.top: vars.bottom; anchors.topMargin: 10
        anchors.bottom: parent.bottom
        anchors.left: outBox.right; anchors.leftMargin: 10
        anchors.right: parent.right
        color: "transparent"
        border.width: 1
        border.color: pane.faint(0.35)
        readonly property var fig: Calc.programFigure
        readonly property bool has: !!fig.series
        Row {
            id: plotTitle
            x: 6; y: 4
            width: parent.width - 12
            readonly property string text: plotWord.text + plotRest.text
            Text {
                id: plotWord
                text: Calc.caps(qsTr("Plot"))
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(12)
            }
            Text {
                id: plotRest
                width: plotTitle.width - plotWord.width
                elide: Text.ElideRight
                // (the program's own title stays as it wrote it)
                text: plotBox.has ? (plotBox.fig.title ? "  " + plotBox.fig.title
                                                       : "  " + plotBox.fig.series.map(s => s.label).filter(l => l).join(", "))
                                  : " · " + qsTr("nothing yet")
                color: pane.ink
                font.family: pane.family; font.pixelSize: Theme.fs(12)
            }
        }
        Plot {
            id: figure
            visible: plotBox.has
            x: 4; anchors.top: plotTitle.bottom; anchors.topMargin: 4
            width: parent.width - 8
            anchors.bottom: parent.bottom; anchors.bottomMargin: 4
            showFigure: true
            gridColor: pane.faint(0.38)
            gridStyle: 2
            axisColor: pane.faint(0.9)
            labelColor: pane.faint(0.8)
            inkColor: pane.ink
            noColour: pane.mono
            markFill: pane.glass
            fontFamily: pane.family
            fontSize: Theme.fs(12)
            Accessible.role: Accessible.Graphic
            Accessible.name: plotTitle.text
        }
        MouseArea {
            anchors.fill: figure
            enabled: plotBox.has
            acceptedButtons: Qt.LeftButton
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            property point last
            onPressed: (e) => last = Qt.point(e.x, e.y)
            onPositionChanged: (e) => { if (pressed) { figure.pan(e.x - last.x, e.y - last.y); last = Qt.point(e.x, e.y) } }
            onDoubleClicked: figure.resetView()
        }
        WheelHandler {
            id: figureWheel
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            target: null
            enabled: plotBox.has
            onWheel: (e) => {
                const steps = e.angleDelta.y !== 0 ? e.angleDelta.y : e.pixelDelta.y * 2
                figure.zoomAt(figureWheel.point.position.x - figure.x, figureWheel.point.position.y - figure.y, Math.pow(1.0016, -steps))
            }
        }
    }
}
