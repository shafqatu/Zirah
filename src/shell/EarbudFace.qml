import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// Someone with one earbud in, and the other just taken out (the card "Paused").
// `side`: the bud that's out. 360 x 150, as wide as it's given.
Item {
    id: face
    property string side: "right"
    property string shape: "stem"
    readonly property bool mono: Theme.c.mono
    readonly property color skin: mono ? Theme.c.bg : "#C98F6B"
    readonly property color hair: mono ? Theme.c.text : "#3B2A22"
    readonly property color shirt: mono ? Theme.c.text : Theme.t.dark ? "#6366F1" : "#4F46E5"
    readonly property color line: mono ? Theme.c.text : "#2B2230"
    implicitWidth: 360; implicitHeight: 150
    Accessible.role: Accessible.Graphic
    Accessible.name: side === "right" ? qsTr("The left earbud is in the ear, the right one has been taken out") : qsTr("The right earbud is in the ear, the left one has been taken out")
    component Piece: Shape {
        id: piece
        property string path
        property color fill: "transparent"
        property real thick: 2
        property color stroke: face.line
        property bool dotted: false
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: piece.fill; strokeColor: piece.stroke; strokeWidth: piece.thick; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            strokeStyle: piece.dotted ? ShapePath.DashLine : ShapePath.SolidLine
            dashPattern: [0.3, 2.3]
            PathSvg { path: piece.path }
        }
    }
    function oval(x, y, rx, ry) { return `M${x - rx} ${y}a${rx} ${ry} 0 1 0 ${2 * rx} 0a${rx} ${ry} 0 1 0 ${-2 * rx} 0z` }
    Item {
        width: 360; height: 150
        anchors.centerIn: parent
        // (their left is on our right)
        transform: Scale { origin.x: 180; xScale: face.side === "right" ? -1 : 1 }
        Piece { path: "M118 150c2-22 20-30 36-33v-14h36v14c16 3 34 11 36 33z"; fill: face.shirt }
        Piece { path: face.oval(172, 66, 40, 47); fill: face.skin }
        Piece { path: "M131 60c-4-34 14-50 41-50s46 14 41 50c-8-4-12-14-14-22-14 8-42 10-56 4-2 8-6 14-12 18z"; fill: face.hair }
        Piece { path: "M156 68v4 M188 68v4 M162 90c6 5 14 5 20 0"; thick: 3 }
        Piece { path: face.oval(131, 70, 7, 11) + " " + face.oval(213, 70, 7, 11); fill: face.skin }
        Earbud { x: 100; y: 50; tall: 136 * 0.38; shape: face.shape }
        Piece { path: "M222 66c14-10 26-10 38-2"; thick: 3; dotted: true; stroke: face.mono ? Theme.c.text : Theme.t.dark ? "#A5B4FC" : "#4F46E5" }
        Earbud { x: 258; y: 34; tall: 136 * 0.62; mirrored: true; rotation: 14; shape: face.shape }
    }
}
