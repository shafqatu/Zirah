import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Games › Will it play? (the Gaming board, steps 8 and 9):
// any game's name → what AreWeAntiCheatYet's list says about its online play
// on Linux. The list comes with Zirah's updates; nothing is looked up online.
// On an ARM chip, first what plays here at all.
Column {
    id: will
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property color hueColor: "#DC2626"
    function tone(name) { return mono ? c.text : name === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35)) : name === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : name === "bad" ? c.bad : c.accent }
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var st: Games.state
    readonly property bool arm: st.chip === "aarch64"
    readonly property var results: Games.results

    function dateWords(iso) {
        if (!iso) return ""
        const d = new Date(String(iso).slice(0, 10) + "T12:00:00")
        return isNaN(d.getTime()) ? "" : d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function why(v) {
        return v === "plays" ? qsTr("Its makers let Linux play online.")
             : v === "proton" ? qsTr("It plays online through Proton, Steam’s Windows layer; nobody stops it.")
             : v === "depends" ? qsTr("It may play online, but only as its note says: another Proton, a setting, or a part some computers don’t have.")
             : v === "notyet" ? qsTr("Its makers said Linux will come. Online play may not work until then.")
             : v === "blocked" ? qsTr("Its anti-cheat throws Linux out of online play. Offline parts may work.")
             : v === "refused" ? qsTr("Its makers keep Linux out of online play on purpose. Only they can change that.")
             : qsTr("No anti-cheat facts known; most such games play.")
    }
    // A made-up cover: the game's first letter on a colour from its name (nobody's art)
    function coverHue(name) {
        const hues = ["#B45309", "#0F766E", "#6D28D9", "#BE123C", "#1D4ED8", "#15803D", "#A16207", "#334155"]
        let h = 0
        for (let i = 0; i < (name || "").length; ++i) h = (h * 31 + name.charCodeAt(i)) % 9973
        return hues[h % hues.length]
    }

    // ---- an ARM chip: what plays here ----
    Rectangle {
        visible: will.arm
        width: parent.width; height: armCol.height + 28
        radius: will.c.radius
        readonly property var amber: Paint.hue("#B45309", will.t, will.c)
        color: will.mono ? "transparent" : amber.wash
        border.width: 1; border.color: will.mono ? will.c.text : amber.border
        Row {
            x: 16; y: 14; width: parent.width - 32; spacing: 14
            Rectangle {
                width: 52; height: 52; radius: will.c.square ? 0 : 10
                color: will.mono ? "transparent" : parent.parent.amber.soft; border.width: 1.5; border.color: will.mono ? will.c.text : parent.parent.amber.line
                Text { anchors.centerIn: parent; text: "ARM"; color: will.mono ? will.c.text : parent.parent.parent.amber.ink; font.family: will.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Black }
            }
            Column {
                id: armCol
                width: parent.width - 66; spacing: 5
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("This computer has an ARM chip"); color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Valve doesn’t offer Steam for ARM computers yet; the day it does, Get Steam comes to Zirah Store’s Games. Games made for Linux play here, and so do games in the cloud. Windows games need an Intel or AMD computer.")
                    color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    // ---- the search ----
    Row {
        width: parent.width; spacing: 12
        Field {
            id: words
            width: parent.width - credit.width - 12
            placeholder: qsTr("Any game, yours or not: type its name")
            name: qsTr("Game’s name")
            onEdited: Games.search(text)
            Component.onCompleted: if (Games.query !== "") text = Games.query
        }
        Text {
            id: credit
            anchors.verticalCenter: parent.verticalCenter
            text: will.st.listDate ? qsTr("Facts as of %1").arg(will.dateWords(will.st.listDate)) : ""
            color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- nothing typed yet: what the answers mean ----
    Card {
        visible: words.text.trim() === ""
        width: parent.width; padding: 16
        Column {
            width: parent.width; spacing: 10
            Text { text: qsTr("What the answers mean"); color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
            // (on ARM first: what the answers are for)
            Row {
                visible: will.arm
                spacing: 12
                Item {
                    width: 130; height: 22
                    GamesVerdict { page: will.page; verdict: "plays"; arm: true }
                }
                Text { anchors.verticalCenter: parent.verticalCenter; width: will.width - 180; wrapMode: Text.Wrap; text: qsTr("Steam’s games are made for Intel and AMD chips; the words under each game say how it plays on one of those."); color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(12) }
            }
            Repeater {
                model: ["plays", "proton", "depends", "notyet", "blocked", "refused", ""]
                Row {
                    required property string modelData
                    spacing: 12
                    Item {
                        width: 130; height: 22
                        GamesVerdict { page: will.page; verdict: parent.parent.modelData }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; width: will.width - 180; wrapMode: Text.Wrap; text: will.why(parent.modelData); color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Only online play is the question: a game with its makers’ anti-cheat may still play offline. %1 games are on the list.").arg(will.st.listSize || 0)
                color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // ---- what it found ----
    Text {
        visible: words.text.trim() !== ""
        text: will.results.length === 0 ? qsTr("NOTHING FOUND") : qsTr("%n game(s)", "how many games the search found (shown in capitals)", will.results.length).toLocaleUpperCase()
        color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
    }
    Text {
        visible: words.text.trim() !== "" && will.results.length === 0
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("No game on the list has those words. A game that isn’t on it most likely has no anti-cheat in the way: most such games play.")
        color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Column {
        visible: words.text.trim() !== "" && will.results.length > 0
        width: parent.width
        Repeater {
            model: will.results
            Item {
                id: row
                required property var modelData
                required property int index
                readonly property var g: modelData
                width: will.width; height: Math.max(cover.height, info.height) + 16
                Rectangle {
                    id: cover
                    x: 4; y: 8; width: 36; height: 48
                    radius: will.c.square ? 0 : 5
                    color: will.mono ? will.c.bg : will.coverHue(row.g.name)
                    border.width: will.mono ? 1 : 0; border.color: will.c.text
                    Text { anchors.centerIn: parent; text: (row.g.name || "?").charAt(0).toUpperCase(); color: will.mono ? will.c.text : "#FFFFFF"; font.family: will.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
                }
                Column {
                    id: info
                    x: 54; y: 8; width: parent.width - 60; spacing: 4
                    Row {
                        width: parent.width; spacing: 10
                        Column {
                            width: Math.min(260, parent.width * 0.4)
                            Text { width: parent.width; elide: Text.ElideRight; text: row.g.name; color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: [row.g.steam ? qsTr("On Steam") : "", row.g.native ? qsTr("Made for Linux too") : qsTr("Windows game")].filter(x => x).join(" · ")
                                color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        GamesVerdict { page: will.page; verdict: row.g.verdict; arm: will.arm; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: row.g.note ? row.g.note : will.why(row.g.verdict); color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(12) }
                    Text {
                        visible: (row.g.anticheats || []).length > 0 || !!row.g.changed
                        width: parent.width; wrapMode: Text.Wrap
                        text: [(row.g.anticheats || []).length > 0 ? qsTr("Anti-cheat: %1").arg(row.g.anticheats.join(", ")) : "",
                               row.g.changed ? qsTr("checked %1").arg(will.dateWords(row.g.changed)) : ""].filter(x => x).join(" · ")
                        color: will.c.muted; font.family: will.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: will.c.divider; visible: row.index < will.results.length - 1 }
            }
        }
    }

    // ---- where the facts come from ----
    Rectangle {
        width: parent.width; height: srcText.implicitHeight + 20
        radius: will.c.radius
        color: will.mono ? "transparent" : Paint.alpha(will.c.text, 0.05)
        border.width: 1; border.color: will.c.cardBorder
        PathIcon { x: 12; y: 10; size: 16; lineWidth: 2; color: will.c.muted; path: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z" }
        Text {
            id: srcText
            x: 38; y: 10; width: parent.width - 50; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            linkColor: will.mono ? will.c.text : will.c.accent
            text: qsTr("From AreWeAntiCheatYet’s list (MIT), as of %1: %2. It comes with Zirah’s updates; your games and what you type here never leave this computer.")
                    .arg(will.dateWords(will.st.listDate) || "–").arg("<a href=\"https://areweanticheatyet.com\">areweanticheatyet.com</a>")
            color: will.c.text; font.family: will.t.font; font.pixelSize: Theme.fs(12)
            onLinkActivated: (link) => Qt.openUrlExternally(link)
        }
    }
}
