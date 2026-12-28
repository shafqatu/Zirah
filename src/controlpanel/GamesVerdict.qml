import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// What AreWeAntiCheatYet's list says about a game, as a chip in its colour:
// plays (its makers let Linux online), proton (it plays online through
// Proton), depends (only as the list's note says), notyet, blocked, refused,
// unknown (not on the list). With arm (an ARM computer), a game that would
// play on Intel or AMD says that it needs one.
Rectangle {
    id: chip
    property var page   // (unused: kept so pages can pass themselves)
    property string verdict: ""
    property bool arm: false
    readonly property string shown: arm && ["plays", "proton", "depends", "notyet"].includes(verdict) ? "arm" : verdict
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property string tone: shown === "plays" || shown === "proton" ? "ok" : shown === "notyet" || shown === "depends" || shown === "arm" ? "warn"
                                 : shown === "blocked" || shown === "refused" ? "bad" : "none"
    readonly property string words: shown === "plays" ? qsTr("Online works") : shown === "proton" ? qsTr("Plays here")
                                  : shown === "depends" ? qsTr("It depends") : shown === "arm" ? qsTr("Needs Intel or AMD")
                                  : shown === "notyet" ? qsTr("Not yet") : shown === "blocked" ? qsTr("Online blocked")
                                  : shown === "refused" ? qsTr("Online refused") : qsTr("Not on the list")
    readonly property string icon: tone === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : tone === "warn" ? "M12 4l9 16H3z M12 10v4 M12 17h.01"
                                 : tone === "bad" ? "M6 6l12 12 M18 6L6 18" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01"
    readonly property color ink: mono ? c.text : tone === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35))
                               : tone === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : tone === "bad" ? c.bad : c.muted
    height: 22; width: chipText.implicitWidth + 30
    radius: c.square ? 0 : 11
    color: mono ? c.bg : Paint.alpha(tone === "ok" ? c.ok : tone === "warn" ? c.warn : tone === "bad" ? c.bad : c.text, tone === "none" ? 0.07 : 0.14)
    border.width: mono ? 1 : 0; border.color: c.text
    Accessible.role: Accessible.StaticText
    Accessible.name: words
    PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; color: chip.ink; path: chip.icon }
    Text { id: chipText; x: 22; anchors.verticalCenter: parent.verticalCenter; text: chip.words; color: chip.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
}
