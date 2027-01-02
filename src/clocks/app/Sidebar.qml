import QtQuick
import Zirah.Ui
import Zirah.Clocks

// The sidebar, as on the board: the app, its four pages with a count each,
// and at the bottom "Will this computer wake for an alarm?" in three plain
// lines (asleep, lid closed, shut down), with "Test waking now…".
Item {
    id: side
    property string current: "alarms"
    signal picked(string page)
    readonly property var t: Theme.t
    readonly property var st: Clocks.state
    readonly property var wake: st.wake || {}
    readonly property var test: ClocksApp.lastTest

    readonly property int alarmsOn: (st.alarms || []).filter(a => a.on).length
    readonly property int timersRunning: (st.timers || []).filter(x => x.state === "running" || x.state === "paused" || x.state === "ringing").length
    readonly property string watchText: {
        const s = st.stopwatch || {}
        if (!s.state || s.state === "idle") return ""
        const ms = (s.base || 0) + (s.state === "running" ? Look.now - (s.runFrom || Look.now) : 0)
        return Look.watchOf(ms).replace(/\.\d$/, "")
    }
    readonly property var items: [
        { page: "alarms", label: qsTr("Alarms"), icon: "alarm", count: alarmsOn > 0 ? qsTr("%1 on").arg(alarmsOn) : "" },
        { page: "timers", label: qsTr("Timers"), icon: "timer", count: timersRunning > 0 ? String(timersRunning) : "" },
        { page: "stopwatch", label: qsTr("Stopwatch"), icon: "stopwatch", count: watchText },
        { page: "world", label: qsTr("World clocks"), icon: "world", count: (st.world || []).length > 0 ? String((st.world || []).length + 1) : "" }
    ]

    Column {
        id: topCol
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 10
        spacing: 2

        Row {
            spacing: 10
            leftPadding: 4; topPadding: 6; bottomPadding: 12
            FxIcon { id: appIcon; iconId: "clocks"; size: 40; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Zirah Clocks"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text { text: qsTr("Alarms, timers, the world"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }

        Repeater {
            model: side.items
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool on: modelData.page === side.current
                width: topCol.width; height: 32
                radius: Look.rowR
                color: on ? (Look.glass ? Qt.rgba(1, 1, 1, 0.16) : side.t.selBg) : (hover.containsMouse ? side.t.sideHover : "transparent")
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.label
                PathIcon {
                    x: 9; anchors.verticalCenter: parent.verticalCenter
                    path: Look.icons[row.modelData.icon]
                    size: 16; lineWidth: 2
                    color: row.on ? side.t.selText : side.t.sideText
                }
                Text {
                    anchors.left: parent.left; anchors.leftMargin: 34
                    anchors.right: count.left; anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.label
                    elide: Text.ElideRight
                    color: row.on ? side.t.selText : side.t.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.on ? Font.DemiBold : Font.Normal
                }
                Text {
                    id: count
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.count
                    color: row.on ? side.t.selText : side.t.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: row.on ? Font.Bold : Font.Normal
                    font.features: { "tnum": 1 }
                }
                MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.picked(row.modelData.page) }
            }
        }
    }

    // "Will this computer wake for an alarm?": the way to its own page (Go › This Computer and
    // Alarms), so that page is shown here, not as Alarms. (In a window too short for it
    // under the pages, a small screen at 150 %, it waits for more room: Go has its page.)
    Rectangle {
        id: can
        readonly property bool here: side.current === "wake"
        visible: y >= topCol.y + topCol.height + 8
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        height: canCol.implicitHeight + 22
        radius: Look.cardR
        color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.classic ? Look.card : Qt.rgba(1, 1, 1, 0.55)))
        border.width: here ? 2 : 1; border.color: here ? Look.accent : Look.cardBorder
        Accessible.role: Accessible.PageTab
        Accessible.name: qsTr("This Computer and Alarms")
        Accessible.checked: here
        readonly property bool testFailed: side.test && side.test.didSleep !== undefined && !side.test.onTime
        readonly property bool noWake: side.wake.canWake === false
        readonly property var rows: [
            { kind: can.noWake || can.testFailed ? "warn" : "ok", title: qsTr("Asleep"),
              text: can.noWake ? qsTr("This computer has no clock that can wake it. Keep it awake.")
                  : can.testFailed ? qsTr("Didn’t wake by itself in the test. Clocks says so at bedtime.")
                  : qsTr("Wakes it a minute early, then rings.") },
            { kind: "ok", title: qsTr("Lid closed"), text: qsTr("Wakes and rings, a little quieter."), laptop: true },
            { kind: "warn", title: qsTr("Shut down"), text: qsTr("Can’t ring. Zirah offers Sleep instead.") }
        ].filter(r => !r.laptop || ClocksApp.hasBattery)
        Column {
            id: canCol
            x: 12; y: 11
            width: parent.width - 24
            spacing: 7
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Will this computer wake for an alarm?")
                color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Repeater {
                model: can.rows
                delegate: Row {
                    required property var modelData
                    width: canCol.width
                    spacing: 8
                    Rectangle {
                        width: 18; height: 18; radius: Look.square ? 0 : 9
                        color: Look.tone(modelData.kind).soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; path: Look.icons[modelData.kind === "ok" ? "check" : "warn"]; size: 11; lineWidth: 2.6; color: Look.tone(modelData.kind).ink }
                    }
                    Column {
                        width: parent.width - 26
                        Text { text: modelData.title; color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            Text {
                text: qsTr("Test waking now…")
                color: Look.accent; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: side.picked("wake"); Accessible.role: Accessible.Link; Accessible.name: parent.text }
            }
        }
    }
}
