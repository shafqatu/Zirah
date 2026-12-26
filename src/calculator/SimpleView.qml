import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Calculator
import "Look.js" as Look

// The simple calculator, as a desk calculator: one moulded body with a wide
// green LCD (the sum in dots over the number in seven-segment places), a
// memory row and big keys. The answer appears when = is pressed, not while
// typing. Percentages work the way people expect: 240 + 15% = 276,
// 240 − 15% = 204, 240 × 15% = 36 (libqalculate reads them like that).
// Typing works too, and tapping the LCD's top line opens the history.
Item {
    id: view
    signal moreClicked()
    signal earlierClicked(Item from)
    signal toast(string text)
    readonly property var t: Theme.t
    readonly property var pal: Look.palette(t)
    readonly property string family: t.font
    readonly property int places: 10

    // The sum as tokens: { n: "186" } (a number, maybe "−5" or "15%") or { op: "+" }
    property var tokens: []
    property bool fresh: false             // the number shown is an answer (or a recalled one): a digit starts over
    property string lastSum: ""            // the sum the answer shown is for
    property string answerPlain: "0"       // the answer, plain: 228.5, 1.2044E24
    property string answerShown: "0"       // as the segments show it: 228.50
    property string error: ""              // why there's no answer
    property bool waiting: false           // = pressed; the answer is on its way
    property string afterAnswer: ""        // "+" or "−": M+ or M− pressed on a sum, for when its answer comes
    property string flash: ""

    readonly property string exprText: tokens.map(k => k.op !== undefined ? k.op : prettyNumber(k.n)).join(" ")
    readonly property string engineText: tokens.map((k, i) => {
        if (k.op !== undefined) return ({ "×": "*", "÷": "/", "−": "-", "+": "+" })[k.op]
        const n = k.n.replace("−", "-")
        if (n === "-") return ""
        return n.startsWith("-") && i > 0 ? "(" + n + ")" : n
    }).join(" ")
    readonly property bool showsSum: tokens.length > 1 || (tokens.length === 1 && tokens[0].n.endsWith("%"))
    readonly property var lastNumber: {
        for (let i = tokens.length - 1; i >= 0; --i) if (tokens[i].n !== undefined) return tokens[i].n
        return "0"
    }
    // What the segments show: the number being typed, or the answer, or Error
    readonly property string segments: error !== "" ? "Error"
                                       : (fresh ? answerShown : prettyNumber(lastNumber.replace(/%$/, "")).replace("−", "-"))
    // The dots line: the reason for an error, the sum the answer is for, or the sum so far
    readonly property string dots: error !== "" ? error
                                   : (fresh && lastSum !== "" ? lastSum + " ="
                                      : (showsSum || (tokens.length > 1) ? exprText : ""))
    readonly property bool memoryHolds: Calc.memory !== ""

    Component.onCompleted: {
        if (Calc.demo) tokens = [{ n: "186" }, { op: "+" }, { n: "42.50" }]
    }
    Connections {
        target: Calc
        function onSimpleChanged() {
            const r = Calc.simple
            if (!view.waiting || r.expr !== view.engineText) return
            view.waiting = false
            if (r.error) {
                view.error = r.error
                view.afterAnswer = ""
                return
            }
            view.finish(r)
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
        if (e >= 0) return sign + s.slice(0, e) + "E" + s.slice(e + 1) + pct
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
    // Round a digit string to `keep` digits, half up: { digits, carry }
    function roundDigits(d, keep) {
        if (d.length <= keep) return { digits: d, carry: false }
        const a = d.slice(0, keep).split("").map(Number)
        if (Number(d[keep]) >= 5) {
            let i = a.length - 1
            while (i >= 0 && a[i] === 9) { a[i] = 0; --i }
            if (i < 0) return { digits: "1" + a.join(""), carry: true }
            a[i] += 1
        }
        return { digits: a.join(""), carry: false }
    }
    // A plain answer (228.5, -0.333333333333333333, 1.2044E24) in the LCD's ten
    // places: rounded to fit, or as a mantissa and exponent when it can't
    function fitPlaces(plain, cents) {
        let s = String(plain).trim().replace("−", "-")
        const neg = s.startsWith("-")
        if (neg) s = s.slice(1)
        let exp = 0
        const ei = s.search(/[eE]/)
        if (ei >= 0) { exp = parseInt(s.slice(ei + 1)) || 0; s = s.slice(0, ei) }
        if (!/^\d*\.?\d*$/.test(s) || s === "" || s === ".") return String(plain)
        const parts = s.split(".")
        const ip = parts[0] || "0", fp = parts[1] || ""
        // value = 0.digits × 10^point
        let digits, point
        if (/^0*$/.test(ip)) {
            const lead = fp.match(/^0*/)[0].length
            digits = fp.slice(lead)
            point = -lead + exp
        } else {
            const i = ip.replace(/^0+/, "")
            digits = i + fp
            point = i.length + exp
        }
        digits = digits.replace(/0+$/, "")
        if (digits === "") return "0"
        const room = places - (neg ? 1 : 0)
        const sign = neg ? "-" : ""
        // as it is, rounded to the places there are
        if (point <= room) {
            const intPlaces = Math.max(point, 1)
            const keep = point + room - intPlaces
            if (keep >= 3 || point > 0) {
                let r = roundDigits(digits, keep)
                let pt = point + (r.carry ? 1 : 0)
                let d = r.digits
                if (pt <= room) {
                    let whole, frac
                    if (pt > 0) {
                        while (d.length < pt) d += "0"
                        whole = d.slice(0, pt)
                        frac = d.slice(pt)
                    } else {
                        whole = "0"
                        frac = "0".repeat(-pt) + d
                    }
                    frac = frac.replace(/0+$/, "")
                    const decimals = room - Math.max(pt, 1)
                    if (cents && decimals >= 2 && frac.length < 2) frac = (frac + "00").slice(0, 2)
                    return sign + whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",") + (frac !== "" ? "." + frac : "")
                }
            }
        }
        // 1.2044E24
        let e = point - 1
        let ex = String(e)
        let keep = Math.max(1, room - 1 - ex.length)
        let r = roundDigits(digits, keep)
        if (r.carry) { e += 1; ex = String(e); keep = Math.max(1, room - 1 - ex.length); r = roundDigits(r.digits, keep) }
        const m = r.digits.replace(/0+$/, "") || "0"
        return sign + m[0] + (m.length > 1 ? "." + m.slice(1) : "") + "E" + ex
    }

    // ---- keys -----------------------------------------------------------------
    function last() { return tokens.length ? tokens[tokens.length - 1] : null }
    function start() {
        const list = fresh || error !== "" ? [] : tokens.slice()
        fresh = false
        error = ""
        return list
    }
    function digit(d) {
        const list = start()
        const k = list.length ? list[list.length - 1] : null
        if (k && k.n !== undefined) {
            if (k.n.endsWith("%") || k.n.indexOf("E") >= 0) return
            if (k.n.replace(/[^0-9]/g, "").length >= view.places) return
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
    // The answer shown, as a number to go on with
    function carryOn() {
        if (!fresh) return
        fresh = false
        tokens = [{ n: answerPlain.replace("-", "−") }]
    }
    function operator(o) {
        if (error !== "") { error = ""; fresh = false }
        carryOn()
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
        carryOn()
        const k = last()
        if (!k || k.n === undefined || k.n.endsWith("%") || k.n === "−") return
        const list = tokens.slice()
        list[list.length - 1] = { n: k.n + "%" }
        tokens = list
    }
    function negate() {
        carryOn()
        error = ""
        const list = tokens.slice()
        const k = last()
        if (!k || k.op !== undefined) list.push({ n: "−" })
        else list[list.length - 1] = { n: k.n.startsWith("−") ? k.n.slice(1) : "−" + k.n }
        tokens = list.filter(x => x.n !== "")
    }
    function backspace() {
        if (fresh || error !== "") { clearAll(); return }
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
        tokens = []
        fresh = false
        error = ""
        lastSum = ""
        waiting = false
        afterAnswer = ""
    }
    function equals() {
        if (error !== "" || fresh) return
        if (!showsSum) return
        waiting = true
        Calc.evaluateSimple(engineText)
    }
    function finish(r) {
        const sum = exprText
        const shown = money(r.display)
        const cents = tokens.some(k => k.n !== undefined && /\.\d\d%?$/.test(k.n))
        Calc.addHistory(sum, shown)
        lastSum = sum
        answerPlain = r.plain
        answerShown = fitPlaces(r.plain, cents)
        fresh = true
        if (afterAnswer !== "") {
            Calc.memoryAdd(r.plain, afterAnswer === "−")
            afterAnswer = ""
        }
    }
    // The number the display holds now, plain (for M+, M− and copying)
    function currentNumber() {
        if (fresh) return answerPlain
        const n = lastNumber.replace("−", "-").replace(/%$/, "")
        return n === "-" || n === "" ? "0" : (n.endsWith(".") ? n.slice(0, -1) : n)
    }
    function memory(op) {
        if (op === "MC") { Calc.memoryClear(); return }
        if (op === "MR") {
            if (!memoryHolds) return
            const m = Calc.memory.replace("-", "−")
            if (fresh || error !== "" || tokens.length === 0) {
                error = ""
                fresh = false
                tokens = [{ n: m }]
            } else {
                const list = tokens.slice()
                if (last().op !== undefined) list.push({ n: m })
                else list[list.length - 1] = { n: m }
                tokens = list
            }
            return
        }
        if (error !== "") return
        // M+ and M− on a sum work it out first, as = would
        if (showsSum && !fresh) {
            afterAnswer = op === "M−" ? "−" : "+"
            equals()
            return
        }
        Calc.memoryAdd(currentNumber(), op === "M−")
        if (!fresh && tokens.length) {
            // the number is done: the next digit starts a new one
            answerPlain = currentNumber()
            answerShown = segments
            lastSum = ""
            fresh = true
        }
    }
    // The answer of a history entry, ready to use
    function useNumber(text) {
        const n = String(text).replace(/,/g, "").replace(/\s/g, "")
        if (!/^[−-]?\d*\.?\d+([eE][−-]?\d+)?$/.test(n)) return false
        error = ""
        lastSum = ""
        tokens = []
        answerPlain = n.replace("−", "-").replace("e", "E")
        answerShown = fitPlaces(answerPlain, false)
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
        error = ""
        fresh = false
        lastSum = ""
        tokens = list
    }

    function press(label) {
        flash = label
        flashTimer.restart()
        switch (label) {
        case "C": case "AC": clearAll(); break
        case "±": negate(); break
        case "%": percent(); break
        case "⌫": backspace(); break
        case ".": point(); break
        case "=": equals(); break
        case "+": case "−": case "×": case "÷": operator(label); break
        case "MC": case "MR": case "M+": case "M−": memory(label); break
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
        else if (e.key === Qt.Key_Escape || e.key === Qt.Key_Delete) press("AC")
        else if (ch === "n" || ch === "N" || e.key === Qt.Key_F9) press("±")
        else return
        e.accepted = true
    }
    TextInput { id: pasteSink; visible: false }
    // Ctrl+C and Ctrl+V (and Edit › Copy Answer, Paste in the window's list)
    function copyAnswer() {
        if (error !== "") return
        const n = currentNumber()
        Clipboard.copy(n)
        view.toast(qsTr("Copied %1").arg(prettyNumber(n.replace("-", "−"))))
    }
    function pasteClipboard() { pasteSink.text = ""; pasteSink.paste(); view.paste(pasteSink.text) }

    // ---- the calculator -----------------------------------------------------------
    Body {
        anchors.fill: parent
        pal: view.pal
        brushed: view.t.style === "frosted" && !view.t.night
        Item {
            id: face
            anchors.fill: parent; anchors.margins: 16

            // the printed name and the solar strip
            Text {
                text: "ZIRAH"
                color: view.pal.print
                font.family: view.t.brandFont || "Sora"; font.pixelSize: 12; font.weight: Font.DemiBold; font.letterSpacing: 3
                Accessible.ignored: true
            }
            Text {
                y: 15
                width: parent.width - solar.width - 10
                elide: Text.ElideRight
                text: qsTr("10 DIGITS · TWO-LINE")
                color: view.pal.print; opacity: 0.8
                font.family: view.family; font.pixelSize: 8; font.letterSpacing: 1.2
                Accessible.ignored: true
            }
            Solar { id: solar; anchors.right: parent.right; y: 2; mono: view.pal.mono }

            Lcd {
                id: screen
                y: 36
                width: parent.width
                height: Math.round(Math.min(130, Math.max(100, view.height * 0.18)))
                kind: view.pal.lcd
                square: view.pal.square
                // M and the sum in dots: tap for the history
                Item {
                    id: topLine
                    x: 10; y: 8
                    width: parent.width - 20; height: 27
                    // (Terminus at its own 12 px: letters of 5 × 7 dots, as on a real LCD)
                    DotText {
                        anchors.fill: parent
                        text: view.memoryHolds ? "M" : ""
                        ink: screen.ink
                        ghost: 0.045
                        family: "Terminus (TTF)"; rows: 11; pixels: 12; pitch: 2.4
                        fallbackFamily: view.family
                        Accessible.ignored: true
                    }
                    DotText {
                        x: 24; width: parent.width - 24; height: parent.height
                        text: view.waiting ? view.exprText + " =" : view.dots
                        ink: screen.ink
                        ghosts: false
                        family: "Terminus (TTF)"; rows: 11; pixels: 12; pitch: 2.4
                        align: Qt.AlignRight
                        fallbackFamily: view.family
                    }
                    MouseArea {
                        id: historyMouse
                        property string command: "history"
                        anchors.fill: parent
                        enabled: Calc.history.length > 0
                        hoverEnabled: true
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: view.earlierClicked(topLine)
                    }
                    // (a click opens the earlier sums)
                    HoverTip { target: topLine; hovered: historyMouse.containsMouse; command: "history"; text: qsTr("History") }
                    Accessible.role: Accessible.Button
                    Accessible.name: (view.memoryHolds ? qsTr("Memory") + ", " : "") + (view.dots !== "" ? view.dots : qsTr("Earlier sums"))
                    Accessible.onPressAction: if (Calc.history.length > 0) view.earlierClicked(topLine)
                }
                SegDigits {
                    x: 12
                    anchors.top: topLine.bottom; anchors.topMargin: 2
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    width: parent.width - 24
                    digits: view.places
                    text: view.segments
                    ink: screen.ink
                    Accessible.role: Accessible.StaticText
                    Accessible.name: view.error !== "" ? view.error : qsTr("Answer %1").arg(view.segments)
                }
            }

            // ---- the keys ----
            readonly property var keys: [
                { label: "MC", name: qsTr("Memory clear"), kind: "mem" }, { label: "MR", name: qsTr("Memory recall"), kind: "mem" },
                { label: "M−", name: qsTr("Memory subtract"), kind: "mem" }, { label: "M+", name: qsTr("Memory add"), kind: "mem" },
                { label: "AC", name: qsTr("Clear"), kind: "clear", key: "Esc" }, { label: "±", name: qsTr("Change sign"), kind: "fn", key: "F9" },
                { label: "%", name: qsTr("Percent"), kind: "fn" }, { label: "÷", name: qsTr("Divide"), kind: "op", key: "/" },
                { label: "7", kind: "digit" }, { label: "8", kind: "digit" }, { label: "9", kind: "digit" }, { label: "×", name: qsTr("Multiply"), kind: "op", key: "*" },
                { label: "4", kind: "digit" }, { label: "5", kind: "digit" }, { label: "6", kind: "digit" }, { label: "−", name: qsTr("Subtract"), kind: "op", key: "-" },
                { label: "1", kind: "digit" }, { label: "2", kind: "digit" }, { label: "3", kind: "digit" }, { label: "+", name: qsTr("Add", "sum"), kind: "op" },
                { label: "⌫", name: qsTr("Delete"), kind: "fn", key: "Backspace" }, { label: "0", kind: "digit" }, { label: ".", name: qsTr("Decimal point"), kind: "digit" },
                { label: "=", name: qsTr("Equals"), kind: "eq", key: "Enter" }
            ]
            Grid {
                id: pad
                property bool upright: true      // (7 8 9 from the left, in every language)
                anchors.top: screen.bottom; anchors.topMargin: 14
                anchors.bottom: more.top; anchors.bottomMargin: 12
                width: parent.width
                columns: 4
                columnSpacing: 10; rowSpacing: 10
                LayoutMirroring.enabled: false
                LayoutMirroring.childrenInherit: true
                readonly property real kw: (width - 3 * columnSpacing) / 4
                readonly property real unit: (height - 5 * rowSpacing) / 5.6
                Repeater {
                    model: face.keys
                    delegate: CalcKey {
                        required property var modelData
                        required property int index
                        width: pad.kw
                        height: index < 4 ? pad.unit * 0.6 : pad.unit
                        label: modelData.label
                        name: modelData.name || modelData.label
                        // What a symbol key does, and its key on the keyboard
                        tip: modelData.name ? modelData.name + (modelData.key ? " (" + modelData.key + ")" : "") : ""
                        kind: modelData.kind
                        pal: view.pal
                        family: view.family
                        size: Math.round(Math.min(23, Math.max(16, pad.unit * 0.36)))
                        lit: view.flash === modelData.label || (modelData.label === "AC" && view.flash === "C")
                        onClicked: { view.press(modelData.label); view.forceActiveFocus() }
                    }
                }
            }
            CalcKey {
                id: more
                property string command: "advanced"
                anchors.bottom: parent.bottom
                width: parent.width; height: 34
                label: qsTr("More: science, graphs, programs ›")
                kind: "mem"
                pal: view.pal
                family: view.family
                size: 16
                onClicked: view.moreClicked()
            }
        }
    }
}
