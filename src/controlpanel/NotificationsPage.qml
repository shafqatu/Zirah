import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Notifications (the canvas board "Control Panel: Everyday"):
// Do Not Disturb as a night sky, with its quiet hours drawn on a 24-hour
// strip and what else turns it on; then each app that has notified you, how
// often over the last week, and how it may reach you (banners, the list
// only, or not at all); then how long the list keeps them. The shell's
// notification server holds all of it (NotifySettings asks it).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: NotifySettings.settings
    readonly property var hue: Paint.hue("#F43F5E", t, c)
    readonly property var times: {
        const out = []
        for (let m = 0; m < 24 * 60; m += 30) {
            const v = String(Math.floor(m / 60)).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0")
            out.push({ value: v, label: v })
        }
        return out
    }
    function minutes(t) { return t ? parseInt(t.slice(0, 2)) * 60 + parseInt(t.slice(3, 5)) : 0 }
    // Now, for the strip's marker (moves on with the clock)
    property real nowFrac: 0
    Timer { interval: 30000; repeat: true; running: true; triggeredOnStart: true
            onTriggered: { const d = new Date(); page.nowFrac = (d.getHours() * 60 + d.getMinutes()) / 1440 } }

    component Chip: Rectangle {
        id: chip
        property string label
        property bool on
        property string key
        default property alias extra: more.data
        height: 30
        width: tick.width + caption.implicitWidth + more.width + 30
        radius: page.c.square ? 0 : 15
        color: on ? night.d.chip : "transparent"
        border.width: 1; border.color: night.d.chipBorder
        Rectangle {
            id: tick
            x: 7; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: page.c.square ? 0 : 8
            color: chip.on ? night.text : "transparent"
            border.width: chip.on ? 0 : 1.5; border.color: night.muted
            Text { anchors.centerIn: parent; visible: chip.on; text: "✓"; color: page.c.mono ? night.d.a : "#312E81"; font.pixelSize: 10; font.bold: true }
        }
        Text { id: caption; x: tick.x + tick.width + 7; anchors.verticalCenter: parent.verticalCenter; text: chip.label; color: night.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        MouseArea { x: 0; width: caption.x + caption.width + 6; height: parent.height; cursorShape: Qt.PointingHandCursor; onClicked: NotifySettings.set(chip.key, !chip.on) }
        Row { id: more; x: caption.x + caption.width + 8; anchors.verticalCenter: parent.verticalCenter; spacing: 6 }
        Accessible.role: Accessible.CheckBox
        Accessible.name: label
        Accessible.checked: on
    }

    Text {
        visible: !NotifySettings.available
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("The desktop isn’t running, so its notifications can’t be changed from here.")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
    }
    Text {
        visible: NotifySettings.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NotifySettings.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- Do Not Disturb: a night sky ---------------------------------------
    PageHero {
        id: night
        visible: NotifySettings.available
        width: parent.width
        hue: "#4338CA"
        deep: true
        padding: 18
        Item {
            width: parent.width
            height: Math.max(moon.height, body.height)
            // A few stars
            Repeater {
                model: [[0.12, 4, 2], [0.2, 30, 1.5], [0.31, 8, 2], [0.42, 22, 1.5], [0.53, 2, 2], [0.63, 18, 1.5], [0.73, 0, 2],
                        [0.81, 28, 1.5], [0.89, 6, 2], [0.95, 40, 1.5], [0.86, 118, 1.5], [0.04, 80, 2], [0.66, 128, 1.5]]
                delegate: Rectangle {
                    required property var modelData
                    visible: !page.c.mono
                    x: night.width * modelData[0] - 18; y: modelData[1]
                    width: modelData[2]; height: width; radius: width / 2
                    color: "#FFFFFF"; opacity: 0.55
                }
            }
            Shape {
                id: moon
                width: 58; height: 58
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: "transparent"
                    fillColor: page.c.mono ? night.text : "#FDE68A"
                    PathSvg { path: "M36 6 A24 24 0 1 0 54 40 A19 19 0 1 1 36 6 Z" }
                }
            }
            Column {
                id: body
                x: moon.width + 16
                width: parent.width - x
                spacing: 8
                Item {
                    width: parent.width; height: 26
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Do Not Disturb"); color: night.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: status.implicitWidth + 18; height: 20; radius: page.c.square ? 0 : 10
                            color: night.d.chip; border.width: 1; border.color: night.d.chipBorder
                            Text {
                                id: status
                                anchors.centerIn: parent
                                text: {
                                    const why = NotifySettings.quietReason
                                    if (why === "hand") return qsTr("On until you turn it off")
                                    if (why === "schedule") return qsTr("On until %1").arg(page.s.to)
                                    if (why === "sharing") return qsTr("On while the screen is shared")
                                    if (why === "game") return qsTr("On while a game plays")
                                    if (why === "fullscreen") return qsTr("On while an app is full screen")
                                    return page.s.schedule ? qsTr("Off now · on by itself at %1").arg(page.s.from) : qsTr("Off")
                                }
                                color: night.text; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                    // A faint track behind the switch, so "off" reads on the night sky
                    Rectangle {
                        anchors.centerIn: dndToggle
                        width: dndToggle.width + 4; height: dndToggle.height + 4
                        radius: page.c.square ? 0 : height / 2
                        color: night.d.track
                        visible: !NotifySettings.doNotDisturb
                    }
                    Toggle {
                        id: dndToggle
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Do Not Disturb")
                        checked: NotifySettings.doNotDisturb
                        onToggled: (on) => NotifySettings.set("doNotDisturb", on)
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("No banners: notifications wait quietly in the clock’s list. Security questions and the last battery warnings still come through.")
                    color: night.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                // The 24 hours, with the quiet ones lit
                Item {
                    id: strip
                    width: parent.width; height: 44
                    Accessible.role: Accessible.Graphic
                    Accessible.name: page.s.schedule ? qsTr("Quiet every night from %1 to %2").arg(page.s.from).arg(page.s.to) : qsTr("No quiet hours")
                    readonly property real a: page.minutes(page.s.from) / 1440
                    readonly property real b: page.minutes(page.s.to) / 1440
                    Rectangle { y: 14; width: parent.width; height: 10; radius: page.c.square ? 0 : 5; color: night.d.track }
                    // From–to, which may run past midnight (two pieces then)
                    Repeater {
                        model: !page.s.schedule ? [] : strip.a <= strip.b ? [[strip.a, strip.b]] : [[strip.a, 1], [0, strip.b]]
                        delegate: Rectangle {
                            required property var modelData
                            x: strip.width * modelData[0]; y: 14
                            width: strip.width * (modelData[1] - modelData[0]); height: 10
                            radius: page.c.square ? 0 : 5
                            color: page.c.mono ? night.text : "#A5B4FC"
                        }
                    }
                    Rectangle { x: strip.width * page.nowFrac - 1; y: 7; width: 2; height: 24; color: page.c.mono ? night.text : "#FDE68A" }
                    Text { x: strip.width * page.nowFrac - width / 2; y: -7; text: qsTr("now"); color: page.c.mono ? night.text : "#FDE68A"; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
                    Repeater {
                        model: [0, 6, 12, 18, 24]
                        delegate: Text {
                            required property int modelData
                            y: 28
                            x: modelData === 0 ? 0 : modelData === 24 ? strip.width - width : strip.width * modelData / 24 - width / 2
                            text: String(modelData).padStart(2, "0") + ":00"
                            color: night.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                        }
                    }
                }
                // What else makes it quiet
                Flow {
                    width: parent.width
                    spacing: 8
                    Chip {
                        label: qsTr("Every night")
                        key: "schedule"
                        on: page.s.schedule === true
                        Dropdown { width: 80; fontSize: 11; menu: page.host ? page.host.menu : null; options: page.times; current: page.s.from; onPicked: (v) => NotifySettings.set("from", v); Accessible.name: qsTr("From") }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("to"); color: night.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        Dropdown { width: 80; fontSize: 11; menu: page.host ? page.host.menu : null; options: page.times; current: page.s.to; onPicked: (v) => NotifySettings.set("to", v); Accessible.name: qsTr("To") }
                    }
                    Chip { label: qsTr("While sharing or recording the screen"); key: "whileSharing"; on: page.s.whileSharing === true }
                    Chip { label: qsTr("While an app is full screen"); key: "whileFullscreen"; on: page.s.whileFullscreen === true }
                }
            }
        }
    }

    // ---- Each app -----------------------------------------------------------
    Card {
        visible: NotifySettings.available
        width: parent.width
        spacing: 0
        Item {
            x: 16; width: parent.width - 32; height: 36
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("APPS THAT HAVE NOTIFIED YOU"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }
            Text { visible: NotifySettings.apps.length > 0; x: parent.width - 296 - 104; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Last 7 days"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Text { visible: NotifySettings.apps.length > 0; x: parent.width - 296; anchors.verticalCenter: parent.verticalCenter; text: qsTr("How it may reach you"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        }
        Text {
            visible: NotifySettings.apps.length === 0
            x: 16; width: parent.width - 32; bottomPadding: 16
            wrapMode: Text.Wrap
            text: qsTr("No app has notified you yet. Each one shows up here the first time it does.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Repeater {
            model: NotifySettings.apps
            delegate: Item {
                id: appRow
                required property var modelData
                readonly property bool off: modelData.mode === "off"
                readonly property int peak: Math.max(1, Math.max.apply(null, modelData.week))
                width: parent.width; height: 52
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                AppIcon {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    appId: appRow.modelData.appId || ""; icon: appRow.modelData.icon || ""
                    size: 30
                    opacity: appRow.off ? 0.5 : 1
                }
                Column {
                    x: 58; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 58 - 296 - 104 - 28
                    opacity: appRow.off ? 0.55 : 1
                    Text { width: parent.width; elide: Text.ElideRight; text: appRow.modelData.name || appRow.modelData.key; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: {
                            const n = appRow.modelData.total
                            const when = appRow.modelData.last ? new Date(appRow.modelData.last) : null
                            const last = when ? qsTr("the last %1").arg(when.toLocaleString(Qt.locale(), new Date().toDateString() === when.toDateString() ? "HH:mm" : "d MMM")) : ""
                            const count = n === 0 ? qsTr("None this week") : n === 1 ? qsTr("1 this week") : qsTr("%1 this week").arg(n)
                            return (appRow.off ? qsTr("Not allowed") + " · " : "") + count + (last ? " · " + last : "")
                        }
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                // The week, a bar a day (oldest first)
                Row {
                    x: parent.width - 16 - 296 - 104; anchors.bottom: parent.bottom; anchors.bottomMargin: 13
                    spacing: 5
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("%1 in the last 7 days").arg(appRow.modelData.total)
                    Repeater {
                        model: appRow.modelData.week
                        delegate: Rectangle {
                            required property int modelData
                            anchors.bottom: parent ? parent.bottom : undefined
                            width: 8
                            height: modelData > 0 ? 6 + Math.round(20 * modelData / appRow.peak) : 3
                            radius: page.c.square ? 0 : 2
                            color: modelData === 0 ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.12))
                                 : appRow.off || page.c.mono ? page.c.muted : page.hue.mid
                            border.width: page.c.mono && modelData === 0 ? 1 : 0; border.color: page.c.text
                        }
                    }
                }
                Segmented {
                    x: parent.width - 16 - 296; anchors.verticalCenter: parent.verticalCenter
                    width: 296
                    itemHeight: 26
                    options: [{ value: "banners", label: qsTr("Banners") }, { value: "list", label: qsTr("List only") }, { value: "off", label: qsTr("Off") }]
                    current: appRow.modelData.mode
                    onPicked: (v) => NotifySettings.setAppMode(appRow.modelData.key, v)
                }
            }
        }
    }

    // ---- The helper: the professor (src/shell/warnings.h, ProfessorPanel.qml) ---
    // Warnings come with him or without; only he goes when this is off
    Card {
        id: helper
        readonly property bool on: Appearance.prefs["professor.show"] !== false
        width: parent.width
        Item {
            x: 16; width: parent.width - 32; height: 92
            Professor {
                x: -6; anchors.verticalCenter: parent.verticalCenter
                width: 84; height: 84
                move: "hello"
                opacity: helper.on ? 1 : 0.35
                clickable: helper.on
            }
            Column {
                x: 92; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 92 - 70
                spacing: 3
                Text { text: qsTr("The professor"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("He tells you when an app stops or freezes, the battery runs low or the disk fills up, and answers questions from the top bar. Without him the warnings still come.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Toggle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("The professor"); checked: helper.on
                onToggled: (on) => ControlPanel.setPref("professor.show", on)
            }
        }
        // Last week in four lines, on Mondays (src/report/panel/WeeklyPage.qml)
        SettingRow {
            title: qsTr("His weekly report")
            subtitle: Weekly.when === "never" ? qsTr("Never")
                    : Weekly.when === "new" ? qsTr("On Mondays, only when something’s new. Made on this computer, for you only.")
                    : qsTr("On Mondays, in four lines. Made on this computer, for you only.")
            PushButton { text: qsTr("What’s in it…", "the weekly report"); onClicked: page.host.open("notifications/weekly") }
        }
    }

    // ---- How long the list keeps them --------------------------------------
    Card {
        visible: NotifySettings.available
        width: parent.width
        SettingRow {
            title: qsTr("Keep notifications in the list for")
            subtitle: qsTr("Kept on this computer only")
            divider: false
            Row {
                spacing: 10
                Dropdown {
                    width: 130; fontSize: 12
                    menu: page.host ? page.host.menu : null
                    options: [{ value: 1, label: qsTr("A day") }, { value: 7, label: qsTr("A week") }, { value: 30, label: qsTr("A month") }]
                    current: page.s.keepDays
                    onPicked: (v) => NotifySettings.set("keepDays", v)
                }
                PushButton { text: qsTr("Clear the list"); onClicked: NotifySettings.clearList() }
            }
        }
    }
}
