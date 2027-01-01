import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// Est. power: a word and a bar of five steps, tinted like the other cells.
// Never watts: per app it is only an estimate (from processor, graphics and
// network); the real watts are the battery's, on the Power card.
Item {
    id: cell
    property string text: ""
    property int heat: 0
    property int bars: 1
    property bool lit: false
    property bool selected: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var kit: Tm.heat(t)[Math.max(0, Math.min(3, heat))]
    readonly property var tok: Tm.x(t, c)

    Rectangle {
        anchors.fill: parent; anchors.topMargin: -100; anchors.bottomMargin: -100
        visible: cell.lit && !cell.c.mono
        color: cell.tok.wash
    }
    Rectangle {
        id: pill
        anchors.right: parent.right; anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        height: 20
        width: row.implicitWidth + 12
        radius: cell.tok.pillR
        color: cell.kit.bg
        border.width: cell.kit.border !== "transparent" && !cell.kit.dashed ? 1 : 0
        border.color: cell.kit.border
        Hatch { anchors.fill: parent; anchors.margins: 1; visible: cell.kit.hatch === true; color: cell.c.text }
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6
            // (inside its column: smaller letters, then cut short, Hungarian's "Nagyon alacsony";
            // the tip then says it whole)
            Text {
                id: powerWords
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, Math.min(implicitWidth, cell.width - 5 - 12 - 6 - 23 - 4))
                elide: Text.ElideRight; fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(8.5))
                text: cell.text
                color: cell.kit.fg
                font.family: cell.t.font; font.pixelSize: Theme.fs(11.5)
                font.weight: cell.lit ? Math.max(cell.kit.w, 600) : cell.kit.w
                Rectangle { z: -1; anchors.fill: parent; anchors.margins: -1; visible: cell.kit.hatch === true; color: cell.kit.chip || "transparent" }
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    model: 5
                    delegate: Rectangle {
                        required property int index
                        width: 3; height: 10
                        radius: cell.c.square ? 0 : 1
                        color: index < cell.bars
                               ? (cell.heat === 3 && !cell.c.mono ? cell.kit.fg
                                  : cell.c.mono && cell.heat === 3 ? cell.kit.fg
                                  : cell.heat >= 2 && !cell.c.mono ? cell.kit.fg : cell.tok.segOn)
                               : (cell.c.mono && cell.heat === 3 ? Qt.rgba(1, 1, 1, 0.35) : cell.tok.track)
                        border.width: cell.c.mono && index >= cell.bars ? 1 : 0
                        border.color: cell.c.text
                    }
                }
            }
        }
    }
    HoverHandler { id: hover }
    HoverTip { target: pill; hovered: hover.hovered; text: (powerWords.truncated ? cell.text + " · " : "") + qsTr("Estimated from processor, graphics and network"); tipBeside: true }
}
