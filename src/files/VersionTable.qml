import QtQuick
import Zirah.Ui

// A sheet's cells on paper. The ones that are different are filled in on the
// old table, and filled in and underlined on the new one.
Rectangle {
    id: paper
    property var model
    property bool old: false
    property var widths: []             // each column's longest text, in characters
    property int firstChange: -1
    property string name: ""
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property color ink: "#1B1F27"
    color: t.dark && !mono ? "#EFEDE6" : "#FFFFFF"
    radius: t.appRadius === 0 ? 0 : 4
    border.width: 1
    border.color: mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    clip: true
    Accessible.role: Accessible.Table
    Accessible.name: name

    FontMetrics { id: metrics; font.family: paper.t.font; font.pixelSize: Theme.fs(13) }
    // Few columns share the paper's width; many scroll sideways
    readonly property var columns: {
        const own = widths.map(w => Math.min(260, Math.max(46, w * metrics.averageCharacterWidth * 1.12 + 20)))
        const sum = own.reduce((a, b) => a + b, 0), room = width - 34
        return sum > 0 && sum < room ? own.map(w => Math.floor(w * Math.min(room / sum, 2.2))) : own.map(Math.round)
    }
    readonly property real total: columns.reduce((a, b) => a + b, 0)
    readonly property real rowHeight: Math.round(Theme.fs(13) * 1.35 + 13)
    function number(text) { return /^[-+(]?[^\w\s]{0,2}[\d.,  ]+%?\)?([^\w\s]|\s?[A-Z]{3})?$/.test(text) }
    function toChange() {
        if ((firstChange + 2) * rowHeight > height) list.positionViewAtIndex(Math.max(0, firstChange - 2), ListView.Beginning)
        else list.positionViewAtBeginning()
    }
    Connections { target: paper.model; function onModelReset() { Qt.callLater(paper.toChange) } }

    ListView {
        id: list
        x: 16; y: 14
        width: parent.width - 18; height: parent.height - 16
        bottomMargin: 18; rightMargin: 6
        contentWidth: paper.total + 1
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        model: paper.model
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        delegate: Row {
            id: line
            required property var cells
            required property int index
            height: paper.rowHeight
            spacing: -1
            Repeater {
                model: paper.columns.length
                delegate: Rectangle {
                    required property int index
                    readonly property var cell: (line.cells || [])[index] || { t: "", x: false }
                    readonly property bool bold: line.index === 0
                    width: paper.columns[index] + 1; height: paper.rowHeight + 1
                    border.width: 1; border.color: paper.mono ? "#000000" : "#CFD3DA"
                    color: cell.x ? (paper.old ? (paper.mono ? "#000000" : "#FFDF7E") : (paper.mono ? "transparent" : "#D5EBDA")) : bold && !paper.mono ? "#EEF0F4" : "transparent"
                    Text {
                        anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: parent.index > 0 && (paper.number(parent.cell.t) || line.index === 0) ? Text.AlignRight : Text.AlignLeft
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: parent.cell.t.replace(/\n/g, " ")
                        color: parent.cell.x && paper.old && paper.mono ? "#FFFFFF" : paper.ink
                        font.family: paper.t.font; font.pixelSize: Theme.fs(13); font.weight: parent.bold ? Font.DemiBold : Font.Normal
                        font.underline: parent.cell.x && !paper.old
                    }
                }
            }
        }
    }
    Text {
        visible: list.count === 0
        anchors.centerIn: parent
        text: qsTr("Nothing in it")
        color: "#5B6472"; font.family: paper.t.font; font.pixelSize: Theme.fs(14)
    }
    ScrollBar { flickable: list; anchors.right: parent.right; y: 2; height: parent.height - 4 }
    ScrollBar { flickable: list; horizontal: true; anchors.bottom: parent.bottom; x: 2; width: parent.width - 4 }
}
