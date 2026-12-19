import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Installer

// "Suggested", in the dashed tone of a locker that's thrown away (src/once/window/DashedBox.qml)
Item {
    id: chip
    readonly property var c: Theme.c
    readonly property color line: Look.mono ? chip.c.text : Look.dark ? Look.alpha("#60A5FA", 0.6) : Look.alpha(c.accent, 0.55)
    width: word.implicitWidth + 14; height: 18
    Rectangle {
        anchors.fill: parent; radius: chip.c.square ? 0 : 9
        color: Look.mono ? chip.c.bg : Look.dark ? Look.alpha("#60A5FA", 0.18) : Look.alpha(chip.c.accent, 0.1)
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        ShapePath {
            strokeColor: chip.line; strokeWidth: 1; fillColor: "transparent"
            strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
            PathRectangle { x: 0.5; y: 0.5; width: chip.width - 1; height: chip.height - 1; radius: chip.c.square ? 0 : 9 }
        }
    }
    Text {
        id: word
        anchors.centerIn: parent
        text: qsTr("Suggested")
        color: Look.mono ? chip.c.text : Look.dark ? "#BFDBFE" : Look.mix(chip.c.accent, "#0F172A", 0.3)
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
    }
}
