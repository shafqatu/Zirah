import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Games › Game mode (the Gaming board, step 6): what game mode
// does while a game plays, its switches, the game playing now, and the week.
// The settings are the game service's (zirah-games); the shell does the rest.
Column {
    id: mode
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property color hueColor: "#DC2626"
    function tone(name) { return mono ? c.text : name === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35)) : name === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : name === "bad" ? c.bad : c.accent }
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var st: Games.state
    readonly property var s: st.settings || ({})
    readonly property var game: st.game || ({})
    readonly property var week: Games.week
    Component.onCompleted: Games.loadWeek()
    Connections { target: Games; function onChanged() { if (!Games.state.playing) Games.loadWeek() } }

    function gameName(n) { return !n || n === "?" ? qsTr("A game") : n }
    function launcherWords(l) {
        return l === "steam" ? qsTr("Steam") : l === "heroic" ? qsTr("Heroic") : l === "lutris" ? qsTr("Lutris")
             : l === "store" ? qsTr("Zirah Store") : l === "gamemode" ? qsTr("It asked for game mode") : ""
    }
    function minutesWords(m) {
        m = Math.round(m || 0)
        if (m < 60) return qsTr("%1 min").arg(m)
        return m % 60 === 0 ? qsTr("%1 h").arg(Math.floor(m / 60)) : qsTr("%1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60)
    }
    function sinceWords(secs) {
        if (!secs) return ""
        return qsTr("since %1").arg(Qt.formatTime(new Date(secs * 1000), Qt.locale().timeFormat(Locale.ShortFormat)))
    }

    // ---- what it is ----
    PageHero {
        width: parent.width; hue: mode.hueColor
        Row {
            width: parent.width; spacing: 18
            Column {
                width: parent.width - pic.width - 18; spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Game mode"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Comes on by itself when a game opens, and puts everything back when it closes.")
                    color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    topPadding: 4; spacing: 9
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Start by itself"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Start by itself"); checked: mode.s.auto !== false; enabled: Games.running; onToggled: (on) => Games.set("auto", on) }
                }
            }
            // A game opens → five things happen
            Row {
                id: pic
                spacing: 10
                anchors.verticalCenter: parent.verticalCenter
                readonly property bool roomy: mode.width > 760
                visible: roomy
                Column {
                    spacing: 4
                    Rectangle {
                        width: 64; height: 44; radius: mode.c.square ? 0 : 7
                        color: mode.mono ? mode.c.bg : (Theme.dark ? "#34383F" : "#E2E8F0"); border.width: 2; border.color: mode.c.text
                        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.4; color: mode.c.text; path: "M8 5l11 7-11 7z" }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("a game opens"); color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                PathIcon { y: 12; size: 20; lineWidth: 2; color: mode.c.text; path: "M4 12h15 M13 6l6 6-6 6" }
                Repeater {
                    model: [{ d: "M4 17a8 8 0 1 1 16 0 M12 17l4-5", w: qsTr("full speed") },
                            { d: "M20 14A8 8 0 1 1 10 4a6 6 0 0 0 10 10z", w: qsTr("no notes") },
                            { d: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z", w: qsTr("stays on") },
                            { d: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4", w: qsTr("graphics card") },
                            { d: "M8 5v14 M16 5v14", w: qsTr("updates wait") }]
                    Column {
                        required property var modelData
                        spacing: 4
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 42; height: 42; radius: mode.c.square ? 0 : 21
                            color: mode.mono ? mode.c.bg : mode.hue.soft; border.width: 1.5; border.color: mode.mono ? mode.c.text : mode.hue.line
                            PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: mode.mono ? mode.c.text : mode.hue.ink; path: parent.parent.modelData.d }
                        }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: parent.modelData.w; color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
    }

    Row {
        width: parent.width; spacing: 12
        // ---- while a game plays ----
        Card {
            id: whileCard
            width: Math.round((parent.width - 12) * 0.58)
            Item { width: 1; height: 6 }
            Text { x: 16; text: qsTr("While a game plays"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
            SettingRow {
                title: qsTr("Full speed")
                subtitle: qsTr("Performance while plugged in, Balanced on battery. Your own choice comes back afterwards.")
            }
            SettingRow {
                title: qsTr("Notifications wait")
                subtitle: qsTr("Do Not Disturb until the game closes; alarms and calls still ring")
                Toggle { name: qsTr("Notifications wait"); checked: mode.s.quiet !== false; enabled: Games.running; onToggled: (on) => Games.set("quiet", on) }
            }
            SettingRow {
                title: qsTr("Lock after")
                subtitle: qsTr("with nothing pressed; a controller counts as you being there")
                Segmented {
                    options: [{ label: qsTr("15 min"), value: 15 }, { label: qsTr("30 min"), value: 30 }, { label: qsTr("1 hour"), value: 60 }]
                    current: mode.s.lockMinutes || 30
                    enabled: Games.running
                    onPicked: (v) => Games.set("lockMinutes", v)
                }
            }
            SettingRow {
                visible: !!mode.st.nvidiaHere
                title: qsTr("Games on the NVIDIA card")
                subtitle: qsTr("on battery too; the desktop stays on the built-in chip")
                Toggle { name: qsTr("Games on the NVIDIA card"); checked: mode.s.nvidia !== false; enabled: Games.running; onToggled: (on) => Games.set("nvidia", on) }
            }
            SettingRow {
                title: qsTr("Updates and backups wait")
                subtitle: qsTr("Store, boxes and Backup carry on afterwards")
                Toggle { name: qsTr("Updates and backups wait"); checked: mode.s.waitUpdates !== false; enabled: Games.running; onToggled: (on) => Games.set("waitUpdates", on) }
            }
            SettingRow {
                title: qsTr("Say so when a game can’t play online")
                subtitle: qsTr("as it starts, from the list in Will it play?")
                divider: false
                Toggle { name: qsTr("Say so when a game can’t play online"); checked: mode.s.warn !== false; enabled: Games.running; onToggled: (on) => Games.set("warn", on) }
            }
        }

        // ---- now ----
        Column {
            width: parent.width - whileCard.width - 12; spacing: 12
            Rectangle {
                width: parent.width; height: nowCol.height + 28
                radius: mode.c.radius
                color: mode.st.playing && !mode.mono ? mode.hue.wash : mode.c.card
                border.width: 1; border.color: mode.st.playing && !mode.mono ? mode.hue.border : mode.c.cardBorder
                Column {
                    id: nowCol
                    x: 16; y: 14; width: parent.width - 32; spacing: 8
                    Row {
                        spacing: 9
                        Rectangle {
                            width: 34; height: 34; radius: mode.c.square ? 0 : 9
                            color: mode.mono ? "transparent" : mode.hue.soft; border.width: mode.mono ? 1 : 0; border.color: mode.c.text
                            PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: mode.mono ? mode.c.text : mode.hue.ink
                                       path: "M7 9h10a4 4 0 0 1 4 4 3 3 0 0 1-5 2.2L14.5 14h-5L8 15.2A3 3 0 0 1 3 13a4 4 0 0 1 4-4z M8 11v3 M6.5 12.5h3 M15.5 12h.01 M17.5 13.5h.01" }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: nowCol.width - 43
                            Text { width: parent.width; elide: Text.ElideRight; text: mode.st.playing ? qsTr("Playing now: %1").arg(mode.gameName(mode.game.name)) : qsTr("No game playing"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: mode.st.playing ? [mode.launcherWords(mode.game.launcher), mode.sinceWords(mode.game.since)].filter(x => x).join(" · ") : qsTr("Game mode is off")
                                color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                    Text {
                        visible: !mode.st.playing
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Zirah knows games from Steam, Heroic, Lutris and the Store’s Games, and any game that asks for game mode.")
                        color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12)
                    }
                    // What the list says about it
                    GamesVerdict {
                        visible: !!mode.game.verdict
                        page: mode.page
                        verdict: mode.game.verdict ? mode.game.verdict.verdict : ""
                    }
                    Text {
                        visible: !Games.running
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("The game service isn’t answering, so these can’t be changed now.")
                        color: mode.tone("warn"); font.family: mode.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
    }

    // ---- this week ----
    Card {
        width: parent.width; padding: 16
        Row {
            width: parent.width; spacing: 22
            Column {
                spacing: 6
                Text { text: qsTr("This week"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                Row {
                    spacing: 10; topPadding: 4
                    readonly property real most: Math.max(30, ...((mode.week.days || []).map(d => d.minutes || 0)))
                    Repeater {
                        model: mode.week.days || []
                        Column {
                            required property var modelData
                            spacing: 4
                            Item {
                                width: 26; height: 70
                                Rectangle {
                                    anchors.bottom: parent.bottom; width: parent.width
                                    height: (parent.parent.modelData.minutes || 0) > 0 ? Math.max(3, 70 * parent.parent.modelData.minutes / parent.parent.parent.most) : 0
                                    radius: mode.c.square ? 0 : 3
                                    color: mode.mono ? mode.c.text : mode.hue.mid
                                }
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: mode.c.divider }
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: Qt.locale().dayName(new Date(parent.modelData.day + "T12:00:00").getDay(), Locale.ShortFormat)
                                color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
            }
            Rectangle { width: 1; height: 110; color: mode.c.divider }
            Column {
                spacing: 3
                Text { text: mode.minutesWords(mode.week.minutes); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                Text { text: qsTr("in game mode, the last 7 days"); color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12) }
            }
            Rectangle { width: 1; height: 110; color: mode.c.divider }
            Column {
                width: Math.max(160, parent.width - 520); spacing: 6
                Text { text: qsTr("Most played", "the games played longest this week"); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                Repeater {
                    model: (mode.week.games || []).slice(0, 4)
                    Item {
                        required property var modelData
                        width: parent.width; height: 18
                        Text { width: parent.width - 80; elide: Text.ElideRight; text: mode.gameName(parent.modelData.name); color: mode.c.text; font.family: mode.t.font; font.pixelSize: Theme.fs(12) }
                        Text { anchors.right: parent.right; text: mode.minutesWords(parent.modelData.minutes); color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                Text { visible: (mode.week.games || []).length === 0; text: qsTr("Nothing played this week"); color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(12) }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Counted on this computer only."); color: mode.c.muted; font.family: mode.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }
}
