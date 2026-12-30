import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Draw
import Zirah.Pictures
import "PicIcons.js" as Icons

// The Edit panel (board PicturesEdit): seven tools as tabs along the top, the
// tool's controls under them, and Revert / Cancel / Done at the bottom.
// Everything changes the picture's recipe; nothing is saved until Done.
Item {
    id: panel
    readonly property var ed: PicturesApp.editor
    readonly property var r: ed.recipe
    property bool pickingGrey: false
    property string retouchMode: "heal"
    property real brushSize: 0.03
    property real brushSoft: 0.6
    property alias drawCanvasTool: markTools.current
    property string drawColour: "#EF4444"
    property real drawWidth: 4
    property string drawStyle: "normal"
    property string drawFill: "none"
    property var exportOptions: ({ kind: PicturesApp.settings.exportKind || "jpeg", quality: PicturesApp.settings.exportQuality || 85,
                                   keepDetails: PicturesApp.settings.keepDetails !== false, keepLocation: PicturesApp.settings.keepLocation === true,
                                   sRGB: PicturesApp.settings.sRGB !== false })
    signal doneClicked()
    signal cancelClicked()
    signal revertClicked()
    signal action(string id)             // a command of the window's list
    // The tabs and Mark up's tools (the window's Image menu lists them too)
    readonly property var toolList: [{ id: "Adjust", d: Icons.ic.sliders, t: qsTr("Adjust") }, { id: "Crop", d: Icons.ic.crop, t: qsTr("Crop") },
                                     { id: "Looks", d: Icons.ic.image, t: qsTr("Looks") }, { id: "Retouch", d: Icons.ic.bandage, t: qsTr("Retouch") },
                                     { id: "Mark up", d: Icons.ic.pen, t: qsTr("Mark up") }, { id: "Resize", d: Icons.ic.resize, t: qsTr("Resize") },
                                     { id: "Export", d: Icons.ic.export, t: qsTr("Export") }]
    readonly property var markToolList: [{ id: "select", d: "M5 3l14 9-6 1.5L10 20z", t: qsTr("Select") }, { id: "arrow", d: Icons.ic.arrow, t: qsTr("Arrow") },
                                         { id: "line", d: Icons.line, t: qsTr("Line") }, { id: "rect", d: Icons.ic.box, t: qsTr("Box") },
                                         { id: "ellipse", d: Icons.ellipse, t: qsTr("Ellipse") }, { id: "pen", d: Icons.ic.pen, t: qsTr("Pen") },
                                         { id: "highlighter", d: Icons.highlighter, t: qsTr("Highlighter") }, { id: "text", d: Icons.ic.text, t: qsTr("Text") },
                                         { id: "step", d: Icons.steps, t: qsTr("Numbered steps") }, { id: "magnify", d: Icons.ic.zoomIn, t: qsTr("Magnifier") },
                                         { id: "blur", d: Icons.ic.blur, t: qsTr("Blur") }, { id: "pixelate", d: Icons.ic.grid, t: qsTr("Pixelate") }]
    // Export's two ways out, for the window's File menu too
    function saveCopy() { const o = Object.assign({ name: copyName.text }, exportOptions); ed.saveCopy(o) }
    function replaceOriginal() { ed.replaceOriginal(exportOptions) }
    function undoCrop() { crop.aspect = "free"; ed.reset("crop") }

    function exportSet(key, value) {
        const o = Object.assign({}, exportOptions)
        o[key] = value
        exportOptions = o
        PicturesApp.set({ kind: "exportKind", quality: "exportQuality", keepDetails: "keepDetails", keepLocation: "keepLocation", sRGB: "sRGB" }[key], value)
        ed.updateEstimate(exportOptions)
    }
    Connections {
        target: panel.ed
        function onToolChanged() { if (panel.ed.tool === "Export") panel.ed.updateEstimate(panel.exportOptions) }
        function onRecipeChanged() { if (panel.ed.tool === "Export") panel.ed.updateEstimate(panel.exportOptions) }
    }

    // ---- the tabs ----
    // Each tab as wide as its word needs (bold, so choosing one moves nothing), the room left
    // shared out evenly; seven equal tabs ran "Retouch" into "Mark up". Words that still can't
    // fit (longer languages) all get smaller together.
    FontMetrics { id: tabFont; font.family: Tokens.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: -0.1 }
    readonly property var tabNeeds: toolList.map(t => Math.max(38, Math.ceil(tabFont.advanceWidth(t.t)) + 8))
    readonly property real tabNeedsSum: tabNeeds.reduce((a, b) => a + b, 0)
    readonly property real tabFit: tabNeedsSum > 0 ? Math.min(1, tabs.width / tabNeedsSum) : 1
    function tabWidth(i) {
        return tabFit < 1 ? tabNeeds[i] * tabFit : tabNeeds[i] + (tabs.width - tabNeedsSum) / tabNeeds.length
    }
    Row {
        id: tabs
        x: 8; y: 10; width: parent.width - 16; height: 48
        Repeater {
            model: panel.toolList
            delegate: Item {
                required property var modelData
                required property int index
                readonly property bool on: panel.ed.tool === modelData.id
                width: panel.tabWidth(index); height: tabs.height
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.t
                Accessible.checked: on
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 34; height: 30
                    radius: Tokens.square ? 0 : 8
                    color: on ? (Tokens.mono ? Tokens.paper : Tokens.accSoft) : tabMouse.containsMouse ? Tokens.hover : "transparent"
                    border.width: on && Tokens.mono ? 2 : 0; border.color: Tokens.ink
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.1; path: modelData.d; color: on ? Tokens.acc : Tokens.sideText }
                }
                Text {
                    x: 1; y: 33; width: parent.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: modelData.t
                    font.family: Tokens.font; font.pixelSize: Math.max(Theme.fs(8), Theme.fs(10) * panel.tabFit)
                    font.weight: on ? Font.Bold : Font.Medium; font.letterSpacing: -0.1
                    color: on ? Tokens.acc : Tokens.sideText
                }
                MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { panel.pickingGrey = false; panel.ed.tool = modelData.id } }
            }
        }
    }
    Rectangle { y: tabs.y + tabs.height + 6; width: parent.width; height: 1; color: Tokens.line }

    Flickable {
        id: flick
        x: 14; y: tabs.y + tabs.height + 14
        width: parent.width - 28; height: footer.y - y - 8
        contentHeight: pane.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: pane
            width: flick.width
            spacing: 9

            // ======== Adjust ========
            Column {
                visible: panel.ed.tool === "Adjust"
                width: parent.width; spacing: 9
                Row {
                    width: parent.width; spacing: 8
                    Rectangle {
                        width: parent.width - pickGrey.width - 8; height: 30
                        radius: Tokens.ir
                        color: autoMouse.pressed ? Qt.darker(Tokens.accSoft, 1.2) : Tokens.accSoft
                        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Auto-enhance")
                        Row {
                            anchors.centerIn: parent; spacing: 7
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.ic.wand; color: Tokens.acc }
                            Text { text: qsTr("Auto-enhance"); font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; color: Tokens.acc }
                        }
                        MouseArea { id: autoMouse; anchors.fill: parent; onClicked: panel.action("autoEnhance") }
                    }
                    PillButton { id: pickGrey; text: qsTr("Pick grey"); command: "pickGrey"; on: panel.pickingGrey; onClicked: panel.action(command) }
                }
                Text {
                    visible: panel.pickingGrey
                    width: parent.width; wrapMode: Text.WordWrap
                    text: qsTr("Click something in the picture that should be grey or white: the colours are set from it.")
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.acc
                }
                Histogram { width: parent.width; height: 54; showLabels: false; values: panel.ed.histogram }
                Group { text: qsTr("Light", "photo settings: exposure, contrast, highlights") }
                Slide { key: "exposure"; label: qsTr("Exposure"); from: -2; to: 2; step: 0.05; decimals: 2 }
                Slide { key: "contrast"; label: qsTr("Contrast") }
                Slide { key: "highlights"; label: qsTr("Highlights") }
                Slide { key: "shadows"; label: qsTr("Shadows") }
                Slide { key: "whites"; label: qsTr("Whites") }
                Slide { key: "blacks"; label: qsTr("Black point") }
                Group { text: qsTr("Colour") }
                Slide { key: "warmth"; label: qsTr("Warmth") }
                Slide { key: "tint"; label: qsTr("Tint") }
                Slide { key: "vibrance"; label: qsTr("Vibrance") }
                Slide { key: "saturation"; label: qsTr("Saturation") }
                Group { text: qsTr("Detail") }
                Slide { key: "sharpen"; label: qsTr("Sharpen"); from: 0; to: 100 }
                Slide { key: "noise"; label: qsTr("Less noise"); from: 0; to: 100 }
                Slide { key: "vignette"; label: qsTr("Vignette") }
                Group { text: qsTr("Curve") }
                CurveBox { width: parent.width; height: 150 }
            }

            // ======== Crop ========
            Column {
                visible: panel.ed.tool === "Crop"
                width: parent.width; spacing: 9
                Text { text: qsTr("Shape"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted }
                Grid {
                    columns: 4; spacing: 5
                    Repeater {
                        model: [{ id: "free", t: qsTr("Free"), w: 22, h: 14 }, { id: "original", t: qsTr("Original"), w: 20, h: 15 }, { id: "square", t: qsTr("Square"), w: 16, h: 16 },
                                { id: "4:5", t: "4:5", w: 13, h: 16 }, { id: "3:2", t: "3:2", w: 22, h: 15 }, { id: "16:9", t: "16:9", w: 24, h: 13.5 },
                                { id: "9:16", t: "9:16", w: 9, h: 16 }, { id: "5:4", t: "5:4", w: 20, h: 16 }]
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 15) / 4; height: 50
                            text: ""
                            on: crop.aspect === modelData.id
                            onClicked: { crop.aspect = modelData.id; if (modelData.id !== "free") panel.ed.setAspect(modelData.id) }
                            Column {
                                anchors.centerIn: parent; spacing: 4
                                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: modelData.w; height: modelData.h; color: "transparent"; border.width: 1.5; border.color: parent.parent.on ? Tokens.acc : Tokens.sideText; radius: 2 }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; color: Tokens.sideText }
                            }
                        }
                    }
                }
                QtObject { id: crop; property string aspect: "free" }
                EditSlider { width: parent.width; label: qsTr("Straighten"); from: -45; to: 45; step: 0.1; decimals: 1; suffix: "°"; value: panel.r.straighten ?? 0; onMoved: (v) => panel.ed.set("straighten", v); onReleased: panel.ed.commit(); onResetRequested: panel.ed.reset("straighten") }
                EditSlider { width: parent.width; label: qsTr("Lean back or forward"); from: -1; to: 1; step: 0.01; decimals: 2; value: panel.r.leanV ?? 0; onMoved: (v) => panel.ed.set("leanV", v); onReleased: panel.ed.commit(); onResetRequested: panel.ed.reset("leanV") }
                EditSlider { width: parent.width; label: qsTr("Lean left or right"); from: -1; to: 1; step: 0.01; decimals: 2; value: panel.r.leanH ?? 0; onMoved: (v) => panel.ed.set("leanH", v); onReleased: panel.ed.commit(); onResetRequested: panel.ed.reset("leanH") }
                Rectangle {
                    width: parent.width; height: 30
                    radius: Tokens.ir
                    color: Tokens.accSoft; border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Level the horizon")
                    Row {
                        anchors.centerIn: parent; spacing: 7
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.ic.wand; color: Tokens.acc }
                        Text { text: qsTr("Level the horizon"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.acc }
                    }
                    MouseArea { anchors.fill: parent; onClicked: panel.action("levelHorizon") }
                }
                Text { text: qsTr("Turn and flip"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted; topPadding: 4 }
                Row {
                    property bool upright: true      // (left is left, in every language)
                    width: parent.width; spacing: 6
                    Repeater {
                        model: [{ d: Icons.ic.rotL, t: qsTr("Turn left"), c: "turnLeft", f: () => panel.ed.turn(-1) }, { d: Icons.ic.rotR, t: qsTr("Turn right"), c: "turnRight", f: () => panel.ed.turn(1) },
                                { d: Icons.ic.flipH, t: qsTr("Flip across"), c: "flipAcross", f: () => panel.ed.flip(true) }, { d: Icons.ic.flipV, t: qsTr("Flip upside down"), c: "flipUpsideDown", f: () => panel.ed.flip(false) }]
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 18) / 4; height: 34
                            tip: modelData.t
                            command: modelData.c
                            Accessible.name: modelData.t
                            PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2.1; path: modelData.d; color: Tokens.sideText }
                            onClicked: modelData.f()
                        }
                    }
                }
                Row {
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.6; path: Icons.ic.check; color: Tokens.okInk }
                    Text { text: qsTr("Turning and flipping a JPEG on its own loses nothing"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.okInk }
                }
                Rectangle {
                    width: parent.width; height: 32
                    radius: Tokens.ir; color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("New size"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideText }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: panel.ed.croppedSize.width + " × " + panel.ed.croppedSize.height + " px · " + (panel.ed.croppedSize.width * panel.ed.croppedSize.height / 1e6).toFixed(1) + " MP"
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideText
                    }
                }
                PillButton { text: qsTr("Undo the crop"); command: "undoCrop"; visible: panel.r.crop !== undefined; onClicked: panel.action(command) }
            }

            // ======== Looks ========
            Column {
                visible: panel.ed.tool === "Looks"
                width: parent.width; spacing: 9
                Grid {
                    columns: 3; spacing: 7
                    Repeater {
                        model: [{ id: "original", t: qsTr("Original") }, { id: "vivid", t: qsTr("Vivid") }, { id: "warm", t: qsTr("Warm") }, { id: "cool", t: qsTr("Cool") },
                                { id: "matte", t: qsTr("Matte") }, { id: "faded", t: qsTr("Faded") }, { id: "steel", t: qsTr("Steel") }, { id: "ember", t: qsTr("Ember") },
                                { id: "harbour", t: qsTr("Harbour") }, { id: "silver", t: qsTr("Silver") }, { id: "noir", t: qsTr("Noir") }, { id: "sepia", t: qsTr("Sepia") }]
                        delegate: Column {
                            required property var modelData
                            readonly property bool on: (panel.r.look || "original") === modelData.id
                            width: (pane.width - 14) / 3; spacing: 4
                            Item {
                                width: parent.width; height: 62
                                Rectangle { anchors.fill: parent; anchors.margins: -3; visible: parent.parent.on; radius: Tokens.square ? 0 : 7; color: "transparent"; border.width: 2; border.color: Tokens.acc }
                                Image {
                                    anchors.fill: parent
                                    fillMode: Image.PreserveAspectCrop
                                    cache: false
                                    sourceSize: Qt.size(180, 124)
                                    source: "image://look/" + modelData.id + "/" + panel.ed.lookRev
                                }
                                MouseArea { anchors.fill: parent; onClicked: panel.ed.setLook(modelData.id) }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.t
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: parent.on ? Font.Bold : Font.Medium; color: parent.on ? Tokens.acc : Tokens.sideText }
                        }
                    }
                }
                EditSlider {
                    width: parent.width; label: qsTr("Strength"); from: 0; to: 100; suffix: "%"
                    enabled: (panel.r.look || "") !== ""
                    value: panel.r.lookStrength ?? 100
                    onMoved: (v) => panel.ed.set("lookStrength", v); onReleased: panel.ed.commit()
                }
                Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("A look is a set of the Adjust sliders and a curve, so Adjust can fine-tune it afterwards."); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
            }

            // ======== Retouch ========
            Column {
                visible: panel.ed.tool === "Retouch"
                width: parent.width; spacing: 9
                Row {
                    width: parent.width; spacing: 6
                    Repeater {
                        model: [{ id: "heal", d: Icons.ic.bandage, t: qsTr("Heal") }, { id: "clone", d: Icons.ic.stamp, t: qsTr("Clone") }, { id: "redeye", d: Icons.ic.eye, t: qsTr("Red eye") }]
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 12) / 3; height: 54
                            on: panel.retouchMode === modelData.id
                            onClicked: panel.retouchMode = modelData.id
                            Column {
                                anchors.centerIn: parent; spacing: 4
                                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 18; lineWidth: 2.1; path: modelData.d; color: parent.parent.on ? Tokens.acc : Tokens.sideText }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: parent.parent.on ? Font.Bold : Font.Medium; color: parent.parent.on ? Tokens.acc : Tokens.sideText }
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: panel.retouchMode === "heal" ? qsTr("Paint over a spot, a wire or a stray hair: the texture around it fills the gap.")
                        : panel.retouchMode === "clone" ? qsTr("Ctrl-click where to copy from, then paint where it goes.")
                        : qsTr("Click each eye; the red in it turns dark.")
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideText
                }
                EditSlider { width: parent.width; label: qsTr("Brush size"); from: 0.5; to: 12; step: 0.1; decimals: 1; suffix: "%"; value: panel.brushSize * 100; onMoved: (v) => panel.brushSize = v / 100 }
                EditSlider { visible: panel.retouchMode !== "redeye"; width: parent.width; label: qsTr("Soft edge"); from: 0; to: 100; suffix: "%"; value: panel.brushSoft * 100; onMoved: (v) => panel.brushSoft = v / 100 }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: qsTr("%n fixes so far · Undo takes the last one back", "", (panel.r.spots || []).length)
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
                }
                Rectangle {
                    width: parent.width; height: noAi.height + 18
                    radius: Tokens.ir; color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
                    Text {
                        id: noAi
                        x: 10; y: 9; width: parent.width - 20; wrapMode: Text.WordWrap
                        text: qsTr("Worked out from the pixels around, on this computer. No AI, nothing sent anywhere.")
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
                    }
                }
            }

            // ======== Mark up ========
            Column {
                visible: panel.ed.tool === "Mark up"
                width: parent.width; spacing: 9
                Text { visible: !panel.ed.markupReady; text: qsTr("Getting the picture ready…"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
                Text { text: qsTr("Tool"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted }
                Grid {
                    id: markGrid
                    columns: 6; spacing: 5
                    Repeater {
                        model: panel.markToolList
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 25) / 6; height: 34
                            on: markTools.current === modelData.id
                            tip: modelData.t
                            Accessible.name: modelData.t
                            onClicked: markTools.current = modelData.id
                            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.1; path: modelData.d; color: parent.on ? Tokens.acc : Tokens.sideText }
                        }
                    }
                }
                QtObject { id: markTools; property string current: "arrow" }
                Text { text: qsTr("Colour and line"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted; topPadding: 4 }
                ColourSwatches { width: parent.width; current: panel.drawColour; onPicked: (c) => panel.drawColour = c }
                WidthPicker { width: parent.width; current: panel.drawWidth; onPicked: (v) => panel.drawWidth = v }
                StylePicker { width: parent.width; current: panel.drawStyle; onPicked: (v) => panel.drawStyle = v }
                Text { text: qsTr("Hide part of it"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted; topPadding: 4 }
                Row {
                    width: parent.width; spacing: 6
                    Repeater {
                        model: [{ id: "blur", t: qsTr("Blur"), sw: "blur" }, { id: "pixelate", t: qsTr("Pixelate"), sw: "pix" }, { id: "bar", t: qsTr("Black bar"), sw: "bar" }]
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 12) / 3; height: 54
                            on: modelData.id === "bar" ? (markTools.current === "rect" && panel.drawFill === "solid" && panel.drawColour === "#000000") : markTools.current === modelData.id
                            onClicked: {
                                if (modelData.id === "bar") { markTools.current = "rect"; panel.drawFill = "solid"; panel.drawColour = "#000000" }
                                else markTools.current = modelData.id
                            }
                            Column {
                                anchors.centerIn: parent; spacing: 4
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 40; height: 18; radius: 3
                                    color: modelData.sw === "bar" ? "#000000" : "#94A3B8"
                                    gradient: modelData.sw === "blur" ? blurGrad : null
                                    Gradient { id: blurGrad; orientation: Gradient.Horizontal; GradientStop { position: 0; color: "#94A3B8" } GradientStop { position: 0.5; color: "#CBD5E1" } GradientStop { position: 1; color: "#94A3B8" } }
                                    Grid {
                                        visible: modelData.sw === "pix"
                                        anchors.fill: parent; columns: 8
                                        Repeater { model: 16; delegate: Rectangle { required property int index; width: 5; height: 9; color: (index + Math.floor(index / 8)) % 2 ? "#64748B" : "#CBD5E1" } }
                                    }
                                }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: parent.parent.on ? Font.Bold : Font.Medium; color: Tokens.sideText }
                            }
                        }
                    }
                }
                Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("Hidden parts are replaced in the saved picture, so nobody can take the blur off later. Black bars are the surest."); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted }
            }

            // ======== Resize ========
            Column {
                visible: panel.ed.tool === "Resize"
                width: parent.width; spacing: 9
                readonly property size base: panel.ed.croppedSize
                readonly property size now: panel.ed.resultSize
                Grid {
                    columns: 2; spacing: 6
                    Repeater {
                        model: [{ px: 0, t: qsTr("The original") }, { px: 1600, t: qsTr("For mail") }, { px: 2048, t: qsTr("For the web") },
                                { px: 3840, t: qsTr("4K screen") }, { px: -2, t: qsTr("Half") }, { px: 1080, t: qsTr("Phone wallpaper") }]
                        delegate: EditChip {
                            required property var modelData
                            readonly property int target: modelData.px === -2 ? Math.round(Math.max(parent.parent.base.width, parent.parent.base.height) / 2) : modelData.px
                            width: (pane.width - 6) / 2
                            text: modelData.t
                            sub: modelData.px === 0 ? parent.parent.base.width + " × " + parent.parent.base.height : qsTr("%1 px across the long side").arg(target)
                            on: modelData.px === 0 ? (panel.r.resize === undefined) : (panel.r.resize !== undefined && Math.max(parent.parent.now.width, parent.parent.now.height) === target)
                            enabled: modelData.px === 0 || target < Math.max(parent.parent.base.width, parent.parent.base.height) * 4
                            onClicked: panel.ed.setResizeLongest(modelData.px === 0 ? 0 : target)
                        }
                    }
                }
                Row {
                    width: parent.width; spacing: 6
                    Column {
                        width: (parent.width - 6) / 2; spacing: 3
                        Text { text: qsTr("Width"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
                        Field {
                            id: wField; width: parent.width; name: qsTr("Width in pixels")
                            text: panel.ed.resultSize.width
                            onAccepted: { const w = parseInt(text); if (w > 0) panel.ed.setResize(w, Math.round(w * panel.ed.croppedSize.height / panel.ed.croppedSize.width)) }
                        }
                    }
                    Column {
                        width: (parent.width - 6) / 2; spacing: 3
                        Text { text: qsTr("Height"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
                        Field {
                            width: parent.width; name: qsTr("Height in pixels")
                            text: panel.ed.resultSize.height
                            onAccepted: { const h = parseInt(text); if (h > 0) panel.ed.setResize(Math.round(h * panel.ed.croppedSize.width / panel.ed.croppedSize.height), h) }
                        }
                    }
                }
                Row {
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: Icons.ic.lock; color: Tokens.acc }
                    Text { text: qsTr("Keeps its shape · %1% of the original").arg(Math.round(100 * panel.ed.resultSize.width / Math.max(1, panel.ed.croppedSize.width))); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.acc }
                }
                Rectangle {
                    width: parent.width; height: 32
                    radius: Tokens.ir; color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Printed at 300 dots an inch"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideText }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: (panel.ed.resultSize.width / 300 * 2.54).toFixed(1) + " × " + (panel.ed.resultSize.height / 300 * 2.54).toFixed(1) + " cm"
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideText
                    }
                }
                Text { text: qsTr("How it shrinks"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; color: Tokens.sideMuted }
                Row {
                    width: parent.width; spacing: 6
                    EditChip { width: (pane.width - 6) / 2; text: qsTr("Sharpest"); on: panel.r.sharpestResize !== false; onClicked: panel.ed.set("sharpestResize", true) }
                    EditChip { width: (pane.width - 6) / 2; text: qsTr("Smoothest"); on: panel.r.sharpestResize === false; onClicked: panel.ed.set("sharpestResize", false) }
                }
            }

            // ======== Export ========
            Column {
                visible: panel.ed.tool === "Export"
                width: parent.width; spacing: 9
                Grid {
                    columns: 5; spacing: 5
                    Repeater {
                        model: panel.ed.kinds
                        delegate: EditChip {
                            required property var modelData
                            width: (pane.width - 20) / 5; height: 32
                            text: modelData.name; fontSize: 11
                            enabled: modelData.available
                            on: panel.exportOptions.kind === modelData.id
                            onClicked: panel.exportSet("kind", modelData.id)
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: ({ jpeg: qsTr("JPEG: opens everywhere. Good for photos."), png: qsTr("PNG: no loss at all; big for photos, right for drawings and screenshots."),
                             webp: qsTr("WebP: small and sharp, opens in every new program."), avif: qsTr("AVIF: very small, for phones and new browsers."),
                             heic: qsTr("HEIC: what iPhones take; small."), jxl: qsTr("JPEG XL: small and sharp; fewer programs open it yet."),
                             tiff: qsTr("TIFF: for printing and archives; big."), gif: qsTr("GIF: 256 colours only; for very old programs."),
                             bmp: qsTr("BMP: no compression; for very old programs."), ico: qsTr("ICO: an icon (at most 256 × 256)."), qoi: qsTr("QOI: fast and lossless; few programs open it.") })[panel.exportOptions.kind] || ""
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideMuted
                }
                EditSlider {
                    width: parent.width
                    visible: (panel.ed.kinds.find((k) => k.id === panel.exportOptions.kind) || {}).lossy === true
                    label: qsTr("Quality"); from: 10; to: 100
                    value: panel.exportOptions.quality
                    suffix: panel.ed.estimate.text ? " · " + qsTr("about %1").arg(panel.ed.estimate.text) : ""
                    onMoved: (v) => { const o = Object.assign({}, panel.exportOptions); o.quality = v; panel.exportOptions = o }
                    onReleased: panel.exportSet("quality", panel.exportOptions.quality)
                }
                Text {
                    visible: !!panel.ed.estimate.text
                    text: qsTr("About %1 (was %2)").arg(panel.ed.estimate.text || "").arg(panel.ed.estimate.was || "")
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.sideText
                }
                Row {
                    width: parent.width; spacing: 6
                    Repeater {
                        model: [{ id: "peek-original", t: qsTr("The original, 100%") }, { id: "peek-saved", t: qsTr("As it will be saved, 100%") }]
                        delegate: Column {
                            required property var modelData
                            width: (pane.width - 6) / 2; spacing: 3
                            Image {
                                width: parent.width; height: 80
                                fillMode: Image.PreserveAspectCrop
                                cache: false
                                source: "image://edit/" + modelData.id + "/" + (panel.ed.estimate.rev || 0)
                            }
                            Text { text: modelData.t; font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
                        }
                    }
                }
                PanelSwitch { width: parent.width; text: qsTr("Keep camera details"); sub: qsTr("date, camera and lens"); checked: panel.exportOptions.keepDetails; onToggled: (on) => panel.exportSet("keepDetails", on) }
                PanelSwitch { width: parent.width; text: qsTr("Keep where it was taken"); sub: qsTr("off for copies unless you turn it on"); checked: panel.exportOptions.keepLocation; onToggled: (on) => panel.exportSet("keepLocation", on) }
                PanelSwitch { width: parent.width; text: qsTr("Colours for any screen"); sub: qsTr("Display P3 and others turned into sRGB"); checked: panel.exportOptions.sRGB; onToggled: (on) => panel.exportSet("sRGB", on) }
                Column {
                    width: parent.width; spacing: 3
                    Text { text: qsTr("Name of the copy"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
                    Field {
                        id: copyName
                        width: parent.width; name: qsTr("Name of the copy")
                        property string kind: ""
                        function fill() { kind = panel.exportOptions.kind; text = panel.ed.path !== "" ? panel.ed.copyName(kind) : "" }
                        Component.onCompleted: fill()
                        // A new picture (or a new kind) gets its own name, even after typing one
                        Connections { target: panel.ed; function onActiveChanged() { copyName.fill() } }
                        Connections { target: panel; function onExportOptionsChanged() { if (panel.exportOptions.kind !== copyName.kind) copyName.fill() } }
                    }
                }
                PushButton {
                    property string command: "saveCopy"
                    width: parent.width; primary: true; text: panel.ed.busy ? qsTr("Saving…") : qsTr("Save a copy")
                    enabled: !panel.ed.busy
                    onClicked: panel.action(command)
                }
                PushButton {
                    property string command: "replaceOriginal"
                    width: parent.width; enabled: panel.ed.canReplace && !panel.ed.busy
                    text: panel.ed.canReplace ? qsTr("Replace the original (it's kept for Revert)") : qsTr("This kind can't be replaced: save a copy")
                    onClicked: panel.action(command)
                }
            }
        }
    }
    ScrollBar { flickable: flick }

    // ---- Revert, Cancel, Done ----
    Item {
        id: footer
        visible: panel.ed.tool !== "Export"
        y: parent.height - (visible ? 52 : 0); width: parent.width; height: 52
        Rectangle { width: parent.width; height: 1; color: Tokens.line }
        Text {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(implicitWidth, parent.width - 14 - footButtons.width - 14 - 8))
            elide: Text.ElideRight
            text: panel.ed.hasBackup ? qsTr("Revert to original") : panel.ed.modified ? qsTr("Reset all") : ""
            font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.acc
            MouseArea { anchors.fill: parent; onClicked: panel.revertClicked() }
            Accessible.role: Accessible.Button
            Accessible.name: text
        }
        Row {
            id: footButtons
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                id: cancelButton
                property string command: "cancelEdit"; text: qsTr("Cancel"); fontSize: 12; onClicked: panel.cancelClicked()
                HoverHandler { id: cancelHover }
                HoverTip { target: cancelButton; hovered: cancelHover.hovered; command: cancelButton.command; text: cancelButton.text }
            }
            PushButton {
                id: doneButton
                property string command: "doneEdit"; text: panel.ed.busy ? qsTr("Saving…") : qsTr("Done"); primary: true; fontSize: 12; enabled: !panel.ed.busy; onClicked: panel.doneClicked()
                HoverHandler { id: doneHover }
                HoverTip { target: doneButton; hovered: doneHover.hovered && !panel.ed.busy; command: doneButton.command; text: doneButton.text }
            }
        }
    }

    component Group: Text {
        width: parent.width
        font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
        color: Tokens.sideMuted
        topPadding: 4
    }
    component Slide: EditSlider {
        property string key: ""
        width: parent.width
        value: panel.r[key] ?? 0
        onMoved: (v) => panel.ed.set(key, v)
        onReleased: panel.ed.commit()
        onResetRequested: panel.ed.reset(key)
    }

    // ---- the curve: five points per channel, dragged up and down ----
    component CurveBox: Item {
        id: cb
        property string channel: "curve"
        readonly property var pts: {
            const p = panel.r[channel]
            if (p && p.length >= 2) return p
            return [[0, 0], [0.25, 0.25], [0.5, 0.5], [0.75, 0.75], [1, 1]]
        }
        Row {
            id: chans
            spacing: 4
            Repeater {
                model: [{ id: "curve", t: qsTr("All") }, { id: "curveR", t: qsTr("Red") }, { id: "curveG", t: qsTr("Green") }, { id: "curveB", t: qsTr("Blue") }]
                delegate: PillButton { required property var modelData; text: modelData.t; on: cb.channel === modelData.id; onClicked: cb.channel = modelData.id }
            }
        }
        Rectangle {
            id: box
            y: chans.height + 6; width: parent.width; height: parent.height - y
            radius: Tokens.square ? 0 : 6
            color: Tokens.tile; border.width: 1; border.color: Tokens.ringOff
            Repeater { model: 3; delegate: Rectangle { required property int index; x: (index + 1) * box.width / 4; width: 1; height: box.height; color: Tokens.line } }
            Repeater { model: 3; delegate: Rectangle { required property int index; y: (index + 1) * box.height / 4; height: 1; width: box.width; color: Tokens.line } }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 2
                    strokeColor: Tokens.mono ? Tokens.ink : cb.channel === "curveR" ? "#EF4444" : cb.channel === "curveG" ? "#22C55E" : cb.channel === "curveB" ? "#3B82F6" : Tokens.sideText
                    fillColor: "transparent"
                    PathPolyline { path: cb.pts.map((p) => Qt.point(p[0] * box.width, (1 - p[1]) * box.height)) }
                }
            }
            Repeater {
                model: cb.pts.length
                delegate: Rectangle {
                    required property int index
                    readonly property var p: cb.pts[index]
                    x: p[0] * box.width - 6; y: (1 - p[1]) * box.height - 6
                    width: 12; height: 12; radius: Tokens.round ? 6 : 0
                    color: "#FFFFFF"; border.width: 1.5; border.color: Tokens.mono ? Tokens.ink : Tokens.acc
                    MouseArea {
                        anchors.fill: parent; anchors.margins: -6
                        preventStealing: true
                        onPositionChanged: (m) => {
                            if (!pressed) return
                            const y = 1 - Math.max(0, Math.min(1, (parent.y + m.y) / box.height))
                            const next = cb.pts.map((q) => [q[0], q[1]])
                            next[parent.index][1] = Math.round(y * 100) / 100
                            panel.ed.set(cb.channel, next)
                        }
                        onReleased: panel.ed.commit()
                        onDoubleClicked: panel.ed.reset(cb.channel)
                    }
                }
            }
        }
    }
}
