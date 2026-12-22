import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "earbud.js" as E

// A battery drawn round its picture: the left or right bud, a headset, or the
// case (`part`: left, right, one, box), with the percentage and a word under it.
// `deep`: on a deep-coloured card. Level -1: they don't say; only the picture.
Item {
    id: bat
    property string part: "left"
    property string shape: "stem"
    property int level: -1
    property bool charging: false
    property string label: ""
    property string what: label         // for the screen reader
    property bool deep: false
    property bool night: Theme.t.dark === true
    property real across: 88
    property color ink: deep ? (Theme.c.mono ? Theme.c.bg : "#FFFFFF") : Theme.c.text
    property real wordSize: 13
    readonly property var c: Theme.c
    readonly property bool classic: Theme.t.style === "unix" || Theme.t.style === "gray"
    readonly property bool low: level >= 0 && level <= 20 && !charging
    readonly property color fill: deep ? (low && !c.mono ? "#FCA5A5" : c.mono ? c.bg : "#FFFFFF") : c.mono ? c.text : low ? c.bad : c.ok
    readonly property color track: deep ? (c.mono ? Qt.rgba(0.5, 0.5, 0.5, 1) : Qt.rgba(1, 1, 1, 0.18)) : c.mono ? Qt.rgba(0.5, 0.5, 0.5, 0.45) : night ? Qt.rgba(1, 1, 1, 0.14) : classic ? "#AEB3C2" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10)
    readonly property color well: deep ? (c.mono ? c.text : Qt.rgba(1, 1, 1, 0.10)) : c.mono ? c.bg : night ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(1, 1, 1, 0.7)
    readonly property real u: across / 100
    implicitWidth: Math.max(across, word.implicitWidth)
    implicitHeight: col.implicitHeight
    Accessible.role: Accessible.Indicator
    Accessible.name: level < 0 ? what : charging ? qsTr("%1: %2%, charging").arg(what).arg(level) : qsTr("%1: %2%").arg(what).arg(level)

    Column {
        id: col
        width: bat.width
        spacing: 4
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: bat.across; height: bat.across
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: bat.well; strokeColor: bat.track; strokeWidth: 6 * bat.u
                    PathAngleArc { centerX: 50 * bat.u; centerY: 50 * bat.u; radiusX: 46 * bat.u; radiusY: 46 * bat.u; startAngle: -90; sweepAngle: 360 }
                }
                ShapePath {
                    fillColor: "transparent"; strokeColor: bat.level > 0 ? bat.fill : "transparent"; strokeWidth: 6 * bat.u; capStyle: ShapePath.RoundCap
                    PathAngleArc { centerX: 50 * bat.u; centerY: 50 * bat.u; radiusX: 46 * bat.u; radiusY: 46 * bat.u; startAngle: -90; sweepAngle: 3.6 * Math.max(0, Math.min(100, bat.level)) }
                }
            }
            Earbud {
                visible: bat.part !== "box"
                anchors.centerIn: parent
                tall: 62 * bat.u
                shape: bat.part === "one" ? (bat.shape === "headset" ? "headset" : bat.shape) : bat.shape === "headset" ? "stem" : bat.shape
                mirrored: bat.part === "left"
                night: bat.night && !bat.deep
            }
            EarbudCase {
                visible: bat.part === "box"
                anchors.centerIn: parent
                tall: 47.5 * bat.u
                night: bat.night && !bat.deep
            }
        }
        Row {
            visible: bat.level >= 0
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 3
            PathIcon { visible: bat.charging; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; color: bat.ink; path: E.icons.bolt }
            Text { text: qsTr("%1%").arg(bat.level); color: bat.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(bat.wordSize); font.weight: Font.Bold; font.features: { "tnum": 1 } }
        }
        Text {
            id: word
            visible: bat.label !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: -3
            text: bat.label; color: bat.ink; opacity: Theme.c.mono ? 1 : 0.85
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
