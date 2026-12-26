import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Calendar

// The sidebar's little month: ISO week numbers in front, today in the
// accent, the days shown on the right as a band, a dot under busy days.
// Clicking a day shows it; clicking a week number shows that week.
Item {
    id: mm
    property double anchorSecs: 0          // a day in the month shown
    property double todaySecs: 0
    property double bandFrom: 0            // the days the page shows
    property double bandTo: 0
    property int stamp: 0                  // bumped when events change
    signal pickedDay(double secs)
    signal pickedWeek(double secs)
    readonly property var t: Theme.t
    property double shownMonth: 0          // the first of the month shown (secs)
    implicitHeight: col.implicitHeight
    onAnchorSecsChanged: {
        const d = new Date(anchorSecs * 1000)
        shownMonth = new Date(d.getFullYear(), d.getMonth(), 1).getTime() / 1000
    }
    property var busy: ({})
    readonly property var cells: {
        const first = new Date(shownMonth * 1000)
        const back = (first.getDay() + 6) % 7
        const start = new Date(first.getFullYear(), first.getMonth(), 1 - back)
        const out = []
        for (let i = 0; i < 42; i++) {
            const d = new Date(start.getFullYear(), start.getMonth(), start.getDate() + i)
            out.push({ secs: d.getTime() / 1000, day: d.getDate(), inMonth: d.getMonth() === first.getMonth(), dow: i % 7,
                       key: d.getFullYear() + "-" + (d.getMonth() + 1) + "-" + d.getDate() })
        }
        return out
    }
    function reload() {
        if (!cells.length) return
        const from = cells[0].secs, to = cells[41].secs + 86400
        Pim.ask("occurrences", { from: from, to: to }, function (r) {
            const b = {}
            for (const o of (r.occurrences || [])) {
                if (o.kind === "holiday") continue
                const d = new Date(o.start * 1000)
                b[d.getFullYear() + "-" + (d.getMonth() + 1) + "-" + d.getDate()] = true
            }
            mm.busy = b
        })
    }
    onCellsChanged: reload()
    onStampChanged: reload()

    Column {
        id: col
        width: parent.width
        spacing: 3
        Item {
            width: parent.width; height: 20
            Text {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                text: Cal.format(mm.shownMonth, "MMMM yyyy")
                color: mm.t.sideText; font.family: mm.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: [-1, 1]
                    delegate: Rectangle {
                        id: navButton
                        required property var modelData
                        width: 22; height: 20; radius: Look.boxR
                        color: navArea.containsMouse ? mm.t.sideHover : "transparent"
                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: modelData < 0 ? Look.icons.left : Look.icons.right; color: mm.t.sideMuted }
                        MouseArea {
                            id: navArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { const d = new Date(mm.shownMonth * 1000); mm.shownMonth = new Date(d.getFullYear(), d.getMonth() + modelData, 1).getTime() / 1000 }
                        }
                        HoverTip { target: navButton; hovered: navArea.containsMouse; text: navButton.modelData < 0 ? qsTr("Last month") : qsTr("Next month") }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData < 0 ? qsTr("Last month") : qsTr("Next month")
                    }
                }
            }
        }
        Grid {
            id: grid
            columns: 8
            readonly property real cw: (col.width - 22) / 7
            Repeater {
                model: ["", qsTr("M", "Monday"), qsTr("T", "Tuesday"), qsTr("W", "Wednesday"), qsTr("T", "Thursday"), qsTr("F", "Friday"), qsTr("S", "Saturday"), qsTr("S", "Sunday")]
                delegate: Text {
                    required property var modelData
                    required property int index
                    width: index === 0 ? 22 : grid.cw; height: 18
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    text: modelData
                    // (Urdu and Pashto have no one-letter days: their names shrink to fit)
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
                    color: mm.t.sideMuted; font.family: mm.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
                }
            }
            Repeater {
                model: {
                    const out = []
                    for (let i = 0; i < 42; i++) {
                        if (i % 7 === 0) out.push({ week: true, secs: mm.cells[i].secs, n: Cal.isoWeek(mm.cells[i].secs + 43200) })
                        out.push(mm.cells[i])
                    }
                    return out
                }
                delegate: Item {
                    id: cell
                    required property var modelData
                    readonly property bool isWeek: modelData.week === true
                    readonly property bool today: !isWeek && Math.abs(modelData.secs - mm.todaySecs) < 3600
                    readonly property bool inBand: !isWeek && modelData.secs >= mm.bandFrom - 60 && modelData.secs < mm.bandTo - 60
                    readonly property bool weekInBand: isWeek && modelData.secs >= mm.bandFrom - 60 && modelData.secs < mm.bandTo - 60
                    width: isWeek ? 22 : grid.cw; height: 22
                    Rectangle {
                        visible: cell.inBand && !Look.mono
                        anchors.fill: parent; anchors.topMargin: 1; anchors.bottomMargin: 1
                        color: Look.glass || Look.dark ? Qt.rgba(1, 1, 1, 0.12) : Look.rgba(Theme.c.accent, Look.classic ? 0.16 : 0.10)
                        radius: 0
                    }
                    Rectangle {
                        visible: cell.inBand && Look.mono
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        height: 1; color: "#000000"
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 20; height: 20; radius: Look.square ? 0 : 10
                        color: cell.today ? (Look.mono ? "#000000" : mm.t.accent) : (dayArea.containsMouse ? mm.t.sideHover : "transparent")
                        Text {
                            anchors.centerIn: parent
                            text: Say.number(cell.isWeek ? cell.modelData.n : cell.modelData.day)
                            color: cell.today ? (Look.mono ? "#FFFFFF" : mm.t.onAccent)
                                 : cell.isWeek ? (cell.weekInBand ? (Look.mono ? "#000000" : Look.accent) : mm.t.sideMuted) : mm.t.sideText
                            opacity: cell.isWeek ? (cell.weekInBand ? 1 : 0.7) : (cell.modelData.inMonth ? 1 : 0.4)
                            font.family: mm.t.font
                            font.pixelSize: Theme.fs(cell.isWeek ? 9.5 : 11)
                            font.weight: cell.today || cell.weekInBand ? Font.Bold : Font.Normal
                        }
                    }
                    Rectangle {
                        visible: !cell.isWeek && !cell.today && mm.busy[cell.modelData.key] === true
                        width: 4; height: 4; radius: Look.square ? 0 : 2
                        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 0
                        color: Look.mono ? "#000000" : Look.accent
                        opacity: cell.modelData.inMonth ? 0.8 : 0.4
                    }
                    MouseArea {
                        id: dayArea
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: cell.isWeek ? mm.pickedWeek(cell.modelData.secs) : mm.pickedDay(cell.modelData.secs)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: cell.isWeek ? qsTr("Week %1").arg(cell.modelData.n) : Cal.format(cell.modelData.secs, "dddd d MMMM")
                }
            }
        }
    }
}
