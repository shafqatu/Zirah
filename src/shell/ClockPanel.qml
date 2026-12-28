import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Calendar and notifications (the desktop mockup's clock panel): the month
// (with dots on days that have events), today's events from Calendar, then
// what apps have told you, newest first, each with its buttons. Opening
// the panel counts as having seen them (the bell's number goes). "Apps"
// shows every app that notified you, how often in the last 7 days, and
// Banners, List or Off for each (ClockApps.qml); "⋯" on a card is the same
// for one app (NotifyMenu.qml). The canvas board "NotifyAccess", 21 Dec 2026.
Item {
    id: panel
    readonly property var t: Theme.t
    width: 340
    // As tall as it needs, up to the screen under the bar; past that it scrolls (a crash's
    // card waiting here with its report part is tall, two of them reach the dock)
    height: Math.min(col.implicitHeight + 28, Math.max(320, (Screen.height || 900) - Shell.barHeight - 16))
    property date shown: new Date()
    // Seen once the panel is open (Popup shows it while Shell.openPanel is "clock")
    readonly property bool open: Shell.openPanel === "clock"
    onOpenChanged: {
        if (open) { Notifications.markRead(); Warnings.markSeen(); scroller.contentY = 0 }
        else { Notifications.showApps = false; menuNote = null }
    }
    // The card whose "⋯" menu is open, and where to hang it
    property var menuNote: null
    property real menuY: 0
    objectName: "clockPanel"
    // (pictures of the shell: the first card's menu open; main.cpp)
    function pictureMenu() { if (Notifications.items.length > 0) { menuY = 290; menuNote = Notifications.items[0] } }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: col.implicitHeight + 28
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (ev) => scroller.contentY = Math.max(0, Math.min(scroller.contentHeight - scroller.height, scroller.contentY - (ev.pixelDelta.y || ev.angleDelta.y / 2)))
        }
    }
    Column {
        id: col
        parent: scroller.contentItem     // (scrolls with it)
        x: 14; y: 14
        width: panel.width - 28
        spacing: 10

        Text { text: Shell.longDateText; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        // Zirah Weather: your first place now and the next 12 hours (ClockPanelWeather.qml, weather.h)
        ClockPanelWeather {}

        Row {
            width: parent.width
            Text { width: parent.width - 60; text: Say.date(panel.shown, "MMMM yyyy"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
            Repeater {
                model: ["‹", "›"]
                delegate: Rectangle {
                    id: navButton
                    required property var modelData
                    required property int index
                    width: 26; height: 22; radius: 5
                    color: navMouse.containsMouse ? panel.t.hover : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: index === 0 ? qsTr("The month before") : qsTr("The next month")
                    // An arrow: it turns with the panel for Urdu and Pashto (src/language)
                    Text { property bool upright: false; anchors.centerIn: parent; text: modelData; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(16) }
                    MouseArea { id: navMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { const d = new Date(panel.shown); d.setMonth(d.getMonth() + (index === 0 ? -1 : 1)); panel.shown = d } }
                    HoverTip { target: navButton; hovered: navMouse.containsMouse; text: navButton.Accessible.name }
                }
            }
        }
        // The month, Monday first, with each row's ISO week number in front
        // (the same number the top bar shows as "W49")
        Grid {
            id: calGrid
            columns: 8; columnSpacing: 2; rowSpacing: 2
            readonly property var days: Shell.calendarDays(panel.shown.getFullYear(), panel.shown.getMonth() + 1)
            Repeater {
                model: [qsTr("Wk"), qsTr("M", "Monday"), qsTr("T", "Tuesday"), qsTr("W", "Wednesday"), qsTr("T", "Thursday"),
                         qsTr("F", "Friday"), qsTr("S", "Saturday"), qsTr("S", "Sunday")]
                delegate: Text {
                    required property var modelData
                    required property int index
                    width: index === 0 ? 28 : 37; horizontalAlignment: Text.AlignHCenter; text: modelData
                    color: panel.t.muted; opacity: index === 0 ? 0.7 : 1
                    font.family: panel.t.font; font.pixelSize: Theme.fs(index === 0 ? 10 : 11)
                }
            }
            Repeater {
                model: {
                    const out = []
                    const days = calGrid.days
                    // Each day's date, for the dots of days with events (Calendar; agenda.h)
                    const y = panel.shown.getFullYear(), m = panel.shown.getMonth()
                    const back = (new Date(y, m, 1).getDay() + 6) % 7
                    for (let i = 0; i < days.length; ++i) {
                        if (i % 7 === 0) out.push({ isWeek: true, week: days[i].week, now: days.slice(i, i + 7).some((d) => d.today) })
                        out.push(Object.assign({ iso: Qt.formatDate(new Date(y, m, 1 - back + i), "yyyy-MM-dd") }, days[i]))
                    }
                    return out
                }
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool isWeek: modelData.isWeek === true
                    readonly property bool thisWeek: isWeek && modelData.now === true
                    width: isWeek ? 28 : 37; height: 30; radius: panel.t.popRadius > 0 ? 6 : 0
                    color: !isWeek && modelData.today ? panel.t.accent : "transparent"
                    Accessible.role: Accessible.StaticText
                    Accessible.name: isWeek ? qsTr("Week %1").arg(modelData.week) : String(modelData.day)
                    Text {
                        anchors.centerIn: parent
                        text: Say.digits(String(parent.isWeek ? modelData.week : modelData.day))
                        color: parent.isWeek ? (parent.thisWeek ? panel.t.accent : panel.t.muted)
                             : modelData.today ? panel.t.onAccent : (modelData.inMonth ? panel.t.text : panel.t.muted)
                        opacity: parent.isWeek ? (parent.thisWeek ? 1 : 0.7) : (modelData.inMonth ? 1 : 0.5)
                        font.family: panel.t.font
                        font.pixelSize: Theme.fs(parent.isWeek ? 10.5 : 13)
                        font.weight: !parent.isWeek && modelData.today || parent.thisWeek ? Font.DemiBold : Font.Normal
                        font.underline: parent.thisWeek && panel.t.style === "mono"   // Mono has no colour to mark it with
                    }
                    // Something on that day (Calendar)
                    Rectangle {
                        visible: !parent.isWeek && !modelData.today && Agenda.busy.indexOf(modelData.iso || "") >= 0
                        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 2
                        width: 4; height: 4; radius: panel.t.style === "mono" || panel.t.style === "gray" ? 0 : 2
                        color: panel.t.style === "mono" ? panel.t.text : panel.t.accent
                        opacity: modelData.inMonth ? 0.9 : 0.4
                    }
                }
            }
        }

        // Today, from Calendar (the design's board "Top bar"): each event with
        // its calendar's colour, Join when it has a call; tomorrow's first last
        Column {
            id: todayCol
            visible: Agenda.connected
            width: parent.width
            spacing: 4
            Rectangle { width: parent.width; height: 1; color: panel.t.divider }
            Row {
                width: parent.width
                topPadding: 4
                Text { width: parent.width - openCal.width; text: qsTr("Today"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
                Text {
                    id: openCal
                    text: qsTr("Open Calendar"); color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: qsTr("Open Calendar"); onClicked: { Shell.closePanels(); Agenda.openCalendar("") } }
                }
            }
            Text {
                visible: Agenda.events.length === 0
                text: qsTr("Nothing on today.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: Agenda.events.slice(0, 5)
                delegate: Rectangle {
                    id: ev
                    required property var modelData
                    // Again on every tick of Calendar's link (every 30 seconds), so "In 3 min" keeps up
                    readonly property double nowSecs: (Agenda.pill, Date.now() / 1000)
                    readonly property bool over: !modelData.allDay && modelData.end <= nowSecs
                    readonly property bool onNow: !modelData.allDay && modelData.start <= nowSecs && modelData.end > nowSecs
                    readonly property bool soon: !modelData.allDay && modelData.start > nowSecs && modelData.start - nowSecs < 3600
                    width: todayCol.width; height: 36
                    radius: panel.t.popRadius > 0 ? 7 : 0
                    color: evMouse.containsMouse ? panel.t.hover : (ev.onNow || ev.soon) && panel.t.style !== "mono" ? Qt.rgba(panel.t.accent.r, panel.t.accent.g, panel.t.accent.b, 0.08) : "transparent"
                    border.width: (ev.onNow || ev.soon) ? 1 : 0
                    border.color: panel.t.style === "mono" ? panel.t.text : Qt.rgba(panel.t.accent.r, panel.t.accent.g, panel.t.accent.b, 0.35)
                    opacity: ev.over ? 0.55 : 1
                    MouseArea { id: evMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.closePanels(); Agenda.openCalendar(ev.modelData.key || "") } }
                    Text {
                        x: 6; width: 44; anchors.verticalCenter: parent.verticalCenter
                        text: ev.modelData.allDay ? qsTr("All day") : Say.clock(new Date(ev.modelData.start * 1000))
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Rectangle {
                        x: 52; anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: panel.t.style === "mono" || panel.t.style === "gray" ? 0 : 4
                        color: panel.t.style === "mono" ? panel.t.text : (ev.modelData.color || panel.t.accent)
                    }
                    Column {
                        x: 66; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 66 - (joinBtn.visible ? joinBtn.width + 10 : 6)
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: ev.modelData.summary + (ev.modelData.turns ? qsTr(" · turns %1").arg(ev.modelData.turns) : "")
                            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            visible: text !== ""
                            text: ev.soon ? qsTr("In %n min", "", Math.ceil((ev.modelData.start - ev.nowSecs) / 60)) + (ev.modelData.location ? " · " + ev.modelData.location : "")
                                  : ev.modelData.kind === "birthday" ? qsTr("from Contacts") : (ev.modelData.location || "")
                            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                    Rectangle {
                        id: joinBtn
                        visible: !!ev.modelData.link && !ev.over
                        anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                        width: joinText.implicitWidth + 16; height: 22
                        radius: panel.t.popRadius > 0 ? 11 : 0
                        color: panel.t.accent
                        Text { id: joinText; anchors.centerIn: parent; text: qsTr("Join", "a meeting"); color: panel.t.onAccent; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: qsTr("Join %1").arg(ev.modelData.summary); onClicked: { Shell.closePanels(); Agenda.join(ev.modelData.link) } }
                    }
                }
            }
            Text {
                visible: Agenda.events.length > 5
                text: qsTr("%n more today", "", Agenda.events.length - 5)
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
            }
            Text {
                visible: !!Agenda.tomorrow.summary
                width: parent.width; elide: Text.ElideRight
                text: qsTr("Tomorrow: %1 at %2").arg(Agenda.tomorrow.summary || "").arg(Agenda.tomorrow.start ? Say.clock(new Date(Agenda.tomorrow.start * 1000)) : "")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
            }
        }

        // Zirah Clocks: three world clocks and the next alarm (ClockPanelClocks.qml)
        ClockPanelClocks { width: parent.width }

        Rectangle { width: parent.width; height: 1; color: panel.t.divider }
        Row {
            width: parent.width
            spacing: 14
            Text { width: parent.width - (appsLink.visible ? appsLink.implicitWidth + 14 : 0) - (clearAll.visible ? clearAll.implicitWidth + 14 : 0); text: qsTr("Notifications"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
            // Every app that notified you, and how each may (ClockApps.qml)
            Text {
                id: appsLink
                visible: Notifications.apps.length > 0
                text: qsTr("Apps"); color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: qsTr("Apps that may notify you"); onClicked: Notifications.showApps = true }
            }
            Text {
                id: clearAll
                visible: Notifications.items.length > 0
                text: qsTr("Clear all"); color: panel.t.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                MouseArea { anchors.fill: parent; anchors.margins: -4; Accessible.role: Accessible.Button; Accessible.name: qsTr("Clear all notifications"); onClicked: Notifications.clearAll() }
            }
        }
        // A choice just made on a card, with Undo
        NotifyUndoCard { width: parent.width; visible: shown && panel.open }
        Text {
            visible: Notifications.quiet
            width: parent.width; wrapMode: Text.Wrap
            text: {
                const why = Notifications.quietReason
                const s = Notifications.settings
                return why === "schedule" ? qsTr("Do Not Disturb is on until %1. Security questions still come through.").arg(Say.digits(s.to))
                     : why === "sharing" ? qsTr("Do Not Disturb is on while the screen is shared or recorded. Security questions still come through.")
                     : why === "game" ? qsTr("Do Not Disturb is on while a game plays. Security questions still come through.")
                     : why === "fullscreen" ? qsTr("Do Not Disturb is on while an app is full screen. Security questions still come through.")
                     : qsTr("Do Not Disturb is on. Security questions still come through.")
            }
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            visible: Notifications.items.length === 0 && Warnings.list.length === 0
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Nothing new.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        // Warnings nobody answered yet, and the one waiting (warnings.h), with their buttons
        Repeater {
            model: Warnings.list
            delegate: NotificationCard {
                required property var modelData
                width: col.width
                warningId: modelData.id
                report: modelData.report || ({})
                note: ({ summary: modelData.title, body: modelData.body, time: modelData.time, urgency: modelData.urgent ? 2 : 1,
                         appId: modelData.appId || "", icon: modelData.icon || "", app: "", actions: modelData.busy ? [] : modelData.buttons })
            }
        }
        Repeater {
            model: Notifications.items.slice(0, 6)
            delegate: NotificationCard {
                required property var modelData
                width: col.width
                note: modelData
                onMenu: (from) => {
                    if (panel.menuNote && panel.menuNote.id === modelData.id) { panel.menuNote = null; return }
                    panel.menuY = from.mapToItem(panel, 0, from.height).y + 4
                    panel.menuNote = modelData
                }
            }
        }
        Text {
            visible: Notifications.items.length > 6
            text: qsTr("%n more", "", Notifications.items.length - 6)
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // "⋯" on a card: its menu over the list, under the "⋯" (above it near the panel's foot).
    // (The panel can't grow while it's open, so the menu lies over it.)
    MouseArea {
        anchors.fill: parent
        visible: panel.menuNote !== null
        onClicked: panel.menuNote = null
    }
    Loader {
        active: panel.menuNote !== null
        x: panel.width - 14 - width
        y: item ? (panel.menuY + item.height <= panel.height - 8 ? panel.menuY : Math.max(8, panel.menuY - item.height - 32)) : 0
        sourceComponent: NotifyMenu { note: panel.menuNote; onDone: panel.menuNote = null }
    }
    // Every app that notified you (ClockApps.qml): over the whole panel
    Loader {
        anchors.fill: parent
        active: Notifications.showApps
        sourceComponent: ClockApps { onBack: Notifications.showApps = false }
    }
}
