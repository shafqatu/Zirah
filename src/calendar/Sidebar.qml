import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Calendar

// The sidebar, as on the board: the app and how its accounts are doing, New
// event, the little month, every calendar grouped by account (its colour
// box shows or hides it), and where the accounts are kept.
Item {
    id: side
    property var calendars: []
    property var accounts: []
    property double anchorSecs: 0
    property double todaySecs: 0
    property double bandFrom: 0
    property double bandTo: 0
    property int stamp: 0
    signal newEvent()
    signal pickedDay(double secs)
    signal pickedWeek(double secs)
    signal calendarMenu(var cal, real x, real y)
    readonly property var t: Theme.t

    // "In sync · 2 minutes ago", "Syncing…", "1 account needs you"
    readonly property string syncWords: {
        let syncing = false, needs = 0, last = 0, remote = 0
        for (const a of accounts) {
            if (a.kind === "local") continue
            if (!(a.calendar && a.calendar.on)) continue
            remote++
            if (a.status === "syncing") syncing = true
            if (a.status === "needs" || a.status === "error") needs++
            if (a.synced > last) last = a.synced
        }
        if (syncing) return qsTr("Syncing…")
        if (needs) return needs === 1 ? qsTr("1 account needs you") : qsTr("%1 accounts need you").arg(needs)
        if (!remote) return qsTr("On this computer")
        if (!last) return qsTr("Not synced yet")
        const mins = Math.max(0, Math.round(((Cal.demoNow || Date.now() / 1000) - last) / 60))
        return mins < 1 ? qsTr("In sync · just now") : mins === 1 ? qsTr("In sync · a minute ago")
             : mins < 60 ? qsTr("In sync · %1 minutes ago").arg(mins) : qsTr("In sync · %1").arg(Cal.format(last, "HH:mm"))
    }
    readonly property bool needsYou: syncWords.indexOf(qsTr("need")) >= 0

    // Calendars by account, accounts first, this computer last
    readonly property var groups: {
        const order = [], byGroup = {}
        for (const c of calendars) {
            if (!byGroup[c.group]) { byGroup[c.group] = { key: c.group, label: c.groupWords, cals: [] }; order.push(c.group) }
            byGroup[c.group].cals.push(c)
        }
        order.sort((a, b) => (a === "local") - (b === "local"))
        return order.map(k => {
            const g = byGroup[k]
            const acc = accounts.find(a => a.id === k)
            g.state = acc ? acc.status : ""
            return g
        })
    }

    Flickable {
        id: flick
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.bottom: foot.top; anchors.bottomMargin: 6
        contentHeight: col.implicitHeight + 10
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 12; y: 12
            width: flick.width - 24
            spacing: 10

            Row {
                spacing: 10
                leftPadding: 2
                Item {
                    width: 36; height: 36
                    FxIcon { id: appIcon; iconId: "calendar"; size: 36 }
                    // Before the picture is installed: a page of the month
                    Rectangle {
                        visible: !appIcon.available
                        anchors.fill: parent; radius: Look.square ? 0 : 9
                        color: Look.mono ? "#FFFFFF" : "#FFFFFF"
                        border.width: 1; border.color: Look.mono ? "#000000" : Look.rgba("#0F172A", 0.15)
                        Rectangle { width: parent.width; height: 11; radius: parent.radius; color: Look.mono ? "#000000" : "#E11D48" }
                        Rectangle { y: 6; width: parent.width; height: 5; color: Look.mono ? "#000000" : "#E11D48" }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 12
                            text: Say.number(new Date(side.todaySecs * 1000).getDate())
                            color: Look.mono ? "#000000" : "#0F172A"; font.family: side.t.font; font.pixelSize: 16; font.weight: Font.Bold
                        }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: qsTr("Calendar"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        text: side.syncWords
                        color: side.needsYou ? Look.tone("warn").ink : side.t.sideMuted
                        font.family: side.t.font; font.pixelSize: Theme.fs(11)
                        MouseArea { anchors.fill: parent; enabled: side.needsYou; cursorShape: Qt.PointingHandCursor; onClicked: Cal.openAccounts() }
                    }
                }
            }
            IconBtn {
                width: parent.width; height: 32
                primary: true
                icon: "plus"
                text: qsTr("New event")
                command: "newEvent"
                keyTip: true          // (Ctrl+N: the window's tipOf)
                fontSize: 12.5
                onClicked: side.newEvent()
            }
            MiniMonth {
                width: parent.width
                anchorSecs: side.anchorSecs
                todaySecs: side.todaySecs
                bandFrom: side.bandFrom; bandTo: side.bandTo
                stamp: side.stamp
                onPickedDay: (s) => side.pickedDay(s)
                onPickedWeek: (s) => side.pickedWeek(s)
            }
            Column {
                width: parent.width
                spacing: 1
                Repeater {
                    model: side.groups
                    delegate: Column {
                        id: grp
                        required property var modelData
                        width: col.width
                        spacing: 1
                        Item {
                            width: parent.width; height: 24
                            Text {
                                x: 4; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                                width: parent.width - 26
                                elide: Text.ElideRight
                                text: grp.modelData.label
                                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                            }
                            PathIcon {
                                id: stateIcon
                                // The account's state, in words
                                readonly property string words: grp.modelData.state === "ok" ? qsTr("Up to date")
                                                              : grp.modelData.state === "syncing" ? qsTr("Syncing…") : qsTr("Needs you")
                                visible: grp.modelData.state === "ok" || grp.modelData.state === "needs" || grp.modelData.state === "error" || grp.modelData.state === "syncing"
                                anchors.right: parent.right; anchors.rightMargin: 4; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                                size: 12; lineWidth: 2.4
                                path: grp.modelData.state === "ok" ? Look.icons.check : grp.modelData.state === "syncing" ? Look.icons.refresh : Look.icons.warn
                                color: grp.modelData.state === "ok" ? Look.tone("ok").ink : grp.modelData.state === "syncing" ? side.t.sideMuted : Look.tone("warn").ink
                                HoverHandler { id: stateHover; margin: 4 }
                                HoverTip { target: stateIcon; hovered: stateHover.hovered; text: stateIcon.words }
                                Accessible.role: Accessible.StaticText
                                Accessible.name: words
                            }
                        }
                        Repeater {
                            model: grp.modelData.cals
                            delegate: Rectangle {
                                id: calRow
                                required property var modelData
                                width: col.width; height: 25
                                radius: Look.rowR
                                color: rowArea.containsMouse ? side.t.sideHover : "transparent"
                                Rectangle {
                                    id: box
                                    x: 5; anchors.verticalCenter: parent.verticalCenter
                                    width: 14; height: 14; radius: Look.square ? 0 : 4
                                    color: calRow.modelData.enabled ? Look.dot(calRow.modelData.color) : "transparent"
                                    border.width: calRow.modelData.enabled && !Look.mono ? 0 : 1.5
                                    border.color: Look.mono ? "#000000" : Look.dot(calRow.modelData.color)
                                    PathIcon { visible: calRow.modelData.enabled; anchors.centerIn: parent; size: 10; lineWidth: 3.4; path: Look.icons.check; color: "#FFFFFF" }
                                }
                                Text {
                                    anchors.left: box.right; anchors.leftMargin: 8
                                    anchors.right: note.left; anchors.rightMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    text: calRow.modelData.name
                                    color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12.5)
                                }
                                Text {
                                    id: note
                                    anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(implicitWidth, parent.width * 0.48)
                                    elide: Text.ElideRight
                                    text: calRow.modelData.source === "birthdays" ? qsTr("from Contacts")
                                        : calRow.modelData.source === "holidays" ? (calRow.modelData.description || "")
                                        : calRow.modelData.source === "webcal" ? qsTr("read-only") : ""
                                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
                                }
                                MouseArea {
                                    id: rowArea
                                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: (m) => {
                                        if (m.button === Qt.RightButton) { const p = mapToItem(null, m.x, m.y); side.calendarMenu(calRow.modelData, p.x, p.y); return }
                                        Pim.ask("setCalendar", { calendar: calRow.modelData.id, enabled: !calRow.modelData.enabled })
                                    }
                                }
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: calRow.modelData.name
                                Accessible.checked: calRow.modelData.enabled
                            }
                        }
                    }
                }
            }
        }
    }
    Text {
        id: foot
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.leftMargin: 16; anchors.rightMargin: 14; anchors.bottomMargin: 12
        wrapMode: Text.Wrap
        text: qsTr("Accounts are shared with Mail and Contacts: <a href=\"accounts\">Control Panel › Accounts</a>.")
        textFormat: Text.StyledText
        linkColor: Look.mono ? "#000000" : side.t.sideText
        color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
        onLinkActivated: Cal.openAccounts()
        HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
}
