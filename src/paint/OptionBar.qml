import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// The bar above the picture: the current tool's choices (its brush or kind,
// sliders, on/off pills), then New, Open, Save, Undo and Redo at the right end.
Item {
    id: bar
    property var win
    readonly property string tool: win.tool
    readonly property var s: PaintApp.settings
    readonly property bool painting: tool === "brush" || tool === "pencil" || tool === "spray" || tool === "eraser"
    readonly property bool selecting: tool === "rect" || tool === "lasso" || tool === "wand" || tool === "samecolour"
    readonly property bool tidyMode: win.rightMode === "tidy"
    readonly property bool transforming: win.canvas && win.canvas.transforming
    implicitHeight: 46

    // Brush sizes on a curve: fine steps for small brushes, big ones for large
    function sizeToPos(v) { return Math.sqrt(Math.max(0, v - 1) / 199) * 100 }
    function posToSize(p) { return Math.max(1, Math.round(1 + 199 * Math.pow(p / 100, 2))) }
    function tv(what) { return bar.s[tool + "." + what] || 0 }
    function presetName(t) { const b = PaintApp.brushes.find((x) => x.id === bar.s[t + ".preset"]); return b ? b.name : "" }
    readonly property string toolName: ({ brush: qsTr("Brush"), pencil: qsTr("Pencil"), spray: qsTr("Spray"), eraser: qsTr("Eraser"),
                                          fill: qsTr("Fill"), shapes: qsTr("Shapes"), text: qsTr("Text"), picker: qsTr("Pick a colour"),
                                          rect: qsTr("Rectangle"), lasso: qsTr("Lasso"), wand: qsTr("Magic wand"), samecolour: qsTr("Same colour"),
                                          move: qsTr("Move"), crop: qsTr("Crop"), adjust: qsTr("Adjust"), filters: qsTr("Filters") })[tool] || ""
    readonly property var shapeNames: ({ rectangle: qsTr("Rectangle"), ellipse: qsTr("Ellipse"), line: qsTr("Line"), arrow: qsTr("Arrow"),
                                         triangle: qsTr("Triangle"), diamond: qsTr("Diamond") })
    readonly property var filterNames: ({ blur: qsTr("Blur"), sharpen: qsTr("Sharpen"), pixelate: qsTr("Pixelate"), grain: qsTr("Grain") })

    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Tokens.line }

    Item {
        id: leftRoom
        x: 10
        width: Math.max(0, right.x - 18)
        height: parent.height
        clip: true
    Row {
        id: left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        BarChip {
            id: chip
            anchors.verticalCenter: parent.verticalCenter
            path: bar.transforming ? Icons.move
                : bar.tool === "shapes" ? (Icons.shapeKinds.find((k) => k.id === bar.s["shape.kind"]) || Icons.shapeKinds[0]).path
                : Icons.toolPath(bar.tool)
            label: bar.transforming ? qsTr("Turn or resize")
                 : bar.painting ? bar.presetName(bar.tool)
                 : bar.tool === "shapes" ? bar.shapeNames[bar.s["shape.kind"]] || qsTr("Rectangle")
                 : bar.tool === "filters" ? bar.filterNames[bar.s["filter.kind"]] || qsTr("Blur")
                 : bar.toolName
            menu: !bar.transforming && (bar.painting || bar.tool === "shapes" || bar.selecting || bar.tool === "filters" || bar.tool === "adjust")
            onClicked: bar.win.chipClicked(chip)
        }

        // ---- painting -------------------------------------------------------------------------
        BarSlider {
            id: sizeSlider
            visible: (bar.painting || bar.tool === "shapes") && !bar.transforming
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Size")
            value: bar.sizeToPos(bar.tv("size"))
            valueText: qsTr("%1 px").arg(bar.tv("size"))
            onMoved: (v) => PaintApp.setToolValue(bar.tool, "size", bar.posToSize(v))
        }
        BarSlider {
            id: opacitySlider
            // (as Tidy shapes: shown when there's room for it, not cut at "Opacit"
            // in the narrowest window, 25 Dec 2026; the brush's card has it too)
            readonly property bool fits: chip.implicitWidth + 10 + sizeSlider.implicitWidth + 10 + implicitWidth <= leftRoom.width
            visible: (bar.painting || bar.tool === "shapes") && !bar.tidyMode && !bar.transforming && fits
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Opacity")
            from: 1; to: 100
            value: bar.tv("opacity")
            valueText: qsTr("%1%").arg(bar.tv("opacity"))
            onMoved: (v) => PaintApp.setToolValue(bar.tool, "opacity", Math.round(v))
        }
        BarPill {
            id: pressurePill
            visible: bar.painting && bar.win.canvas && bar.win.canvas.tabletSeen && !bar.tidyMode && !bar.transforming
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Pressure")
            on: bar.s["pressure.on"] === true
            onClicked: PaintApp.set("pressure.on", !on)
        }
        BarPill {
            id: tidyPill
            // Shown when there's room for it (and always while its panel is open)
            readonly property real before: chip.implicitWidth + 10 + sizeSlider.implicitWidth + (opacitySlider.visible ? 10 + opacitySlider.implicitWidth : 0)
                                           + (pressurePill.visible ? 10 + pressurePill.implicitWidth : 0)
            readonly property bool fits: before + 10 + implicitWidth <= leftRoom.width
            visible: (bar.tool === "brush" || bar.tool === "pencil") && !bar.transforming && (bar.tidyMode || fits)
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Tidy shapes")
            command: "tidy"
            on: bar.s["tidy.on"] === true
            onClicked: bar.win.run(command)
        }

        // ---- fill --------------------------------------------------------------------------------------
        BarSlider {
            visible: bar.tool === "fill"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Tolerance")
            value: bar.s["fill.tolerance"] || 0
            valueText: String(bar.s["fill.tolerance"] || 0)
            onMoved: (v) => PaintApp.set("fill.tolerance", Math.round(v))
        }
        BarSlider {
            visible: bar.tool === "fill"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Opacity")
            from: 1; to: 100
            value: bar.s["fill.opacity"] || 100
            valueText: qsTr("%1%").arg(bar.s["fill.opacity"] || 100)
            onMoved: (v) => PaintApp.set("fill.opacity", Math.round(v))
        }

        // ---- shapes: outline, filled or both, each a little picture -------------------------------------
        Row {
            visible: bar.tool === "shapes" && !bar.transforming
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Accessible.role: Accessible.RadioButton
            Repeater {
                model: [{ id: "outline", label: qsTr("Outline", "a shape: only its lines, not filled in") }, { id: "filled", label: qsTr("Filled") }, { id: "both", label: qsTr("Both: the second colour inside") }]
                delegate: Item {
                    id: fillChoice
                    required property var modelData
                    readonly property bool on: bar.s["shape.fill"] === modelData.id
                    width: 30; height: 26
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Rectangle {
                        anchors.fill: parent
                        radius: Tokens.pillR
                        color: fillChoice.on ? Tokens.accSoft : (fillMouse.containsMouse ? Tokens.hover : "transparent")
                        border.width: fillChoice.on ? (Tokens.mono ? 1 : 0) : 1
                        border.color: fillChoice.on ? Tokens.ink : Tokens.ringOff
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 16; height: 12
                        radius: Tokens.square ? 0 : 2
                        color: fillChoice.modelData.id === "outline" ? "transparent" : fillChoice.modelData.id === "filled" ? (fillChoice.on ? Tokens.acc : Tokens.muted) : PaintApp.colour2
                        border.width: fillChoice.modelData.id === "filled" ? 0 : 2
                        border.color: fillChoice.on ? Tokens.acc : Tokens.muted
                    }
                    MouseArea { id: fillMouse; anchors.fill: parent; hoverEnabled: true; onClicked: PaintApp.set("shape.fill", fillChoice.modelData.id) }
                    HoverTip { target: fillChoice; hovered: fillMouse.containsMouse; text: fillChoice.modelData.label }
                }
            }
        }

        // ---- text ---------------------------------------------------------------------------------------
        BarSlider {
            visible: bar.tool === "text"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Size")
            from: 0; to: 100
            value: Math.sqrt(Math.max(0, (bar.s["text.size"] || 32) - 6) / 394) * 100
            valueText: qsTr("%1 px").arg(bar.s["text.size"] || 32)
            onMoved: (v) => PaintApp.set("text.size", Math.round(6 + 394 * Math.pow(v / 100, 2)))
        }
        BarPill {
            visible: bar.tool === "text"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Bold")
            on: bar.s["text.bold"] === true
            onClicked: PaintApp.set("text.bold", !on)
        }

        // ---- pick a colour -------------------------------------------------------------------------------
        BarPill {
            visible: bar.tool === "picker"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("From every layer")
            on: bar.s["picker.all"] !== false
            onClicked: PaintApp.set("picker.all", !on)
        }

        // ---- selecting -----------------------------------------------------------------------------------
        BarSlider {
            visible: bar.tool === "wand" || bar.tool === "samecolour"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Tolerance")
            value: bar.s["select.tolerance"] || 0
            valueText: String(bar.s["select.tolerance"] || 0)
            onMoved: (v) => PaintApp.set("select.tolerance", Math.round(v))
        }
        BarSlider {
            visible: bar.selecting
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Soft edge")
            from: 0; to: 25
            value: bar.s["select.feather"] || 0
            valueText: qsTr("%1 px").arg(bar.s["select.feather"] || 0)
            onMoved: (v) => PaintApp.set("select.feather", Math.round(v))
        }

        // ---- adjust and filters ------------------------------------------------------------------------
        BarPill {
            visible: bar.tool === "adjust"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Before and after")
            command: "adjust:split"
            on: bar.s["adjust.split"] === true
            onClicked: bar.win.run(command)
        }
        BarPill {
            visible: bar.tool === "adjust"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Preview")
            on: bar.s["adjust.preview"] === true
            onClicked: PaintApp.set("adjust.preview", !on)
        }
        BarPill {
            visible: bar.tool === "filters"
            anchors.verticalCenter: parent.verticalCenter
            label: qsTr("Preview")
            on: bar.s["filter.preview"] === true
            onClicked: PaintApp.set("filter.preview", !on)
        }

        // ---- a line of help, and Turn or resize's and Crop's buttons -------------------------------------
        Text {
            id: helpLine
            visible: text !== ""
            anchors.verticalCenter: parent.verticalCenter
            // Cut short so Cancel and Done (Crop) after it stay in the bar
            width: Math.max(0, Math.min(Math.ceil(helpWords.advanceWidth) + 1,
                                        leftRoom.width - x - (cancelButton.visible ? cancelButton.width + left.spacing : 0)
                                                           - (doneButton.visible ? doneButton.width + left.spacing : 0) - 4))
            elide: Text.ElideRight
            TextMetrics { id: helpWords; text: helpLine.text; font: helpLine.font }
            text: bar.transforming ? qsTr("Drag a corner to resize, the round handle to turn")
                : bar.tool === "move" ? (PaintApp.hasSelection ? qsTr("Drag to move what's selected") : qsTr("Drag to move the whole layer"))
                : bar.tool === "crop" ? (bar.win.canvas && bar.win.canvas.cropping ? qsTr("%1 × %2 px").arg(bar.win.canvas.cropSize.width).arg(bar.win.canvas.cropSize.height)
                                                                                   : qsTr("Drag over the part to keep"))
                : ""
            color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        }
        PushButton {
            id: cancelButton
            property string command: bar.transforming ? "transformCancel" : "cancelCrop"
            visible: bar.transforming || (bar.tool === "crop" && bar.win.canvas && bar.win.canvas.cropping)
            anchors.verticalCenter: parent.verticalCenter
            height: 28; fontSize: 12
            text: qsTr("Cancel")
            onClicked: bar.win.run(command)
            // (their keys: Esc, Return)
            HoverHandler { id: cancelHover }
            HoverTip { target: cancelButton; hovered: cancelHover.hovered; command: cancelButton.command; text: cancelButton.text }
        }
        PushButton {
            id: doneButton
            property string command: bar.transforming ? "transformDone" : "applyCrop"
            visible: bar.transforming || (bar.tool === "crop" && bar.win.canvas && bar.win.canvas.cropping)
            anchors.verticalCenter: parent.verticalCenter
            height: 28; fontSize: 12
            primary: true
            text: bar.transforming ? qsTr("Done") : qsTr("Crop")
            onClicked: bar.win.run(command)
            HoverHandler { id: doneHover }
            HoverTip { target: doneButton; hovered: doneHover.hovered; command: doneButton.command; text: doneButton.text }
        }
    }

    }

    Row {
        id: right
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        // (their tips: the command's name and key, from the window's list)
        IconButton { path: Icons.plus; label: qsTr("New picture"); command: "new"; onClicked: bar.win.run(command) }
        IconButton { path: Icons.open; label: qsTr("Open"); command: "open"; onClicked: bar.win.run(command) }
        IconButton { path: Icons.save; label: qsTr("Save"); command: "save"; onClicked: bar.win.run(command) }
        IconButton { path: Icons.undo; label: qsTr("Undo"); command: "undo"; enabled: PaintApp.canUndo || bar.transforming; onClicked: bar.win.run(command) }
        IconButton { path: Icons.redo; label: qsTr("Redo"); command: "redo"; enabled: PaintApp.canRedo; onClicked: bar.win.run(command) }
    }
}
