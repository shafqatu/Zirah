import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// The calculator opened up: a scientific calculator beside a small computer.
// On the calculator's LCD, the worksheet, with its keys under it (they type
// into the worksheet's line; 2nd gives the amber functions). On the
// computer's screen Graph, Solve, Units, Bits (the Programmer) and Program,
// picked with the buttons at its foot, with a BUSY light (and Stop) and the
// RAD/DEG switch for both.
Item {
    id: adv
    property string tab: "graph"
    property ContextMenu menu: null
    signal simpleClicked()
    signal historyClicked(Item from)
    signal clearAsked()
    signal toast(string text)
    signal confirm(string title, string body, string action, var accept)
    readonly property var t: Theme.t
    readonly property var pal: Look.palette(t)
    readonly property string family: t.font
    readonly property alias worksheet: sheet
    readonly property alias graph: graphPane
    readonly property alias units: unitsPane
    readonly property alias solver: solvePane
    readonly property alias programs: programPane
    readonly property bool working: Calc.busy || Calc.programRunning

    // ---- the scientific calculator ------------------------------------------------
    property bool second: false
    property string flash: ""
    Timer { id: flashTimer; interval: 130; onTriggered: adv.flash = "" }
    function press(k) {
        flash = k.label
        flashTimer.restart()
        const two = second && k.second !== undefined
        if (k.label !== "2nd") second = false
        switch (k.label) {
        case "2nd": second = !second; sheet.focusInput(); return
        case "⌫": sheet.backspaceKey(); return
        case "AC": sheet.clearLine(); return
        case "=": sheet.submit(); return
        }
        sheet.typeText(two ? k.second : k.type)
    }
    // A key typed on the keyboard lights its key
    function typed(ch) {
        const map = { "*": "×", "/": "÷", "-": "−", "^": "^", "(": "(", ")": ")", "%": "%", ",": ",", ".": ".", "+": "+", "x": "x", "E": "E" }
        const label = /^[0-9]$/.test(ch) ? ch : map[ch]
        if (label) { flash = label; flashTimer.restart() }
    }

    Body {
        id: calc
        width: Math.round(Math.min(430, Math.max(360, adv.width * 0.39)))
        height: parent.height
        pal: adv.pal
        brushed: adv.t.style === "frosted" && !adv.t.night

        Text {
            x: 18; y: 14
            text: "ZIRAH"
            color: adv.pal.print
            font.family: adv.t.brandFont || "Sora"; font.pixelSize: 12; font.weight: Font.DemiBold; font.letterSpacing: 3
            Accessible.ignored: true
        }
        Text {
            x: 18; y: 29
            width: parent.width - 36 - topRight.width - 10
            elide: Text.ElideRight
            text: qsTr("SCIENTIFIC · WORKSHEET")
            color: adv.pal.print; opacity: 0.8
            font.family: adv.family; font.pixelSize: 8; font.letterSpacing: 1.2
            Accessible.ignored: true
        }
        Row {
            id: topRight
            anchors.right: parent.right; anchors.rightMargin: 18
            y: 16
            spacing: 14
            Text {
                id: historyWord
                property string command: "history"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("History")
                color: adv.pal.print
                font.family: adv.family; font.pixelSize: 11; font.weight: Font.DemiBold
                font.underline: historyMouse.containsMouse
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: adv.historyClicked(historyWord)
                MouseArea { id: historyMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: adv.historyClicked(historyWord) }
            }
            Solar { width: 60; height: 14; mono: adv.pal.mono }
        }

        Lcd {
            id: sheetLcd
            x: 14
            anchors.top: parent.top; anchors.topMargin: 46
            width: parent.width - 28
            anchors.bottom: pad.top; anchors.bottomMargin: 14
            kind: adv.pal.lcd
            square: adv.pal.square
            grain: true
            Worksheet {
                id: sheet
                anchors.fill: parent; anchors.margins: 12
                menu: adv.menu
                onToast: (text) => adv.toast(text)
                onClearAsked: adv.clearAsked()
                onKeyTyped: (ch) => adv.typed(ch)
            }
        }

        // label, kind, what it types, the 2nd function's label and what that types;
        // the tip says what a symbol key does (tip2: with 2nd on), and its key
        readonly property var keys: [
            [{ label: "2nd", kind: "mem", name: qsTr("Second functions") },
             { label: "sin", kind: "fn", type: "sin(", sub: "sin⁻¹", second: "asin(", tip: qsTr("Sine"), tip2: qsTr("Inverse sine") },
             { label: "cos", kind: "fn", type: "cos(", sub: "cos⁻¹", second: "acos(", tip: qsTr("Cosine"), tip2: qsTr("Inverse cosine") },
             { label: "tan", kind: "fn", type: "tan(", sub: "tan⁻¹", second: "atan(", tip: qsTr("Tangent"), tip2: qsTr("Inverse tangent") },
             { label: "ln", kind: "fn", type: "ln(", sub: "eˣ", second: "e^(", tip: qsTr("Natural logarithm"), tip2: qsTr("e to the power") },
             { label: "log", kind: "fn", type: "log10(", sub: "10ˣ", second: "10^(", tip: qsTr("Logarithm, base 10"), tip2: qsTr("10 to the power") }],
            [{ label: "x²", kind: "fn", type: "^2", sub: "x³", second: "^3", name: qsTr("Square", "x squared"), tip: qsTr("Square", "x squared"), tip2: qsTr("Cube") },
             { label: "√", kind: "fn", type: "sqrt(", sub: "∛", second: "cbrt(", name: qsTr("Square root"), tip2: qsTr("Cube root") },
             { label: "^", kind: "fn", type: "^", sub: "ˣ√", second: "root(", name: qsTr("Raise to a power"), tip: qsTr("Raise to a power"), tip2: qsTr("Nth root") },
             { label: "(", kind: "fn", type: "(" }, { label: ")", kind: "fn", type: ")" },
             { label: "π", kind: "fn", type: "π", sub: "e", second: "e", tip: qsTr("Pi"), tip2: qsTr("Euler’s number") }],
            [{ label: "7", kind: "digit", type: "7" }, { label: "8", kind: "digit", type: "8" }, { label: "9", kind: "digit", type: "9" },
             { label: "⌫", kind: "fn", name: qsTr("Delete"), key: "Backspace" }, { label: "AC", kind: "clear", name: qsTr("Clear"), key: "Esc" },
             { label: "x", kind: "fn", type: "x" }],
            [{ label: "4", kind: "digit", type: "4" }, { label: "5", kind: "digit", type: "5" }, { label: "6", kind: "digit", type: "6" },
             { label: "×", kind: "op", type: "×", name: qsTr("Multiply"), key: "*" }, { label: "÷", kind: "op", type: "÷", name: qsTr("Divide"), key: "/" },
             { label: ",", kind: "fn", type: ", " }],
            [{ label: "1", kind: "digit", type: "1" }, { label: "2", kind: "digit", type: "2" }, { label: "3", kind: "digit", type: "3" },
             { label: "+", kind: "op", type: " + ", name: qsTr("Add", "sum") }, { label: "−", kind: "op", type: " − ", name: qsTr("Subtract"), key: "-" },
             { label: "Ans", kind: "fn", type: "ans", name: qsTr("Previous answer") }],
            [{ label: "0", kind: "digit", type: "0" }, { label: ".", kind: "digit", type: ".", name: qsTr("Decimal point") },
             { label: "E", kind: "fn", type: "E", sub: "×10ⁿ", second: "×10^", tip: qsTr("Times ten to the power") },
             { label: "%", kind: "fn", type: "%", name: qsTr("Percent") }, { label: "=", kind: "eq", name: qsTr("Equals"), key: "Enter" },
             { label: "", kind: "fn" }]
        ]
        Grid {
            id: pad
            property bool upright: true
            x: 16
            anchors.bottom: simpleKey.top; anchors.bottomMargin: 12
            width: parent.width - 32
            height: Math.round(Math.min(310, Math.max(226, calc.height * 0.355)))
            columns: 6
            columnSpacing: 8; rowSpacing: 6
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            readonly property real kw: (width - 5 * columnSpacing) / 6
            readonly property real kh: (height - 5 * rowSpacing) / 6
            Repeater {
                model: [].concat.apply([], calc.keys)
                delegate: CalcKey {
                    required property var modelData
                    width: pad.kw; height: pad.kh
                    visible: modelData.label !== ""
                    label: modelData.label
                    name: modelData.name || modelData.tip || modelData.label
                    // (with 2nd on, what the amber function does)
                    readonly property string does: adv.second && modelData.tip2 ? modelData.tip2 : (modelData.tip || modelData.name || "")
                    tip: does !== "" ? does + (modelData.key ? " (" + modelData.key + ")" : "") : ""
                    sub: modelData.sub || ""
                    kind: modelData.kind
                    pal: adv.pal
                    family: adv.family
                    size: Math.round(Math.min(17, Math.max(13, pad.kh * 0.36)))
                    lit: adv.flash === modelData.label || (modelData.label === "2nd" && adv.second)
                    onClicked: adv.press(modelData)
                }
            }
        }
        CalcKey {
            id: simpleKey
            property string command: "simple"
            x: 16
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            width: parent.width - 32; height: 30
            label: qsTr("‹ Simple keypad")
            kind: "mem"
            pal: adv.pal
            family: adv.family
            size: 15
            onClicked: adv.simpleClicked()
        }
    }

    // ---- the small computer ---------------------------------------------------------
    Body {
        id: monitor
        anchors.left: calc.right; anchors.leftMargin: adv.t.panelGap + 6
        anchors.right: parent.right
        height: parent.height
        pal: adv.pal
        radius: adv.pal.square ? (adv.pal.mono ? 10 : 0) : 18
        Lcd {
            id: screen
            x: 14; y: 14
            width: parent.width - 28
            height: parent.height - 28 - foot.height
            kind: adv.pal.lcd
            square: adv.pal.square
            bezel: 10; radius: 6
            grain: true
            Item {
                id: pane
                anchors.fill: parent; anchors.margins: 14
                GraphPane { id: graphPane; anchors.fill: parent; visible: adv.tab === "graph" }
                SolvePane { id: solvePane; anchors.fill: parent; visible: adv.tab === "solve" }
                UnitsPane { id: unitsPane; anchors.fill: parent; visible: adv.tab === "units"; onToast: (text) => adv.toast(text) }
                ProgrammerPane { anchors.fill: parent; visible: adv.tab === "programmer" }
                ProgramPane {
                    id: programPane
                    anchors.fill: parent
                    visible: adv.tab === "program"
                    menu: adv.menu
                    onToast: (text) => adv.toast(text)
                    onConfirm: (title, body, action, accept) => adv.confirm(title, body, action, accept)
                }
            }
        }
        // the buttons along its foot, a light and the angle switch
        Item {
            id: foot
            x: 16
            anchors.bottom: parent.bottom; anchors.bottomMargin: 6
            width: parent.width - 32
            height: 62
            // (The light goes over the angle switch when the row is short: at the
            // narrowest window German "RECHNET" and Finnish "LASKEE" ran under the
            // last button, 25 Dec 2026; the buttons give way only while Stop shows)
            readonly property bool stacked: width - (busy.implicitWidth + 14 + footRight.width) - 16 < 5 * 60 + 4 * 8
            readonly property real rightUsed: footRight.width + (stacked ? 0 : busy.implicitWidth + 14)
            Row {
                id: tabRow
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Repeater {
                    model: [{ label: qsTr("Graph"), id: "graph" }, { label: qsTr("Solve"), id: "solve" }, { label: qsTr("Units"), id: "units" },
                            { label: qsTr("Bits"), id: "programmer", name: qsTr("Programmer") }, { label: qsTr("Program"), id: "program" }]
                    delegate: CalcKey {
                        required property var modelData
                        property string command: "tab:" + modelData.id
                        width: Math.floor(Math.max(44, Math.min(84, (foot.width - foot.rightUsed - 16 - 4 * 8) / 5)))
                        height: 36
                        label: modelData.label
                        name: modelData.name || modelData.label
                        kind: adv.tab === modelData.id ? "op" : "fn"
                        lit: adv.tab === modelData.id
                        pal: adv.pal
                        family: adv.family
                        size: 14
                        twoLines: true
                        Accessible.role: Accessible.PageTab
                        Accessible.checked: adv.tab === modelData.id
                        onClicked: adv.tab = modelData.id
                    }
                }
            }
            Led {
                id: busy
                x: foot.stacked ? footRight.x + slide.x + Math.round((slide.width - width) / 2) : footRight.x - 14 - width
                y: foot.stacked ? footRight.y + slide.y - 6 - height : Math.round((foot.height - height) / 2)
                pal: adv.pal; family: adv.family; label: qsTr("BUSY"); on: adv.working
            }
            Row {
                id: footRight
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: foot.stacked ? Math.round((busy.height + 6) / 2) : 0
                spacing: 14
                CalcKey {
                    property string command: "stop"
                    visible: adv.working
                    anchors.verticalCenter: parent.verticalCenter
                    width: 58; height: 28
                    label: qsTr("Stop")
                    kind: "clear"
                    pal: adv.pal
                    family: adv.family
                    size: 13
                    onClicked: { Calc.stop(); Calc.stopProgram() }
                }
                Slide {
                    id: slide
                    anchors.verticalCenter: parent.verticalCenter
                    pal: adv.pal
                    family: adv.family
                    second: Calc.degrees
                    name: qsTr("Degrees")
                    tip: Calc.degrees ? qsTr("Switch to radians") : qsTr("Switch to degrees")
                    onToggled: (on) => Calc.degrees = on
                }
            }
        }
    }
}
