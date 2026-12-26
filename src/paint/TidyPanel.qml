import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// Tidy shapes: on or off, the shapes it knows (each drawn rough, then
// tidied), and whether a tidied shape is an outline, filled or both
Column {
    id: panel
    spacing: 8
    readonly property var s: PaintApp.settings
    readonly property color hue: "#7C3AED"
    function mixWhite(f) { const c = Qt.color(hue); return Qt.rgba(c.r + (1 - c.r) * f, c.g + (1 - c.g) * f, c.b + (1 - c.b) * f, 1) }
    function mixWith(other, f) { const c = Qt.color(hue), o = Qt.color(other); return Qt.rgba(c.r + (o.r - c.r) * f, c.g + (o.g - c.g) * f, c.b + (o.b - c.b) * f, 1) }
    readonly property var names: ({ line: qsTr("Line"), arrow: qsTr("Arrow"), rectangle: qsTr("Rectangle"), circle: qsTr("Circle"),
                                    triangle: qsTr("Triangle"), diamond: qsTr("Diamond") })
    readonly property color roughInk: Tokens.mono ? Qt.rgba(0, 0, 0, 0.35) : Tokens.dark ? Qt.rgba(1, 1, 1, 0.35) : "#94A3B8"
    readonly property color neatInk: Tokens.accFill

    // The card: on or off, and what it does
    Item {
        width: parent.width
        height: hero.implicitHeight + 24
        Rectangle {
            visible: Tokens.mono
            x: 2; y: 2; width: parent.width; height: parent.height
            color: Tokens.ink
        }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.heroR
            // Washed in violet: deep at night, light by day, flat in the classic themes
            color: Tokens.mono ? Tokens.paper : Tokens.dark ? "transparent" : Tokens.unix ? panel.mixWith("#D3D6DE", 0.88) : Tokens.gray ? panel.mixWhite(0.9) : "transparent"
            gradient: Tokens.mono ? null : Tokens.dark ? darkWash : Tokens.classic ? null : Tokens.gel ? gelWash : lightWash
            border.width: 1
            border.color: Tokens.mono ? Tokens.ink : Tokens.dark ? Tokens.rgba(panel.hue, 0.38) : Tokens.unix ? "#5E6373" : Tokens.gray ? "#888888" : panel.mixWhite(0.7)
            Gradient {
                id: lightWash
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: panel.mixWhite(0.8) }
                GradientStop { position: 0.55; color: panel.mixWhite(0.94) }
                GradientStop { position: 1; color: panel.mixWhite(0.86) }
            }
            Gradient {
                id: darkWash
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Tokens.rgba(panel.hue, 0.26) }
                GradientStop { position: 0.55; color: Tokens.rgba(panel.hue, 0.10) }
                GradientStop { position: 1; color: Tokens.rgba(panel.hue, 0.18) }
            }
            Gradient {
                id: gelWash
                GradientStop { position: 0; color: panel.mixWhite(0.78) }
                GradientStop { position: 1; color: panel.mixWhite(0.93) }
            }
        }
        Column {
            id: hero
            x: 12; y: 12
            width: parent.width - 24
            spacing: 6
            Item {
                width: parent.width; height: 20
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Tidy shapes")
                    color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                }
                PanelSwitch {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    name: qsTr("Tidy shapes")
                    checked: panel.s["tidy.on"] === true
                    onToggled: (on) => PaintApp.set("tidy.on", on)
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Hold still for a moment at the end of a stroke, and the shape you meant is drawn neatly instead.")
                color: Tokens.muted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
            }
        }
    }

    Item { width: 1; height: 6 }
    Text {
        text: qsTr("Shapes it knows")
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Grid {
        width: parent.width
        columns: 3
        columnSpacing: 8; rowSpacing: 8
        Repeater {
            model: Icons.tidyKinds
            delegate: Item {
                required property var modelData
                width: (panel.width - 16) / 3; height: 70
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.tileR
                    color: Tokens.tile
                    border.width: 1; border.color: Tokens.ringOff
                }
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    x: (parent.width - 60) / 2; y: 7
                    width: 60; height: 40
                    ShapePath {
                        strokeColor: panel.roughInk; strokeWidth: 2.4; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: modelData.rough }
                    }
                    ShapePath {
                        strokeColor: panel.neatInk; strokeWidth: 2.4; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: modelData.neat }
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 49
                    text: panel.names[modelData.id]
                    color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
        }
    }

    Item { width: 1; height: 6 }
    Text {
        text: qsTr("A tidied shape is")
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Row {
        spacing: 8
        Accessible.role: Accessible.RadioButton
        Repeater {
            model: [{ id: "outline", label: qsTr("Outline", "a shape: only its lines, not filled in") }, { id: "filled", label: qsTr("Filled") }, { id: "both", label: qsTr("Both") }]
            delegate: Tile {
                id: fillTile
                required property var modelData
                width: (panel.width - 16) / 3; height: 60
                padding: 7
                label: modelData.label
                on: panel.s["tidy.fill"] === modelData.id
                onClicked: PaintApp.set("tidy.fill", modelData.id)
                content: Rectangle {
                    x: (fillTile.width - 14 - 24) / 2; y: 3
                    width: 24; height: 18
                    radius: Tokens.square ? 0 : 3
                    color: fillTile.modelData.id === "outline" ? "transparent" : fillTile.modelData.id === "filled" ? Tokens.accFill : (Tokens.mono ? Tokens.paper : Tokens.accSoft)
                    border.width: fillTile.modelData.id === "filled" ? 0 : 2.4
                    border.color: Tokens.accFill
                }
            }
        }
    }
}
