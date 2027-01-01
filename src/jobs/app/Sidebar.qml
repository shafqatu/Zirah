import QtQuick
import Zirah.Ui
import Zirah.Jobs

// The sidebar, as on the board: the app, New job, what to see (the next 24
// hours, the week), the jobs (yours, the system's), what needs a look (didn't
// finish, paused), and "Run while logged out" at the bottom.
Item {
    id: side
    property string current: "next"
    signal picked(string page)
    signal newJob()
    readonly property var t: Theme.t
    readonly property var counts: Jobs.counts

    readonly property var items: [
        { head: qsTr("See") },
        { page: "next", label: qsTr("Next 24 hours"), icon: "clock" },
        { page: "week", label: qsTr("Week"), icon: "calendar" },
        { head: qsTr("Jobs") },
        { page: "yours", label: qsTr("Your jobs"), icon: "user", count: counts.yours ?? 0 },
        { page: "system", label: qsTr("System jobs"), icon: "lock", count: counts.system ?? 0 },
        { head: qsTr("Needs a look") },
        { page: "failed", label: qsTr("Didn’t finish"), icon: "warn", count: counts.failed ?? 0, bad: (counts.failed ?? 0) > 0 },
        { page: "paused", label: qsTr("Paused"), icon: "pause", count: counts.paused ?? 0 }
    ]

    Column {
        id: topCol
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 10
        spacing: 1

        Row {
            spacing: 10
            leftPadding: 4; topPadding: 6; bottomPadding: 12
            FxIcon { iconId: "jobs"; size: 40; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Zirah Jobs"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text {
                    text: (side.counts.failed ?? 0) > 0 ? Look.plural(side.counts.all ?? 0, qsTr("1 job"), qsTr("%1 jobs")) + " · " + qsTr("%1 didn’t finish").arg(side.counts.failed)
                                                       : Look.plural(side.counts.all ?? 0, qsTr("1 job"), qsTr("%1 jobs"))
                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        IconBtn {
            width: parent.width - 4; x: 2
            height: 32
            primary: true
            icon: "plus"
            text: qsTr("New job")
            command: side.current === "system" ? "newSystemJob" : "newJob"
            keyTip: command === "newJob"      // (Ctrl+N: the window's tipOf)
            fontSize: 13
            onClicked: side.newJob()
        }
        Item { width: 1; height: 4 }

        Repeater {
            model: side.items
            delegate: Item {
                id: slot
                required property var modelData
                readonly property bool head: modelData.head !== undefined
                readonly property bool on: !head && modelData.page === side.current
                width: topCol.width
                height: head ? 28 : 30
                Text {
                    visible: slot.head
                    x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    text: slot.modelData.head || ""
                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
                Rectangle {
                    visible: !slot.head
                    anchors.fill: parent
                    radius: Look.rowR
                    color: slot.on ? (Look.glass ? Qt.rgba(1, 1, 1, 0.16) : side.t.selBg) : (hover.containsMouse ? side.t.sideHover : "transparent")
                    PathIcon {
                        x: 9; anchors.verticalCenter: parent.verticalCenter
                        path: Look.icons[slot.modelData.icon || "clock"]
                        size: 16; lineWidth: 2
                        color: slot.on ? side.t.selText : side.t.sideText
                    }
                    Text {
                        anchors.left: parent.left; anchors.leftMargin: 34
                        anchors.right: pill.left; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: slot.modelData.label || ""
                        elide: Text.ElideRight
                        color: slot.on ? side.t.selText : side.t.sideText
                        font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: slot.on ? Font.DemiBold : Font.Normal
                    }
                    Rectangle {
                        id: pill
                        readonly property string count: slot.modelData.count !== undefined ? String(slot.modelData.count) : ""
                        visible: count !== "" && (count !== "0" || !slot.modelData.bad)
                        anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(20, countText.implicitWidth + 12); height: 18
                        radius: Look.square ? 0 : 9
                        color: slot.modelData.bad ? Look.tone("bad").fill : (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)))
                        border.width: Look.mono && !slot.modelData.bad ? 1 : 0
                        border.color: "#000000"
                        Text {
                            id: countText
                            anchors.centerIn: parent
                            text: pill.count
                            color: slot.modelData.bad ? (Look.mono ? "#FFFFFF" : "#FFFFFF") : (slot.on ? side.t.selText : side.t.sideText)
                            font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                        }
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: side.picked(slot.modelData.page)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: slot.modelData.label || ""
                }
            }
        }
    }

    // Run while logged out: systemd's linger for this account (in a window too short for
    // it under the pages, a small screen at 150 %, it waits for more room: it's in Tools too)
    Rectangle {
        id: card
        visible: y >= topCol.y + topCol.height + 8
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        height: cardCol.implicitHeight + 20
        radius: Look.ir
        color: Look.dark ? Qt.rgba(1, 1, 1, 0.06) : (Look.mono ? "#FFFFFF" : (Look.classic ? Look.card : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)))
        border.width: Look.mono || Look.classic ? 1 : 0
        border.color: Look.cardBorder
        Column {
            id: cardCol
            x: 11; y: 10
            width: parent.width - 22
            spacing: 3
            Item {
                width: parent.width; height: Math.max(lingerTitle.implicitHeight, lingerSwitch.height)
                Text {
                    id: lingerTitle
                    anchors.left: parent.left; anchors.right: lingerSwitch.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Run while logged out")
                    wrapMode: Text.Wrap
                    color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Toggle {
                    id: lingerSwitch
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    checked: Jobs.linger
                    name: qsTr("Run while logged out")
                    readonly property string command: "runLoggedOut"
                    onToggled: (on) => { if (on !== Jobs.linger) win.run(command) }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: Jobs.linger ? qsTr("Your jobs run from start-up, logged in or not") : qsTr("Your jobs run only while you’re logged in")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
            }
        }
    }
}
