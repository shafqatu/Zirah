import QtQuick
import Zirah.Ui
import Zirah.Calendar

// The month, as on the board: six weeks, the week number on each Monday,
// each day's first three events (all-day ones first), then "N more", which
// opens that day. Days outside the month are faded.
Item {
    id: mv
    property double anchorSecs: 0          // a day of the month shown
    property var occ: []
    property double now: 0
    property string selectedKey: ""
    signal openEvent(var o, rect r)
    signal pickDay(double secs)
    signal newOn(double secs)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var first: { const d = new Date(anchorSecs * 1000); return new Date(d.getFullYear(), d.getMonth(), 1) }
    readonly property var cells: {
        const back = (first.getDay() + 6) % 7
        const out = []
        for (let i = 0; i < 42; i++) {
            const d = new Date(first.getFullYear(), first.getMonth(), 1 - back + i)
            const e = new Date(first.getFullYear(), first.getMonth(), 2 - back + i)
            out.push({ secs: d.getTime() / 1000, end: e.getTime() / 1000, day: d.getDate(), inMonth: d.getMonth() === first.getMonth(), dow: i % 7 })
        }
        return out
    }
    readonly property double rangeFrom: cells[0].secs
    readonly property double rangeTo: cells[41].end
    function eventsOn(cell) {
        const list = occ.filter(o => o.end > cell.secs && o.start < cell.end)
        list.sort((a, b) => (b.allDay - a.allDay) || a.start - b.start)
        return list
    }
    readonly property real rowH: (height - 30) / 6
    readonly property int fits: Math.max(1, Math.floor((rowH - 30) / 19))

    Row {
        id: dows
        width: parent.width; height: 30
        Repeater {
            model: [qsTr("Mon"), qsTr("Tue"), qsTr("Wed"), qsTr("Thu"), qsTr("Fri"), qsTr("Sat"), qsTr("Sun")]
            delegate: Text {
                required property var modelData
                width: mv.width / 7; height: 30
                leftPadding: 8; verticalAlignment: Text.AlignVCenter
                text: modelData
                color: mv.c.muted; font.family: mv.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
    }
    Rectangle { y: 29; width: parent.width; height: 1; color: Look.line }
    Grid {
        y: 30
        columns: 7
        Repeater {
            model: mv.cells
            delegate: Rectangle {
                id: cell
                required property var modelData
                required property int index
                readonly property bool today: mv.now >= modelData.secs && mv.now < modelData.end
                readonly property var list: mv.eventsOn(modelData)
                readonly property int shown: list.length > mv.fits ? mv.fits - 1 : list.length
                width: mv.width / 7; height: mv.rowH
                color: today ? Look.todayBg : (modelData.dow >= 5 ? Look.weekendBg : "transparent")
                Rectangle { anchors.right: parent.right; width: cell.modelData.dow < 6 ? 1 : 0; height: parent.height; color: Look.line }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                MouseArea {
                    anchors.fill: parent
                    onDoubleClicked: mv.newOn(cell.modelData.secs)
                }
                Column {
                    x: 5; y: 5
                    width: parent.width - 10
                    spacing: 2
                    opacity: cell.modelData.inMonth ? 1 : 0.5
                    Row {
                        spacing: 5
                        height: 22
                        Rectangle {
                            width: Math.max(22, dayNum.implicitWidth + 8); height: 22; radius: Look.square ? 0 : 11
                            color: cell.today ? (Look.mono ? "#000000" : mv.t.accent) : (numArea.containsMouse ? mv.c.hover : "transparent")
                            Text {
                                id: dayNum
                                anchors.centerIn: parent
                                text: cell.modelData.day === 1 ? Cal.format(cell.modelData.secs, "d MMM") : Say.number(cell.modelData.day)
                                color: cell.today ? (Look.mono ? "#FFFFFF" : mv.t.onAccent) : mv.c.text
                                font.family: mv.t.font; font.pixelSize: Theme.fs(12); font.weight: cell.today ? Font.Bold : Font.Normal
                            }
                            MouseArea { id: numArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: mv.pickDay(cell.modelData.secs) }
                        }
                        Text {
                            visible: cell.modelData.dow === 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("W%1").arg(Cal.isoWeek(cell.modelData.secs + 43200))
                            color: Look.mono ? "#000000" : Look.accent; opacity: 0.8
                            font.family: mv.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold
                        }
                    }
                    Repeater {
                        model: cell.list.slice(0, cell.shown)
                        delegate: Rectangle {
                            id: chip
                            required property var modelData
                            readonly property var o: modelData
                            readonly property var col: Look.ev(o.color, o.key === mv.selectedKey)
                            readonly property bool solid: o.allDay
                            width: cell.width - 10; height: 17
                            radius: Look.boxR
                            color: solid ? col.bg : (chipArea.containsMouse ? Look.hue(o.color).wash : "transparent")
                            border.width: solid ? 1 : 0
                            border.color: col.border
                            opacity: o.end <= mv.now ? 0.7 : 1
                            Row {
                                x: 4; anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                width: parent.width - 8
                                Rectangle {
                                    visible: !chip.solid
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 6; height: 6; radius: Look.square ? 0 : 3
                                    color: Look.dot(chip.o.color)
                                }
                                Text {
                                    width: parent.width - 10
                                    elide: Text.ElideRight
                                    textFormat: Text.StyledText
                                    text: (chip.solid ? "" : "<b>" + Cal.format(chip.o.start, "HH:mm") + "</b> ") + chip.o.summary.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                                    color: chip.solid ? chip.col.ink : mv.c.text
                                    font.family: mv.t.font; font.pixelSize: Theme.fs(10.5)
                                }
                            }
                            MouseArea {
                                id: chipArea
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { const p = chip.mapToItem(null, 0, 0); mv.openEvent(chip.o, Qt.rect(p.x, p.y, chip.width, chip.height)) }
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: o.summary
                        }
                    }
                    Text {
                        visible: cell.list.length > cell.shown
                        leftPadding: 4
                        text: qsTr("%1 more").arg(cell.list.length - cell.shown)
                        color: mv.c.muted; font.family: mv.t.font; font.pixelSize: Theme.fs(10)
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: mv.pickDay(cell.modelData.secs) }
                    }
                }
            }
        }
    }
}
