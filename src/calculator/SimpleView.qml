import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Calculator

// The simple calculator: the sum so far over the big answer (with the last
// result above), a 4 × 5 keypad, and the way into the advanced layout.
// Percentages work the way people expect: 240 + 15% = 276, 240 − 15% = 204,
// 240 × 15% = 36 (libqalculate reads them like that). Typing works too.
Item {
    id: view
    signal moreClicked()
    signal earlierClicked(Item from)
    signal toast(string text)
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    // The sum as tokens: { n: "186" } (a number, maybe "−5" or "15%") or { op: "+" }
    property var tokens: []
    property bool fresh: false             // the number shown is an answer: a digit starts over
    property string earlier: Calc.history.length ? Calc.history[0].expr + " = " + Calc.history[0].result : ""
    property string answer: "0"
    property string answerPlain: "0"
    property string error: ""
    property bool waitingToFinish: false   // = pressed before the answer arrived
    property string flash: ""

    readonly property string exprText: tokens.map(k => k.op !== undefined ? k.op : prettyNumber(k.n)).join(" ")
    readonly property string engineText: tokens.map((k, i) => {
        if (k.op !== undefined) return ({ "×": "*", "÷": "/", "−": "-", "+": "+" })[k.op]
        const n = k.n.replace("−", "-")
        if (n === "-") return ""
        return n.startsWith("-") && i > 0 ? "(" + n + ")" : n
    }).join(" ")
    readonly property bool showsSum: tokens.length > 1 || (tokens.length === 1 && tokens[0].n.endsWith("%"))

    onEngineTextChanged: Calc.evaluateSimple(engineText)
    Component.onCompleted: {
        if (Calc.demo) tokens = [{ n: "186" }, { op: "+" }, { n: "42.50" }]
        Calc.evaluateSimple(engineText)
    }
    Connections {
        target: Calc
        function onSimpleChanged() {
            const r = Calc.simple
            if (r.expr !== view.engineText) return
            view.error = r.error || ""
            if (!r.error) {
                view.answer = view.money(r.display)
                view.answerPlain = r.plain
            }
            if (view.waitingToFinish) { view.waitingToFinish = false; view.finish() }
        }
    }

    // ---- numbers as shown ---------------------------------------------------------
    function superscript(s) {
        const sup = "⁰¹²³⁴⁵⁶⁷⁸⁹"
        return s.split("").map(ch => ch === "-" || ch === "+" ? (ch === "-" ? "⁻" : "") : sup[parseInt(ch)]).join("")
    }
    function prettyNumber(n) {
        let s = n, sign = "", pct = ""
        if (s.startsWith("−") || s.startsWith("-")) { sign = "−"; s = s.slice(1) }
        if (s.endsWith("%")) { pct = "%"; s = s.slice(0, -1) }
        const e = s.indexOf("E")
        if (e >= 0) return sign + s.slice(0, e) + " × 10" + superscript(s.slice(e + 1)) + pct
        const dot = s.indexOf(".")
        const whole = dot >= 0 ? s.slice(0, dot) : s
        return sign + whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",") + (dot >= 0 ? s.slice(dot) : "") + pct
    }
    // 186 + 42.50 = 228.50, not 228.5: amounts of money keep their pence
    function money(display) {
        const cents = tokens.some(k => k.n !== undefined && /\.\d\d%?$/.test(k.n))
        if (!cents || !/^−?[\d,]+(\.\d)?$/.test(display)) return display
        return display.indexOf(".") < 0 ? display + ".00" : display + "0"
    }

    // ---- keys -----------------------------------------------------------------
    function last() { return tokens.length ? tokens[tokens.length - 1] : null }
    function start() {
        const list = fresh ? [] : tokens.slice()
        fresh = false
        return list
    }
    function digit(d) {
        const list = start()
        const k = list.length ? list[list.length - 1] : null
        if (k && k.n !== undefined) {
            if (k.n.endsWith("%") || k.n.indexOf("E") >= 0) return
            if (k.n.replace(/[^0-9]/g, "").length >= 16) return
            list[list.length - 1] = { n: k.n === "0" ? d : (k.n === "−0" ? "−" + d : k.n + d) }
        } else {
            list.push({ n: d })
        }
        tokens = list
    }
    function point() {
        const list = start()
        const k = list.length ? list[list.length - 1] : null
        if (k && k.n !== undefined) {
            if (k.n.indexOf(".") >= 0 || k.n.endsWith("%") || k.n.indexOf("E") >= 0) return
            list[list.length - 1] = { n: (k.n === "−" ? "−0" : k.n) + "." }
        } else {
            list.push({ n: "0." })
        }
        tokens = list
    }
    function operator(o) {
        fresh = false
        const list = tokens.slice()
        const k = list.length ? list[list.length - 1] : null
        if (!k) {
            if (o === "−") list.push({ n: "−" })
            else list.push({ n: "0" }, { op: o })
        } else if (k.op !== undefined) {
            list[list.length - 1] = { op: o }
        } else if (k.n === "−") {
            return
        } else {
            list.push({ op: o })
        }
        tokens = list
    }
    function percent() {
        fresh = false
        const k = last()
        if (!k || k.n === undefined || k.n.endsWith("%") || k.n === "−") return
        const list = tokens.slice()
        list[list.length - 1] = { n: k.n + "%" }
        tokens = list
    }
    function negate() {
        fresh = false
        const list = tokens.slice()
        const k = last()
        if (!k || k.op !== undefined) list.push({ n: "−" })
        else list[list.length - 1] = { n: k.n.startsWith("−") ? k.n.slice(1) : "−" + k.n }
        tokens = list.filter(x => x.n !== "")
    }
    function backspace() {
        if (fresh) { clearAll(); return }
        const list = tokens.slice()
        const k = last()
        if (!k) return
        if (k.op !== undefined) list.pop()
        else {
            const n = k.n.slice(0, -1)
            if (n === "" || n === "−") list.pop()
            else list[list.length - 1] = { n: n }
        }
        tokens = list
    }
    function clearAll() {
        if (tokens.length === 0) earlier = ""
        tokens = []
        fresh = false
        error = ""
    }
    function equals() {
        if (Calc.simple.expr === engineText) finish()
        else waitingToFinish = true
    }
    function finish() {
        if (!showsSum || error !== "") return
        const sum = exprText
        Calc.addHistory(sum, answer)
        earlier = sum + " = " + answer
        tokens = [{ n: answerPlain.replace("-", "−") }]
        fresh = true
    }
    // The answer of a history entry, ready to use
    function useNumber(text) {
        const n = String(text).replace(/,/g, "").replace(/\s/g, "")
        if (!/^[−-]?\d*\.?\d+([eE][−-]?\d+)?$/.test(n)) return false
        tokens = [{ n: n.replace("-", "−").replace("e", "E") }]
        fresh = true
        return true
    }
    function paste(text) {
        const s = String(text).trim().replace(/(\d),(\d\d\d)/g, "$1$2")
        if (useNumber(s)) return
        const parts = s.match(/\d*\.?\d+%?|[+\-−*×x\/÷]/g)
        if (!parts || parts.join("").replace(/\s/g, "") !== s.replace(/\s/g, "")) { view.toast(qsTr("That isn't a sum the keypad can take")); return }
        const list = []
        for (const p of parts) {
            if (/^[+\-−*×x\/÷]$/.test(p)) list.push({ op: ({ "+": "+", "-": "−", "−": "−", "*": "×", "×": "×", "x": "×", "/": "÷", "÷": "÷" })[p] })
            else list.push({ n: p })
        }
        tokens = list
        fresh = false
    }

    function press(label) {
        flash = label
        flashTimer.restart()
        switch (label) {
        case "C": clearAll(); break
        case "±": negate(); break
        case "%": percent(); break
        case "⌫": backspace(); break
        case ".": point(); break
        case "=": equals(); break
        case "+": case "−": case "×": case "÷": operator(label); break
        default: digit(label)
        }
    }
    Timer { id: flashTimer; interval: 130; onTriggered: view.flash = "" }

    focus: true
    Keys.onPressed: (e) => {
        if (e.modifiers & Qt.ControlModifier) {
            if (e.key === Qt.Key_C) { view.copyAnswer(); e.accepted = true }
            else if (e.key === Qt.Key_V) { view.pasteClipboard(); e.accepted = true }
            return
        }
        const ch = e.text
        if (/^[0-9]$/.test(ch)) press(ch)
        else if (ch === "." || ch === ",") press(".")
        else if (ch === "+") press("+")
        else if (ch === "-" || ch === "−") press("−")
        else if (ch === "*" || ch === "x" || ch === "X" || ch === "×") press("×")
        else if (ch === "/" || ch === "÷") press("÷")
        else if (ch === "%") press("%")
        else if (ch === "=" || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) press("=")
        else if (e.key === Qt.Key_Backspace) press("⌫")
        else if (e.key === Qt.Key_Escape || e.key === Qt.Key_Delete) press("C")
        else if (ch === "n" || ch === "N" || e.key === Qt.Key_F9) press("±")
        else return
        e.accepted = true
    }
    TextInput { id: pasteSink; visible: false }
    // Ctrl+C and Ctrl+V (and Edit › Copy the Answer, Paste in the window's list)
    function copyAnswer() { Clipboard.copy(view.error ? "" : view.answer.replace(/,/g, "")); view.toast(qsTr("Copied %1").arg(view.answer)) }
    function pasteClipboard() { pasteSink.text = ""; pasteSink.paste(); view.paste(pasteSink.text) }

    // ---- the display: a panel of its own, over the keypad's ---------------------------
    Panel {
        id: display
        width: parent.width
        height: col.implicitHeight + 30
        Column {
            id: col
            x: 18; y: 16
            width: parent.width - 36
            spacing: 4
            Text {
                id: earlierText
                width: parent.width
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideLeft
                text: view.earlier ? qsTr("Earlier: %1").arg(view.earlier) : " "
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12)
                MouseArea {
                    property string command: "history"
                    anchors.fill: parent
                    enabled: Calc.history.length > 0
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: view.earlierClicked(earlierText)
                }
                Accessible.name: qsTr("Earlier sums")
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideLeft
                text: view.showsSum ? view.exprText : " "
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(15)
            }
            Text {
                id: big
                width: parent.width
                height: Theme.fs(52)
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignBottom
                text: view.error !== "" ? view.error : (view.tokens.length === 1 && !view.showsSum && !view.fresh ? view.prettyNumber(view.tokens[0].n) : view.answer)
                color: view.error !== "" ? view.c.muted : view.c.text
                font.family: view.t.font
                font.pixelSize: view.error !== "" ? Theme.fs(24) : Theme.fs(44)
                font.weight: Font.Medium
                font.letterSpacing: -0.4
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.fs(16)
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Answer %1").arg(text)
            }
        }
    }

    // ---- the keypad ---------------------------------------------------------------
    readonly property var keys: [
        { label: "C", name: qsTr("Clear"), kind: "fn" }, { label: "±", name: qsTr("Change sign"), kind: "fn" },
        { label: "%", name: qsTr("Percent"), kind: "fn" }, { label: "÷", name: qsTr("Divide"), kind: "op" },
        { label: "7", kind: "digit" }, { label: "8", kind: "digit" }, { label: "9", kind: "digit" }, { label: "×", name: qsTr("Multiply"), kind: "op" },
        { label: "4", kind: "digit" }, { label: "5", kind: "digit" }, { label: "6", kind: "digit" }, { label: "−", name: qsTr("Subtract"), kind: "op" },
        { label: "1", kind: "digit" }, { label: "2", kind: "digit" }, { label: "3", kind: "digit" }, { label: "+", name: qsTr("Add", "sum"), kind: "op" },
        { label: "⌫", name: qsTr("Delete"), kind: "fn" }, { label: "0", kind: "digit" }, { label: ".", name: qsTr("Decimal point"), kind: "digit" },
        { label: "=", name: qsTr("Equals"), kind: "eq" }
    ]
    Panel {
        id: keypad
        kind: "side"
        anchors.top: display.bottom; anchors.topMargin: view.t.panelGap
        anchors.bottom: parent.bottom
        width: parent.width
        Grid {
            id: pad
            property bool upright: true      // (7 8 9 from the left, in every language)
            x: 11
            anchors.top: parent.top; anchors.topMargin: 11
            anchors.bottom: more.top; anchors.bottomMargin: 12
            width: parent.width - 22
            columns: 4
            spacing: 8
            readonly property real keyWidth: (width - 3 * spacing) / 4
            readonly property real keyHeight: (height - 4 * spacing) / 5
            Repeater {
                model: view.keys
                delegate: Key {
                    required property var modelData
                    width: pad.keyWidth; height: pad.keyHeight
                    label: modelData.label
                    name: modelData.name || modelData.label
                    kind: modelData.kind
                    lit: view.flash === modelData.label
                    onClicked: { view.press(modelData.label); view.forceActiveFocus() }
                }
            }
        }
        PushButton {
            id: more
            property string command: "advanced"
            x: 11
            anchors.bottom: parent.bottom; anchors.bottomMargin: 11
            width: parent.width - 22
            implicitHeight: 34
            text: qsTr("More: science, graphs and units ›")
            onClicked: view.moreClicked()
        }
    }
}
