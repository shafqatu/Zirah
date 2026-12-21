import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// The swap part's size (0.9.6): a row on Where's summary (the whole disk,
// beside Windows) and a card on "Choose my own"'s parts. A slider from none
// to the most it may be, set to Zirah's choice until it's moved: as big as
// the memory, at most a quarter of the disk and what leaves Your files its
// least. The part is room for memory that overflows, used after the
// compressed memory (zram) Zirah uses first, and it gets a new key at every
// start (install-helper.cpp, zirah-parts-helper swap-start).
Tile {
    id: row
    property real value: 0            // bytes; 0: none
    property real most: 0             // the slider's end
    property real choice: 0           // Zirah's choice
    property bool stacked: false      // the slider under the words (a narrow card)
    signal moved(real bytes)
    signal reset()

    readonly property var k: Look.k
    readonly property bool atChoice: Math.abs(value - choice) < 1e6
    readonly property real sliderW: stacked ? width - 30 - 86 : Math.min(240, width * 0.3)
    big: true
    height: stacked ? head.height + 13 + 10 + control.height + 13 : Math.max(62, Math.max(head.height, control.height) + 24)
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Swap")

    // The words
    Row {
        id: head
        x: 15; y: row.stacked ? 13 : (row.height - height) / 2
        width: row.stacked ? row.width - 30 : row.width - 30 - row.sliderW - 86 - 16
        spacing: 12
        IconBox {
            id: icon
            anchors.verticalCenter: parent.verticalCenter
            path: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4"
            color: Look.dsk.zirahSoft
            ink: Look.dsk.zirah
        }
        Column {
            width: parent.width - icon.width - parent.spacing
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("Swap"); color: row.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("For memory that overflows, after the compressed memory Zirah uses first. It gets a new key at every start, so nothing in it lasts.")
                color: row.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // The slider and its size, Zirah's choice under it
    Column {
        id: control
        x: row.stacked ? 15 : row.width - 15 - row.sliderW - 86
        y: row.stacked ? head.y + head.height + 10 : (row.height - height) / 2
        spacing: 3
        Row {
            spacing: 10
            ValueSlider {
                anchors.verticalCenter: parent.verticalCenter
                width: row.sliderW
                from: 0
                to: Math.max(1e9, row.most)
                step: 1e9
                value: row.value
                enabled: row.most >= 1e9
                name: qsTr("Swap size")
                // Whole GB; the end is the most it may be
                onMoved: (v) => row.moved(v >= row.most - 0.5e9 ? row.most : v < 0.5e9 ? 0 : Math.round(v / 1e9) * 1e9)
            }
            Rectangle {
                width: 76; height: 26
                radius: Theme.c.fieldRadius
                color: Theme.c.fieldBg
                border.width: 1; border.color: Theme.c.fieldBorder
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    text: row.value >= 1e9 ? Setup.gb(row.value) : qsTr("None")
                    color: Theme.c.fieldText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
            }
        }
        Item {
            width: row.sliderW + 10 + 76; height: Math.max(14, choiceText.implicitHeight)
            Text {
                id: choiceText
                width: parent.width
                wrapMode: Text.Wrap
                text: row.most < 1e9 ? qsTr("No room for one: Your files needs it.")
                      : row.atChoice ? qsTr("Zirah’s choice: as big as the memory, at most a quarter of the disk")
                      : qsTr("Zirah’s choice: %1").arg(row.choice >= 1e9 ? Setup.gb(row.choice) : qsTr("None"))
                color: !row.atChoice && row.most >= 1e9 ? row.k.acc : row.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                font.underline: !row.atChoice && row.most >= 1e9 && choiceMouse.containsMouse
            }
            MouseArea {
                id: choiceMouse
                anchors.fill: parent
                enabled: !row.atChoice && row.most >= 1e9
                hoverEnabled: true
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: row.reset()
            }
        }
    }
}
