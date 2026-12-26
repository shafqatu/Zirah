import QtQuick
import Zirah.Ui
import Zirah.Draw
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Style card (board Whiteboard › Styles): how the selection looks, or
// how the next shape will look while a drawing tool is chosen. Every change
// is one undo step and becomes the style for the next shapes too.
Popover {
    id: panel
    property BoardCanvas canvas
    // A command of the window's list (Main.qml run()): turning, lining up, order, group, lock
    signal act(string id)
    // What the card is about: the selection's kind, or the tool's
    readonly property string toolType: ({ rect: "rect", ellipse: "ellipse", diamond: "diamond", triangle: "triangle",
                                          line: "line", arrow: "arrow", text: "text", sticky: "sticky" })[canvas.tool] || ""
    readonly property bool forSelection: canvas.selectionCount > 0
    readonly property string type: forSelection ? canvas.selectionType : toolType
    readonly property var s: forSelection ? canvas.selectionStyle : canvas.defaults
    readonly property bool locked: forSelection && canvas.selectionLocked
    readonly property bool sketchy: s.style !== "normal"
    readonly property string title: forSelection ? canvas.selectionLabel : (toolType ? qsTr("New %1").arg(toolName(toolType)) : "")
    // A part (parts.h): its settings; a wire: its bus width
    readonly property var part: forSelection ? canvas.partInfo : ({})
    readonly property bool isPart: part.part !== undefined
    function partLabel(key) {
        return ({ inputs: qsTr("Inputs"), ways: qsTr("Ways"), bits: qsTr("Bits"), iec: qsTr("Symbol"), invert: qsTr("Inverted"),
                  negClock: qsTr("Clock edge"), setReset: qsTr("Set, reset"), ports: qsTr("Ports"), lanes: qsTr("Lanes"),
                  wave: qsTr("Wave"), cycles: qsTr("Cycles"), duty: qsTr("Duty"), axes: qsTr("Axes") })[key] || key
    }
    function partOptions(key) {
        const nums = (list) => list.map((n) => ({ label: String(n), value: n }))
        switch (key) {
        case "inputs": return nums([2, 3, 4, 5, 6, 8])
        case "ways": return nums([2, 4, 8, 16])
        case "bits": return nums([1, 4, 8, 16, 32, 64])
        case "ports": return nums([2, 3, 4, 6, 8])
        case "lanes": return nums([2, 3, 4, 5, 6])
        case "iec": return opts([[qsTr("ANSI"), false], [qsTr("IEC"), true]])
        case "invert": return opts([[qsTr("No"), false], [qsTr("Yes"), true]])
        case "negClock": return opts([[qsTr("Rising"), false], [qsTr("Falling"), true]])
        case "setReset": return opts([[qsTr("No"), false], [qsTr("Yes"), true]])
        case "cycles": return nums([1, 2, 3, 4, 6, 8])
        case "duty": return [10, 25, 50, 75].map((n) => ({ label: n + "%", value: n }))
        case "axes": return opts([[qsTr("No"), false], [qsTr("Yes"), true]])
        }
        return []
    }
    width: 294
    padding: 12
    spacing: 6

    function toolName(t) {
        return ({ rect: qsTr("rectangle"), ellipse: qsTr("ellipse"), diamond: qsTr("diamond"), triangle: qsTr("triangle"),
                  line: qsTr("line"), arrow: qsTr("arrow"), text: qsTr("text"), sticky: qsTr("sticky note") })[t] || t
    }
    function takes(key) {
        if (type === "mixed") return key === "opacity" || key === "stroke" || key === "style" || key === "rough" || key === "dash" || key === "width"
        return Icons.takes(type, key)
    }
    function opts(list) { return list.map(([label, value]) => ({ label: label, value: value })) }
    function focusWaveText() { waveText.forceActiveFocus(); waveText.cursorPosition = waveText.text.length }
    function set(key, value) { panel.canvas.setStyle(key, value) }

    Item {
        width: parent.width; height: 20
        Text {
            text: panel.title
            color: Tokens.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right; anchors.baseline: parent.children[0].baseline
            text: panel.locked ? qsTr("Locked") : (panel.forSelection ? qsTr("%n selected", "", panel.canvas.selectionCount) : "")
            color: Tokens.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // The part's own settings, its label, turning and flipping
    Column {
        objectName: "partSettings"
        visible: panel.isPart
        width: parent.width
        spacing: 2
        enabled: !panel.locked
        opacity: panel.locked ? 0.5 : 1
        // An analog wave: which, as pictures
        StyleRow {
            visible: panel.isPart && panel.part.part === "analogWave"
            label: qsTr("Wave")
            Flow {
                objectName: "waveKinds"
                width: parent.width
                spacing: 3
                Repeater {
                    model: Icons.waves
                    delegate: ToolButton {
                        required property var modelData
                        width: 30; height: 26; iconSize: 18
                        icon: modelData.path
                        tip: qsTranslate("Whiteboard", modelData.name)
                        checked: panel.isPart && panel.part.settings.wave === modelData.value
                        onClicked: panel.canvas.setPartSetting("wave", modelData.value)
                    }
                }
            }
        }
        // A timing diagram: its text, WaveDrom's way or a lane a line
        StyleRow {
            visible: panel.isPart && panel.part.part === "timing"
            label: qsTr("Waves")
            Column {
                width: parent.width
                spacing: 4
                Rectangle {
                    width: parent.width; height: 150
                    radius: 6
                    color: Tokens.codeBg
                    border.color: waveText.activeFocus ? Tokens.hi : Tokens.line
                    Flickable {
                        id: waveFlick
                        anchors.fill: parent; anchors.margins: 6
                        contentWidth: waveText.paintedWidth; contentHeight: waveText.paintedHeight
                        clip: true
                        TextEdit {
                            id: waveText
                            objectName: "waveText"
                            width: waveFlick.width
                            text: panel.isPart && panel.part.part === "timing" ? panel.part.text : ""
                            color: Tokens.text
                            font.family: "Menlo"; font.pixelSize: Theme.fs(11.5)
                            selectByMouse: true
                            wrapMode: TextEdit.NoWrap
                            Accessible.name: qsTr("Timing diagram text")
                            onTextChanged: if (activeFocus) panel.canvas.setPartText(text)
                            Keys.onEscapePressed: focus = false
                        }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: panel.isPart && panel.part.problem ? panel.part.problem
                          : qsTr("A lane a line: name: p..1.0  (p n clock, 0 1 low high, x unknown, z off, = value, . same). WaveJSON works too.")
                    color: panel.isPart && panel.part.problem ? Tokens.err : Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Repeater {
            model: panel.isPart ? panel.part.keys : []
            delegate: StyleRow {
                id: partRow
                required property string modelData
                visible: panel.partOptions(modelData).length > 0 && (modelData !== "duty" || panel.part.settings.wave === "pwm")
                label: panel.partLabel(modelData)
                Choice {
                    width: parent.width
                    options: panel.partOptions(partRow.modelData)
                    current: panel.part.settings[partRow.modelData]
                    onPicked: (v) => panel.canvas.setPartSetting(partRow.modelData, v)
                }
            }
        }
        StyleRow {
            visible: panel.isPart && panel.part.ref !== ""
            label: qsTr("Label")
            Field {
                objectName: "partRef"
                width: parent.width
                text: panel.part.ref || ""
                name: qsTr("Part label")
                onAccepted: panel.canvas.setPartSetting("ref", text)
                input.onActiveFocusChanged: if (!input.activeFocus && text !== panel.part.ref) panel.canvas.setPartSetting("ref", text)
            }
        }
        Row {
            spacing: 4
            topPadding: 2; bottomPadding: 4
            Repeater {
                model: [["rotate", "rotate", qsTr("Turn a quarter"), "Ctrl+R"], ["flipH", "flipH", qsTr("Flip across"), "Shift+H"],
                        ["flipV", "flipV", qsTr("Flip up and down"), "Shift+V"]]
                delegate: ToolButton {
                    required property var modelData
                    property string command: modelData[1]
                    width: 34; height: 28; iconSize: 16
                    icon: Icons.icons[modelData[0]]
                    tip: modelData[2]
                    key: modelData[3]
                    onClicked: panel.act(command)
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Tokens.line }
    }

    Column {
        width: parent.width
        spacing: 2
        enabled: !panel.locked
        opacity: panel.locked ? 0.5 : 1

        StyleRow {
            visible: panel.takes("style")
            label: qsTr("Style")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Sketchy"), "sketchy"], [qsTr("Normal"), "normal"]])
                current: panel.s.style
                onPicked: (v) => panel.set("style", v)
            }
        }
        StyleRow {
            visible: panel.takes("rough")
            label: qsTr("How sketchy")
            Choice {
                width: parent.width
                enabled: panel.sketchy
                options: panel.opts([[qsTr("A little"), "little"], [qsTr("Medium"), "medium"], [qsTr("Very"), "very"]])
                current: panel.s.rough
                onPicked: (v) => panel.set("rough", v)
            }
        }
        StyleRow {
            visible: panel.takes("stroke")
            label: panel.type === "text" ? qsTr("Colour") : qsTr("Line colour")
            ColourSwatches {
                colours: Tokens.mono ? Icons.monoInks : (panel.type === "highlighter" ? Icons.highlights : Icons.inks)
                current: panel.s.stroke || "#1E293B"
                onPicked: (c) => panel.set("stroke", c.toString().toUpperCase())
            }
        }
        StyleRow {
            visible: panel.takes("fillKind")
            label: qsTr("Fill")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("None"), "none"], [qsTr("Solid"), "solid"], [qsTr("Hatched"), "hatched"]])
                current: panel.s.fillKind
                onPicked: (v) => panel.set("fillKind", v)
            }
        }
        StyleRow {
            visible: panel.takes("fill")
            label: panel.type === "sticky" ? qsTr("Note colour") : qsTr("Fill colour")
            ColourSwatches {
                colours: Tokens.mono ? Icons.monoFills : Icons.fills
                current: (panel.type === "sticky" && !panel.forSelection ? panel.s.stickyColour : panel.s.fill) || "#BFDBFE"
                enabled: panel.type === "sticky" || panel.s.fillKind !== "none"
                onPicked: (c) => panel.set(panel.type === "sticky" && !panel.forSelection ? "stickyColour" : "fill", c.toString().toUpperCase())
            }
        }
        StyleRow {
            visible: panel.takes("width")
            label: qsTr("Width")
            Choice {
                width: parent.width
                readonly property bool pen: panel.type === "pen" || panel.type === "highlighter"
                options: pen ? panel.opts([[qsTr("Fine"), "fine"], [qsTr("Medium"), "medium"], [qsTr("Bold"), "bold"]])
                             : panel.opts([[qsTr("Thin"), "thin"], [qsTr("Medium"), "medium"], [qsTr("Bold"), "bold"]])
                current: panel.s.width
                onPicked: (v) => panel.set("width", v)
            }
        }
        StyleRow {
            visible: panel.takes("dash")
            label: qsTr("Line")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Solid"), "solid"], [qsTr("Dashed"), "dashed"], [qsTr("Dotted"), "dotted"]])
                current: panel.s.dash
                onPicked: (v) => panel.set("dash", v)
            }
        }
        StyleRow {
            visible: panel.takes("corners")
            label: qsTr("Corners")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Sharp"), "sharp"], [qsTr("Round"), "round"]])
                current: panel.s.corners
                onPicked: (v) => panel.set("corners", v)
            }
        }
        StyleRow {
            visible: panel.takes("ends")
            label: qsTr("Arrowheads")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("None"), "none"], [qsTr("End", "arrow"), "end"], [qsTr("Both"), "both"]])
                current: panel.s.ends
                onPicked: (v) => panel.set("ends", v)
            }
        }
        StyleRow {
            visible: panel.takes("path")
            label: qsTr("Path")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Straight"), "straight"], [qsTr("Curved"), "curved"], [qsTr("Square", "a wire's path"), "elbow"]])
                current: panel.s.path || "straight"
                onPicked: (v) => panel.set("path", v)
            }
        }
        StyleRow {
            visible: panel.part.wire === true
            label: qsTr("Net name")
            Field {
                objectName: "wireName"
                width: parent.width
                text: panel.part.name || ""
                placeholder: qsTr("CLK, D[7:0]…")
                name: qsTr("Net name")
                onAccepted: panel.canvas.setPartSetting("name", text)
                input.onActiveFocusChanged: if (!input.activeFocus && text !== (panel.part.name || "")) panel.canvas.setPartSetting("name", text)
            }
        }
        StyleRow {
            visible: panel.part.wire === true
            label: qsTr("Bus")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Wire"), 0], ["4", 4], ["8", 8], ["16", 16], ["32", 32], ["64", 64]])
                current: panel.part.bus > 1 ? panel.part.bus : 0
                onPicked: (v) => panel.canvas.setPartSetting("bus", v)
            }
        }
        StyleRow {
            visible: panel.takes("jumps")
            label: qsTr("Wire jumps")
            Choice {
                width: parent.width
                options: panel.opts([[qsTr("Off"), "off"], [qsTr("Hop over"), "on"]])
                current: panel.s.jumps || "off"
                onPicked: (v) => panel.set("jumps", v)
            }
        }
        StyleRow {
            visible: panel.takes("opacity")
            label: qsTr("Opacity")
            Item {
                width: parent.width; height: 24
                ValueSlider {
                    width: parent.width - 44
                    anchors.verticalCenter: parent.verticalCenter
                    from: 10; to: 100; step: 10
                    value: panel.s.opacity === undefined ? 100 : panel.s.opacity
                    name: qsTr("Opacity")
                    onMoved: (v) => panel.set("opacity", Math.round(v / 5) * 5)
                }
                Text {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: (panel.s.opacity === undefined ? 100 : panel.s.opacity) + "%"
                    color: Tokens.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
                }
            }
        }
        StyleRow {
            visible: panel.takes("text")
            label: qsTr("Text")
            Choice {
                width: parent.width
                options: [{ label: qsTr("Hand-drawn"), value: "hand", font: WhiteboardApp.handFont },
                          { label: qsTr("Normal"), value: "normal" }]
                current: panel.s.text
                onPicked: (v) => panel.set("text", v)
            }
        }
        StyleRow {
            visible: panel.takes("size")
            label: qsTr("Text size")
            Choice {
                width: parent.width
                options: panel.opts([["S", "s"], ["M", "m"], ["L", "l"], ["XL", "xl"]])
                current: panel.s.size
                onPicked: (v) => panel.set("size", v)
            }
        }
    }

    // Lining several things up
    Row {
        visible: panel.forSelection && panel.canvas.selectionCount > 1 && !panel.locked
        width: parent.width
        spacing: 2
        Repeater {
            model: [["alignLeft", "left", qsTr("Line up left edges")], ["alignCentre", "hcentre", qsTr("Line up centres")],
                    ["alignRight", "right", qsTr("Line up right edges")], ["alignTop", "top", qsTr("Line up tops")],
                    ["alignMiddle", "vcentre", qsTr("Line up middles")], ["alignBottom", "bottom", qsTr("Line up bottoms")],
                    ["spreadH", "hspread", qsTr("Space evenly across")], ["spreadV", "vspread", qsTr("Space evenly down")]]
            ToolButton {
                required property var modelData
                property string command: modelData[0]
                width: (panel.width - 2 * panel.padding - 14) / 8; height: 28
                iconSize: 16
                icon: Icons.icons[modelData[0]]
                tip: modelData[2]
                enabled: modelData[1].indexOf("spread") < 0 || panel.canvas.selectionCount > 2
                onClicked: panel.act(command)
            }
        }
    }

    // Order, group and lock
    Rectangle { width: parent.width; height: 1; color: Tokens.line; visible: panel.forSelection }
    Row {
        visible: panel.forSelection
        width: parent.width
        spacing: 6
        Repeater {
            model: [
                { icon: "back", tip: qsTr("Send to back"), key: "Ctrl+Shift+[", act: "back" },
                { icon: "front", tip: qsTr("Bring to front"), key: "Ctrl+Shift+]", act: "front" },
                { icon: "group", tip: panel.canvas.selectionGrouped ? qsTr("Ungroup") : qsTr("Group", "verb"), act: "group",
                  key: panel.canvas.selectionGrouped ? "Ctrl+Shift+G" : "Ctrl+G",
                  on: panel.canvas.selectionGrouped, off: panel.canvas.selectionCount < 2 && !panel.canvas.selectionGrouped },
                { icon: panel.locked ? "lock" : "unlock", tip: panel.locked ? qsTr("Unlock") : qsTr("Lock"), key: "Ctrl+Shift+L", act: "lock", on: panel.locked }
            ]
            delegate: Item {
                id: lb
                required property var modelData
                property string command: modelData.act
                width: (panel.width - 2 * panel.padding - 18) / 4; height: 28
                opacity: modelData.off ? 0.4 : 1
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.btnRadius
                    color: lb.modelData.on ? Tokens.toolOnBg : (lbMouse.containsMouse ? Tokens.hover : (Tokens.glass && !Tokens.dark ? "#FFFFFF" : Theme.c.sBg))
                    border.width: 1
                    border.color: Tokens.glass && !Tokens.dark ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18) : Theme.c.sBorder
                }
                PathIcon {
                    anchors.centerIn: parent
                    size: 15; lineWidth: 2
                    path: Icons.icons[lb.modelData.icon]
                    color: lb.modelData.on ? Tokens.toolOnFg : (Tokens.glass && !Tokens.dark ? "#0F172A" : Theme.c.sText)
                }
                MouseArea {
                    id: lbMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !lb.modelData.off && (!panel.locked || lb.modelData.act === "lock")
                    onClicked: panel.act(lb.command)
                }
                HoverTip { target: lb; hovered: lbMouse.containsMouse; text: qsTr("%1 (%2)").arg(lb.modelData.tip).arg(Tokens.keys(lb.modelData.key)) }
                Accessible.role: Accessible.Button
                Accessible.name: modelData.tip
            }
        }
    }
}
