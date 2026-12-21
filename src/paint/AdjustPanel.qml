import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Paint

// Adjust: brightness, contrast, colour and its strength, and levels over the
// layer's histogram. The picture shows it live; Keep it makes it so.
Column {
    id: panel
    signal action(string id)             // a command of the window's list
    spacing: 12
    readonly property var a: PaintApp.adjust
    function signed(v, unit) { return (v > 0 ? "+" : v < 0 ? "−" : "") + Math.abs(Math.round(v)) + (unit || "") }

    Column {
        spacing: 2
        width: parent.width
        Text {
            text: qsTr("Adjust")
            color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: PaintApp.hasSelection ? qsTr("The selection, in “%1”").arg(PaintApp.currentLayerName) : qsTr("The layer “%1”").arg(PaintApp.currentLayerName)
            color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        }
    }
    PanelSlider {
        width: parent.width
        label: qsTr("Brightness")
        from: -50; to: 50
        value: panel.a.brightness || 0
        valueText: panel.signed(value)
        stops: ["#111827", "#F9FAFB"]
        onMoved: (v) => PaintApp.setAdjust("brightness", v)
    }
    PanelSlider {
        width: parent.width
        label: qsTr("Contrast")
        from: -50; to: 50
        value: panel.a.contrast || 0
        valueText: panel.signed(value)
        stops: ["#9CA3AF", "#111827"]
        onMoved: (v) => PaintApp.setAdjust("contrast", v)
    }
    PanelSlider {
        width: parent.width
        label: qsTr("Colour")
        from: -180; to: 180
        value: panel.a.hue || 0
        valueText: panel.signed(value, "°")
        stops: ["#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF", "#FF0000"]
        onMoved: (v) => PaintApp.setAdjust("hue", v)
    }
    PanelSlider {
        width: parent.width
        label: qsTr("Colour strength")
        from: -100; to: 100
        value: panel.a.saturation || 0
        valueText: panel.signed(value, "%")
        stops: ["#9CA3AF", "#EC4899"]
        onMoved: (v) => PaintApp.setAdjust("saturation", v)
    }

    // Levels: how light or dark the picture is, with the black, middle and white handles
    Column {
        width: parent.width
        spacing: 6
        Text { text: qsTr("Levels"); color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Item {
            id: levels
            width: parent.width; height: 70
            readonly property real x0: 8 * width / 220
            readonly property real span: 204 * width / 220
            readonly property real black: (panel.a.black !== undefined ? panel.a.black : 0) / 255
            readonly property real white: (panel.a.white !== undefined ? panel.a.white : 255) / 255
            // The middle handle sits where the input that becomes mid grey is
            readonly property real midT: Math.pow(0.5, panel.a.gamma || 1)
            readonly property real mid: black + (white - black) * midT
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("How light or dark the picture is")
            Rectangle {
                anchors.fill: parent
                radius: Tokens.boxR
                color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            }
            Repeater {
                model: PaintApp.histogram
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    x: (8 + index * 4) * levels.width / 220
                    width: 3 * levels.width / 220
                    height: Math.round(modelData * 62)
                    y: levels.height - height
                    color: Tokens.mono ? Tokens.ink : Tokens.dark ? Qt.rgba(1, 1, 1, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.45)
                }
            }
            Repeater {
                model: [levels.black, levels.mid, levels.white]
                delegate: Shape {
                    preferredRendererType: Shape.CurveRenderer
                    required property var modelData
                    x: levels.x0 + levels.span * modelData - 6; y: levels.height - 9
                    width: 12; height: 9
                    ShapePath {
                        fillColor: "#FFFFFF"
                        strokeColor: Tokens.mono ? Tokens.ink : Tokens.text
                        strokeWidth: 1
                        PathSvg { path: "M6 9L0 0H12Z" }
                    }
                }
            }
            MouseArea {
                anchors.fill: parent
                property int handle: -1
                function at(mx) { return Math.max(0, Math.min(1, (mx - levels.x0) / levels.span)) }
                onPressed: (e) => {
                    const f = at(e.x)
                    const d = [Math.abs(f - levels.black), Math.abs(f - levels.mid), Math.abs(f - levels.white)]
                    handle = d.indexOf(Math.min(d[0], d[1], d[2]))
                    move(f)
                }
                onPositionChanged: (e) => { if (pressed) move(at(e.x)) }
                function move(f) {
                    if (handle === 0) PaintApp.setAdjust("black", Math.round(Math.min(f, levels.white - 0.02) * 255))
                    else if (handle === 2) PaintApp.setAdjust("white", Math.round(Math.max(f, levels.black + 0.02) * 255))
                    else {
                        const t = Math.max(0.03, Math.min(0.97, (f - levels.black) / Math.max(0.01, levels.white - levels.black)))
                        PaintApp.setAdjust("gamma", Math.log(t) / Math.log(0.5))
                    }
                }
            }
        }
    }
    Row {
        width: parent.width
        spacing: 8
        topPadding: 2
        PushButton {
            width: parent.width - keep.width - 8; height: 32; fontSize: 12
            property string command: "adjust:reset"
            text: qsTr("Back to how it was")
            enabled: PaintApp.adjustPending
            onClicked: panel.action(command)
        }
        PushButton {
            id: keep
            width: implicitWidth + 12; height: 32; fontSize: 12
            primary: true
            property string command: "adjust:keep"
            text: qsTr("Keep it")
            enabled: PaintApp.adjustPending
            onClicked: panel.action(command)
        }
    }
}
