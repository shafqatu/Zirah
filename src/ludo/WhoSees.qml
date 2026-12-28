import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// Who can find the game: computers and phones on this Wi-Fi, never the internet
Item {
    id: who
    property var lu
    property string network: ""
    property bool open: true
    implicitWidth: 380
    implicitHeight: 134
    readonly property color line: Theme.c.mono ? Theme.c.text : Theme.dark ? "#D4D4D8" : "#1E293B"
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Only computers and phones on this Wi-Fi can find the game")
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: who.lu.fx.green.wash; strokeColor: who.lu.fx.green.line; strokeWidth: 2
            strokeStyle: ShapePath.DashLine; dashPattern: [3, 2]
            PathSvg { path: "M14 58L130 10l116 48v68H14z" }
        }
        ShapePath {
            fillColor: Theme.c.card; strokeColor: who.line; strokeWidth: 2
            PathSvg { path: "M38 64h44v30H38z M142 64v0 M112 70h36v22h-36z M186 66a4 4 0 0 1 4-4h14a4 4 0 0 1 4 4v30a4 4 0 0 1-4 4h-14a4 4 0 0 1-4-4z" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: who.line; strokeWidth: 2; capStyle: ShapePath.RoundCap
            PathSvg { path: "M52 102h16 M60 94v8 M108 98h44" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: who.lu.fx.green.mid; strokeWidth: 2.4; capStyle: ShapePath.RoundCap
            strokeStyle: ShapePath.DashLine; dashPattern: [1.25, 1.7]
            PathSvg { path: "M84 79h22 M154 79h30" }
        }
        ShapePath {
            fillColor: Theme.c.card; strokeColor: Theme.c.muted; strokeWidth: 2
            PathSvg { path: "M300 58a18 18 0 0 1 33-8 14 14 0 0 1 8 27h-41a10 10 0 0 1 0-19z" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: Theme.c.mono ? Theme.c.text : Theme.c.bad; strokeWidth: 3; capStyle: ShapePath.RoundCap
            PathSvg { path: "M308 92l22 22 M330 92l-22 22" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: Theme.c.muted; strokeWidth: 2; capStyle: ShapePath.RoundCap
            strokeStyle: ShapePath.DashLine; dashPattern: [1, 2.5]
            PathSvg { path: "M250 80h36" }
        }
    }
    component Label: Text {
        property real cx: 0
        x: cx - implicitWidth / 2
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(10.5)
        color: Theme.c.muted
    }
    Text {
        x: 130 - implicitWidth / 2; y: 32
        width: Math.min(implicitWidth, 200)
        elide: Text.ElideRight
        text: who.open ? qsTr("%1 · trusted").arg(who.network) : who.network
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11)
        font.weight: Font.Bold
        font.capitalization: Font.AllUppercase
        color: who.lu.fx.green.ink
    }
    Label { cx: 60; y: 108; text: qsTr("host") }
    Label { cx: 130; y: 108; text: qsTr("Zirah laptop") }
    Label { cx: 197; y: 108; text: qsTr("phone") }
    Label { cx: 318; y: 118; text: qsTr("the internet: never") }
}
