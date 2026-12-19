import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Paint
import "PaintIcons.js" as Icons

// The brushes, each shown by the stroke it makes; how soft; and what pen
// pressure changes, with the Light hand ↔ Firm hand curve
PopCard {
    id: pop
    property string tool: "brush"
    signal closed()
    width: 430
    readonly property var s: PaintApp.settings
    readonly property real firmness: (s["pressure.firmness"] !== undefined ? s["pressure.firmness"] : 38) / 100
    function curve(p) { return Math.pow(p, Math.exp((firmness - 0.5) * 2.2)) }
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Brushes")

    Column {
        width: pop.innerWidth
        spacing: 12

        Grid {
            columns: 4
            columnSpacing: 8; rowSpacing: 8
            Accessible.role: Accessible.RadioButton
            Repeater {
                model: PaintApp.brushes
                delegate: Tile {
                    id: bt
                    required property var modelData
                    width: (pop.innerWidth - 24) / 4; height: 72
                    padding: 6
                    label: modelData.name
                    on: pop.s[pop.tool + ".preset"] === modelData.id
                    onClicked: PaintApp.setPreset(pop.tool, modelData.id)
                    content: Image {
                        x: (bt.width - 12 - 88) / 2
                        width: 88; height: 40
                        sourceSize: Qt.size(176, 80)
                        source: "image://paint/brush/" + bt.modelData.id + "/" + String(Tokens.mono ? Tokens.ink : bt.modelData.tile).replace("#", "")
                    }
                }
            }
        }
        BarSlider {
            label: qsTr("Softness")
            trackWidth: pop.innerWidth - 150
            value: pop.s[pop.tool + ".softness"] || 0
            valueText: qsTr("%1%").arg(pop.s[pop.tool + ".softness"] || 0)
            onMoved: (v) => PaintApp.setToolValue(pop.tool, "softness", Math.round(v))
        }
        Rectangle { width: parent.width; height: 1; color: Tokens.popLine }
        Item {
            width: parent.width
            height: Math.max(pressureCol.implicitHeight, 77)
            Column {
                id: pressureCol
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 124
                spacing: 8
                Text { text: qsTr("Pen pressure changes"); color: Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Row {
                    spacing: 6
                    Repeater {
                        model: [{ id: "size", label: qsTr("Size") }, { id: "opacity", label: qsTr("Opacity") }, { id: "softness", label: qsTr("Softness") }]
                        delegate: BarPill {
                            required property var modelData
                            label: modelData.label
                            on: pop.s["pressure." + modelData.id] === true
                            onClicked: PaintApp.set("pressure." + modelData.id, !on)
                        }
                    }
                }
                Row {
                    spacing: 8
                    Text { id: lightText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Light hand"); color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
                    BarSlider {
                        anchors.verticalCenter: parent.verticalCenter
                        // The track fills the room between the two hands
                        trackWidth: pressureCol.width - lightText.width - firmText.width - 16 - 8
                        value: pop.firmness * 100
                        onMoved: (v) => PaintApp.set("pressure.firmness", Math.round(v))
                        label: ""
                        valueText: ""
                        Accessible.name: qsTr("Light hand or firm hand")
                    }
                    Text { id: firmText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Firm hand"); color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
                }
            }
            // How pressure turns into the stroke
            Rectangle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: 110; height: 77
                radius: Tokens.boxR
                color: Tokens.dark ? Qt.rgba(1, 1, 1, 0.06) : Tokens.mono ? Tokens.paper : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.04)
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("How pressure turns into size")
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    anchors.fill: parent
                    scale: 1.1; transformOrigin: Item.TopLeft
                    ShapePath {
                        strokeColor: Tokens.popMuted; strokeWidth: 1.5; fillColor: "transparent"
                        PathSvg { path: "M10 60H92 M10 60V8" }
                    }
                    ShapePath {
                        strokeColor: Tokens.popMuted; strokeWidth: 1; fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                        PathSvg { path: "M10 60L92 10" }
                    }
                    ShapePath {
                        strokeColor: Tokens.accFill; strokeWidth: 3; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathPolyline { path: { const pts = []; for (let i = 0; i <= 24; ++i) { const p = i / 24; pts.push(Qt.point(10 + 82 * p, 60 - 50 * pop.curve(p))) } return pts } }
                    }
                }
            }
        }
    }
    Keys.onEscapePressed: closed()
}
