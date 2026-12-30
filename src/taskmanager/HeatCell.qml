import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// One number in the list, tinted by how hot it is: clear, then amber, then
// red as it nears what this computer can give (the design's heat cells). A
// second, smaller line under it ("1.9 GB today", "+ 120 MB in swap"). The
// sorted column is lit with the accent's wash.
Item {
    id: cell
    property string text: ""
    property string sub: ""
    property int heat: 0
    property bool lit: false          // this column sorts the list
    property bool selected: false     // the row is picked (Mono inks its name only, as drawn)
    property string tip: ""
    property real fontSize: 12.5
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var kit: Tm.heat(t)[Math.max(0, Math.min(3, heat))]
    readonly property var tok: Tm.x(t, c)
    implicitHeight: pill.height + (sub !== "" ? subText.implicitHeight + 1 : 0)

    Rectangle {   // the sorted column's wash
        anchors.fill: parent
        anchors.topMargin: -100; anchors.bottomMargin: -100   // (the row clips it)
        visible: cell.lit && !cell.c.mono
        color: cell.tok.wash
    }
    Column {
        anchors.right: parent.right; anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        Rectangle {
            id: pill
            anchors.right: parent.right
            height: 20
            width: label.implicitWidth + 16
            radius: cell.tok.pillR
            color: cell.kit.bg
            border.width: cell.kit.border !== "transparent" && !cell.kit.dashed ? 1 : 0
            border.color: cell.kit.border
            // Mono's second step: a dashed edge; its third: hatching under the number
            Hatch {
                anchors.fill: parent; anchors.margins: 1
                visible: cell.kit.hatch === true
                color: cell.c.text
            }
            Rectangle {
                visible: cell.kit.hatch === true
                anchors.centerIn: label
                width: label.implicitWidth + 4; height: label.implicitHeight
                color: cell.kit.chip || "transparent"
            }
            Canvas {
                anchors.fill: parent
                visible: cell.kit.dashed === true
                onVisibleChanged: requestPaint()
                onWidthChanged: requestPaint()
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    g.strokeStyle = cell.c.text
                    g.lineWidth = 1
                    g.setLineDash([3, 2])
                    g.strokeRect(0.5, 0.5, width - 1, height - 1)
                }
            }
            Text {
                id: label
                anchors.centerIn: parent
                text: cell.text
                color: cell.kit.fg
                font.family: cell.t.font; font.pixelSize: Theme.fs(cell.fontSize)
                font.weight: cell.lit ? Math.max(cell.kit.w, 600) : cell.kit.w
                font.features: { "tnum": 1 }
            }
        }
        Text {
            id: subText
            visible: cell.sub !== ""
            anchors.right: parent.right; anchors.rightMargin: 6
            // inside its own column, never over the next one's number (HoverTip shows it whole)
            width: Math.min(implicitWidth, cell.width - 11)
            elide: Text.ElideRight
            text: cell.sub
            color: cell.tok.muted2
            font.family: cell.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
    HoverHandler { id: hover; enabled: cell.tip !== "" }
    HoverTip { target: pill; hovered: hover.hovered; text: cell.tip; tipBeside: true }
}
