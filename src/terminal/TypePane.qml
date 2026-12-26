import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's Looks › Type, in the Looks sheet and in Settings › Type: the
// font (each a live sample in itself), size, weight, line and letter
// spacing, joined symbols, bold in the bright colours, and the cursor: its
// shape, blinking (it stops after 10 s, as before), gliding and colour.
// "" / 0 in TerminalApp keep the theme's own (themeFont, themeSize…).
// The width comes from outside; implicitHeight is the content's.
Item {
    id: pane
    property string themeFont: ""         // the desktop's monospaced font
    property int themeSize: 13            // the theme's size, before zoom
    property real themeLineSpacing: 1.2
    property string themeCursor: "block"
    property var baseLook: null           // the desktop theme's look, for the scheme's own cursor colour
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property color accSoft: mono ? "transparent" : alpha(c.accent, t.dark ? 0.16 : 0.1)
    readonly property int labelW: Math.min(104, Math.round(width * 0.3))
    // The colours the page wears (the scheme in use over the theme's look)
    readonly property string savedScheme: TerminalApp.pairOn ? (Theme.night ? TerminalApp.nightScheme : TerminalApp.dayScheme) : TerminalApp.scheme
    readonly property var page: baseLook ? Looks.withScheme(baseLook, savedScheme, TerminalApp.ownSchemes) : null
    readonly property color pageBg: page ? (mono ? "#000000" : page.bg) : "#0F172A"
    readonly property color pageFg: page ? (mono ? "#FFFFFF" : page.fg) : "#E2E8F0"
    readonly property string family: TerminalApp.fontFamily !== "" ? TerminalApp.fontFamily : themeFont
    readonly property int size: TerminalApp.fontSize > 0 ? TerminalApp.fontSize : themeSize
    readonly property string sample: "ls -la ~/Projects  \u2192  0O1lI"
    readonly property var cursorColours: ["#3B82F6", "#22C55E", "#F59E0B", "#EF4444", "#A855F7", "#EC4899"]
    // The fonts: the desktop's first, then the others installed
    readonly property var fonts: [""].concat(TerminalApp.monoFonts().filter(f => f !== themeFont))
    property bool allFonts: false
    readonly property int fewFonts: 6
    readonly property var shownFonts: {
        if (allFonts || fonts.length <= fewFonts + 1) return fonts
        const few = fonts.slice(0, fewFonts)
        // The one in use is always there
        if (few.indexOf(TerminalApp.fontFamily) < 0 && fonts.indexOf(TerminalApp.fontFamily) >= 0) few[fewFonts - 1] = TerminalApp.fontFamily
        return few
    }
    implicitWidth: 376
    implicitHeight: col.implicitHeight
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Type", "lettering: font, size, spacing, cursor")

    function alpha(col, a) { const q = Qt.color(String(col)); return Qt.rgba(q.r, q.g, q.b, a) }
    function setSize(px) { TerminalApp.fontSize = Math.max(8, Math.min(40, px)) }
    function fmt(n, places) { return Number(n).toFixed(places) }

    component Ring: Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.t.appRadius === 0 ? 0 : 10
        color: "transparent"
        border.width: 2
        border.color: Theme.c.accent
    }

    // A word on the left, its control after it; under the word when there's
    // no room beside it (`need`: the control's own width)
    component Line: Item {
        id: line
        property string label: ""
        property real need: 0
        readonly property bool stack: need > width - pane.labelW - 10
        default property alias control: slot.data
        width: parent ? parent.width : 0
        height: stack ? word.implicitHeight + 4 + slot.height : Math.max(28, slot.height + 4)
        Text {
            id: word
            width: line.stack ? parent.width : pane.labelW
            y: line.stack ? 0 : (parent.height - height) / 2
            text: line.label
            elide: Text.ElideRight
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item {
            id: slot
            x: line.stack ? 0 : pane.labelW + 10
            y: line.stack ? word.implicitHeight + 4 : (parent.height - height) / 2
            width: parent.width - x
            height: childrenRect.height
        }
    }

    // A row of choices, reachable by Tab, Left and Right change it
    component Choice: Item {
        id: choice
        property var options: []
        property var current
        property string name: ""
        signal picked(var value)
        function step(d) {
            const i = options.findIndex(o => o.value === current)
            const j = Math.max(0, Math.min(options.length - 1, i + d))
            if (j !== i) picked(options[j].value)
        }
        width: seg.width; height: seg.height
        activeFocusOnTab: true
        Accessible.role: Accessible.PageTabList
        Accessible.name: name
        Keys.onLeftPressed: step(-1)
        Keys.onRightPressed: step(1)
        Segmented {
            id: seg
            options: choice.options
            current: choice.current
            onPicked: (v) => choice.picked(v)
        }
        Ring { visible: choice.activeFocus }
    }

    // A word on the left, a slider, its value on the right
    component SliderLine: Item {
        id: sl
        property string label: ""
        property string valueText: ""
        property real value: 0
        property real from: 0
        property real to: 1
        property real step: 0.1
        signal dragged(real v)
        width: parent ? parent.width : 0
        height: 28
        Text {
            width: pane.labelW
            anchors.verticalCenter: parent.verticalCenter
            text: sl.label
            elide: Text.ElideRight
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
        }
        ValueSlider {
            x: pane.labelW + 10
            width: parent.width - x - 62
            anchors.verticalCenter: parent.verticalCenter
            name: sl.label
            value: sl.value; from: sl.from; to: sl.to; step: sl.step
            onMoved: (v) => sl.dragged(v)
        }
        Text {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 52
            horizontalAlignment: Text.AlignRight
            text: sl.valueText
            textFormat: Text.PlainText
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
        }
    }

    // A switch with its words (and maybe a sample after them), the whole line pressable
    component SwitchLine: Item {
        id: line
        property bool checked: false
        property string text: ""
        property string detail: ""
        default property alias trailing: tail.data
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: Math.max(26, texts.implicitHeight, tail.childrenRect.height) + 6
        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        Accessible.description: detail
        Accessible.checked: checked
        Keys.onSpacePressed: toggled(!checked)
        Keys.onReturnPressed: toggled(!checked)
        Keys.onEnterPressed: toggled(!checked)
        Toggle {
            id: knob
            anchors.verticalCenter: parent.verticalCenter
            name: line.text
            Accessible.ignored: true      // (the line speaks for it)
            checked: line.checked
            onToggled: (on) => line.toggled(on)
        }
        Column {
            id: texts
            x: knob.width + 10
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (tail.childrenRect.width > 0 ? tail.childrenRect.width + 10 : 0)
            spacing: 1
            Text {
                width: parent.width
                text: line.text
                wrapMode: Text.Wrap
                color: pane.c.text
                font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: line.detail
                wrapMode: Text.Wrap
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        MouseArea { x: knob.width; width: parent.width - x; height: parent.height; cursorShape: Qt.PointingHandCursor; onClicked: line.toggled(!line.checked) }
        Item {
            id: tail
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width; height: childrenRect.height
        }
        Ring { visible: line.activeFocus; anchors.margins: -2 }
    }

    // One font: its name and a sample in itself
    component FontRow: Item {
        id: row
        required property var modelData
        required property int index
        readonly property string fam: modelData === "" ? pane.themeFont : modelData
        readonly property bool on: TerminalApp.fontFamily === modelData
        width: parent ? parent.width : 0
        height: 38
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: modelData === "" ? qsTr("The desktop’s (%1)").arg(pane.themeFont) : modelData
        Accessible.checked: on
        Keys.onReturnPressed: TerminalApp.fontFamily = modelData
        Keys.onEnterPressed: TerminalApp.fontFamily = modelData
        Keys.onSpacePressed: TerminalApp.fontFamily = modelData

        Rectangle {
            anchors.fill: parent
            color: row.on ? pane.accSoft : (rowMouse.containsMouse ? pane.c.hover : "transparent")
        }
        Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: pane.c.divider }
        // A radio button: a ring with a white middle when on
        Rectangle {
            id: radio
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14
            radius: pane.square ? 0 : 7
            color: row.on ? pane.c.accent : "transparent"
            border.width: row.on ? 0 : 1.5
            border.color: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.35)
            Rectangle {
                visible: row.on
                anchors.centerIn: parent
                width: 4; height: 4
                radius: pane.square ? 0 : 2
                color: pane.mono ? pane.c.bg : "#FFFFFF"
            }
        }
        Column {
            id: names
            x: 33
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(130, (parent.width - 43) * 0.42)
            Text {
                width: parent.width
                text: row.modelData === "" ? qsTr("The desktop’s") : row.modelData
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: pane.c.text
                font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                visible: row.modelData === ""
                width: parent.width
                text: pane.themeFont
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        // The sample, as a terminal writes it: never turned round for Urdu
        Item {
            property bool upright: true
            anchors.left: names.right; anchors.leftMargin: 10
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            height: sampleText.implicitHeight
            clip: true
            Text {
                id: sampleText
                width: parent.width
                text: pane.sample
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: pane.c.text
                font.family: row.fam; font.pixelSize: Theme.fs(13)
            }
        }
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: TerminalApp.fontFamily = row.modelData }
        Ring { visible: row.activeFocus; anchors.margins: 0; radius: 0 }
    }

    Column {
        id: col
        width: parent.width
        spacing: 9

        // ---- fonts
        Rectangle {
            width: parent.width
            height: fontList.height
            radius: pane.square ? 0 : 8
            color: pane.c.card
            border.width: 1
            border.color: pane.c.cardBorder
            clip: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Font")
            Column {
                id: fontList
                width: parent.width
                Repeater { model: pane.shownFonts; delegate: FontRow {} }
                // More fonts, or fewer
                Item {
                    id: moreRow
                    visible: pane.fonts.length > pane.fewFonts + 1
                    width: parent.width
                    height: visible ? 32 : 0
                    activeFocusOnTab: visible
                    Accessible.role: Accessible.Button
                    Accessible.name: moreText.text
                    Keys.onReturnPressed: pane.allFonts = !pane.allFonts
                    Keys.onEnterPressed: pane.allFonts = !pane.allFonts
                    Keys.onSpacePressed: pane.allFonts = !pane.allFonts
                    Rectangle { anchors.fill: parent; color: moreMouse.containsMouse ? pane.c.hover : "transparent" }
                    Rectangle { width: parent.width; height: 1; color: pane.c.divider }
                    Text {
                        id: moreText
                        x: 33
                        anchors.verticalCenter: parent.verticalCenter
                        text: pane.allFonts ? qsTr("Fewer fonts") : qsTr("All %n fonts", "", pane.fonts.length)
                        color: pane.c.accent
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pane.allFonts = !pane.allFonts }
                    Ring { visible: moreRow.activeFocus; anchors.margins: 0; radius: 0 }
                }
            }
        }

        // ---- size: − 14 +
        Line {
            label: qsTr("Size")
            need: 90
            Item {
                width: parent.width
                height: 28
                Rectangle {
                    id: stepper
                    width: 90; height: 28
                    radius: pane.c.fieldRadius
                    color: pane.c.fieldBg
                    border.width: stepper.activeFocus ? 2 : 1
                    border.color: stepper.activeFocus ? pane.c.accent : pane.c.fieldBorder
                    activeFocusOnTab: true
                    Accessible.role: Accessible.SpinBox
                    Accessible.name: qsTr("Size")
                    Accessible.description: qsTr("%1 px").arg(pane.size)
                    Keys.onUpPressed: pane.setSize(pane.size + 1)
                    Keys.onDownPressed: pane.setSize(pane.size - 1)
                    Keys.onPressed: (e) => {
                        if (e.text === "+" || e.text === "=") { pane.setSize(pane.size + 1); e.accepted = true }
                        else if (e.text === "-") { pane.setSize(pane.size - 1); e.accepted = true }
                    }
                    Repeater {
                        model: [{ x: 0, d: -1, path: "M6 12h12", name: qsTr("Smaller") }, { x: 62, d: 1, path: "M6 12h12 M12 6v12", name: qsTr("Larger") }]
                        delegate: Rectangle {
                            id: step
                            required property var modelData
                            x: modelData.x + 1; y: 1
                            width: 26; height: 26
                            radius: pane.square ? 0 : 5
                            color: stepMouse.containsMouse ? pane.c.hover : "transparent"
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.name
                            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.6; path: parent.modelData.path; color: pane.c.fieldText }
                            MouseArea { id: stepMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pane.setSize(pane.size + parent.modelData.d) }
                            HoverTip { target: step; hovered: stepMouse.containsMouse; text: step.modelData.name }
                        }
                    }
                    Text {
                        anchors.centerIn: parent
                        text: pane.size
                        color: pane.c.fieldText
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
                    }
                }
                // The theme's size, or the way back to it
                Text {
                    anchors.left: stepper.right; anchors.leftMargin: 10
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: TerminalApp.fontSize === 0
                    text: qsTr("The theme’s")
                    elide: Text.ElideRight
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    id: resetSize
                    anchors.left: stepper.right; anchors.leftMargin: 10
                    width: Math.min(implicitWidth, parent.width - stepper.width - 10)
                    anchors.verticalCenter: parent.verticalCenter
                    visible: TerminalApp.fontSize !== 0
                    elide: Text.ElideRight
                    text: qsTr("Use the theme’s (%1)").arg(pane.themeSize)
                    color: pane.c.accent
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.underline: resetMouse.containsMouse || resetSize.activeFocus
                    activeFocusOnTab: visible
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Keys.onReturnPressed: TerminalApp.fontSize = 0
                    Keys.onSpacePressed: TerminalApp.fontSize = 0
                    MouseArea { id: resetMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: TerminalApp.fontSize = 0 }
                }
            }
        }

        // ---- weight, its own row
        Line {
            label: qsTr("Weight")
            need: weightChoice.width
            Choice {
                id: weightChoice
                name: qsTr("Weight")
                options: [{ label: qsTr("Light", "font weight"), value: 300 }, { label: qsTr("Regular"), value: 400 },
                          { label: qsTr("Medium"), value: 500 }, { label: qsTr("Bold"), value: 700 }]
                current: TerminalApp.fontWeight
                onPicked: (v) => TerminalApp.fontWeight = v
            }
        }

        // ---- spacing
        Column {
            width: parent.width
            spacing: 2
            SliderLine {
                readonly property real now: TerminalApp.lineSpacing > 0 ? TerminalApp.lineSpacing : pane.themeLineSpacing
                label: qsTr("Line spacing")
                valueText: qsTr("%1×").arg(pane.fmt(now, 2).replace(/0$/, ""))
                from: 1.0; to: 1.6; step: 0.05
                value: now
                onDragged: (v) => TerminalApp.lineSpacing = Math.round(v * 20) / 20
            }
            SliderLine {
                label: qsTr("Letter spacing")
                valueText: TerminalApp.letterSpacing === 0 ? "0" : qsTr("%1 px").arg(pane.fmt(TerminalApp.letterSpacing, 1).replace(/\.0$/, ""))
                from: -1; to: 3; step: 0.5
                value: TerminalApp.letterSpacing
                onDragged: (v) => TerminalApp.letterSpacing = Math.round(v * 2) / 2
            }
        }

        // ---- joined symbols: the sample both ways, the one in use marked
        SwitchLine {
            text: qsTr("Joined symbols")
            checked: TerminalApp.ligatures
            onToggled: (on) => TerminalApp.ligatures = on
            Row {
                property bool upright: true
                spacing: 6
                Repeater {
                    model: [true, false]
                    delegate: Rectangle {
                        required property bool modelData
                        readonly property bool inUse: modelData === TerminalApp.ligatures
                        width: lig.implicitWidth + 12; height: lig.implicitHeight + 2
                        radius: pane.square ? 0 : 4
                        color: inUse && !pane.mono ? pane.accSoft : "transparent"
                        border.width: inUse && pane.mono ? 1 : 0
                        border.color: pane.c.text
                        Text {
                            id: lig
                            anchors.centerIn: parent
                            text: "=> != <="
                            textFormat: Text.PlainText
                            color: parent.inUse ? pane.c.accent : pane.c.muted
                            font.family: pane.family; font.pixelSize: Theme.fs(13)
                            font.features: parent.modelData ? { "liga": 1, "calt": 1 } : { "liga": 0, "calt": 0 }
                        }
                    }
                }
            }
        }
        SwitchLine {
            text: qsTr("Bold in bright colours")
            checked: TerminalApp.boldBright
            onToggled: (on) => TerminalApp.boldBright = on
            // A bold word in green, or in bright green
            Rectangle {
                property bool upright: true
                width: boldSample.implicitWidth + 12; height: boldSample.implicitHeight + 4
                radius: pane.square ? 0 : 4
                color: pane.pageBg
                border.width: pane.mono ? 1 : 0
                border.color: pane.c.text
                Text {
                    id: boldSample
                    anchors.centerIn: parent
                    text: "\u2713 passed"
                    textFormat: Text.PlainText
                    color: !pane.page || pane.mono ? pane.pageFg : pane.page.palette[TerminalApp.boldBright ? 10 : 2]
                    font.family: pane.family; font.pixelSize: Theme.fs(12); font.bold: true
                }
            }
        }

        Rectangle { width: parent.width; height: 1; color: pane.c.divider }

        // ---- the cursor: its shape, with a small page that shows it
        Line {
            label: qsTr("Cursor")
            need: shapeChoice.width
            Row {
                spacing: 10
                Choice {
                    id: shapeChoice
                    name: qsTr("Cursor")
                    options: [{ label: qsTr("Block", "cursor"), value: "block" }, { label: qsTr("Bar", "cursor"), value: "beam" }, { label: qsTr("Line", "cursor"), value: "underline" }]
                    current: TerminalApp.cursorShape !== "" ? TerminalApp.cursorShape : pane.themeCursor
                    onPicked: (v) => TerminalApp.cursorShape = v
                }
                Rectangle {
                    id: cursorPage
                    property bool upright: true
                    readonly property string shape: shapeChoice.current
                    readonly property color ink: TerminalApp.cursorColour !== "" ? TerminalApp.cursorColour : (pane.page && !pane.mono ? pane.page.cursor : pane.pageFg)
                    visible: shapeChoice.width + 10 + width <= parent.parent.width
                    anchors.verticalCenter: parent.verticalCenter
                    width: prompt.implicitWidth + 22; height: 26
                    radius: pane.square ? 0 : 5
                    color: pane.pageBg
                    border.width: 1
                    border.color: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.15)
                    Accessible.ignored: true
                    Text {
                        id: prompt
                        x: 7; anchors.verticalCenter: parent.verticalCenter
                        text: "\u276F ls"
                        textFormat: Text.PlainText
                        color: pane.pageFg
                        font.family: pane.family; font.pixelSize: 12
                    }
                    Rectangle {
                        id: caret
                        readonly property real cell: 7.5
                        x: prompt.x + prompt.implicitWidth + 2
                        y: cursorPage.shape === "underline" ? parent.height / 2 + 6 : parent.height / 2 - 8
                        width: cursorPage.shape === "beam" ? 2 : cell
                        height: cursorPage.shape === "underline" ? 2 : 16
                        color: cursorPage.ink
                        // Blinks as the terminal's does: for 10 s after a change, then stays
                        opacity: blink.on ? 1 : 0
                    }
                    Timer {
                        id: blink
                        property bool on: true
                        property int left: 0
                        interval: 530
                        repeat: true
                        running: TerminalApp.cursorBlink && pane.visible && !Theme.reduceMotion && left > 0
                        onTriggered: { on = !on; if (--left <= 0) on = true }
                        onRunningChanged: if (!running) on = true
                    }
                    Connections {
                        target: TerminalApp
                        function onSettingsChanged() { blink.left = 19; blink.on = true }
                    }
                    Component.onCompleted: blink.left = 19
                }
            }
        }
        SwitchLine {
            text: qsTr("Blinks")
            detail: qsTr("It stops blinking after 10 seconds.")
            checked: TerminalApp.cursorBlink
            onToggled: (on) => TerminalApp.cursorBlink = on
        }
        SwitchLine {
            text: qsTr("Glides as it moves")
            checked: TerminalApp.cursorGlide
            onToggled: (on) => TerminalApp.cursorGlide = on
        }
        // ---- its colour: the scheme's, or one of six
        Line {
            label: qsTr("Colour")
            Flow {
                width: parent.width
                spacing: 6
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Cursor colour")
                Rectangle {
                    id: schemeChip
                    readonly property bool on: TerminalApp.cursorColour === ""
                    width: chipRow.implicitWidth + 16; height: 24
                    radius: pane.square ? 0 : 12
                    color: on ? pane.accSoft : (chipMouse.containsMouse ? pane.c.hover : "transparent")
                    border.width: on ? 2 : 1
                    border.color: on ? pane.c.accent : pane.c.cardBorder
                    activeFocusOnTab: true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: qsTr("The scheme’s")
                    Accessible.checked: on
                    Keys.onReturnPressed: TerminalApp.cursorColour = ""
                    Keys.onSpacePressed: TerminalApp.cursorColour = ""
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 10; height: 10
                            radius: pane.square ? 0 : 5
                            color: pane.page && !pane.mono ? pane.page.cursor : pane.pageFg
                            border.width: 1
                            border.color: pane.alpha(pane.c.text, 0.3)
                        }
                        Text {
                            text: qsTr("The scheme’s")
                            color: pane.c.text
                            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: TerminalApp.cursorColour = "" }
                    Ring { visible: schemeChip.activeFocus; radius: pane.square ? 0 : 15 }
                }
                Repeater {
                    model: pane.cursorColours
                    delegate: Rectangle {
                        id: dot
                        required property string modelData
                        readonly property bool on: TerminalApp.cursorColour.toUpperCase() === modelData
                        width: 24; height: 24
                        radius: pane.square ? 0 : 6
                        color: "transparent"
                        border.width: on ? 2 : 0
                        border.color: pane.c.text
                        activeFocusOnTab: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData
                        Accessible.checked: on
                        Keys.onReturnPressed: TerminalApp.cursorColour = modelData
                        Keys.onSpacePressed: TerminalApp.cursorColour = modelData
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 3
                            radius: pane.square ? 0 : 4
                            color: dot.modelData
                            border.width: pane.mono ? 1 : 0
                            border.color: pane.c.text
                        }
                        MouseArea { id: dotMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: TerminalApp.cursorColour = dot.modelData }
                        HoverTip { target: dot; hovered: dotMouse.containsMouse; text: dot.modelData }
                        Ring { visible: dot.activeFocus; anchors.margins: -2; radius: pane.square ? 0 : 8 }
                    }
                }
            }
        }
    }
}
