import QtQuick
import Zirah.Ui
import Zirah.Shell

// Fcitx's candidate list in the desktop's look (typing.h): the theme's
// solid panel colour, its text, accent and corners, its font and size, and
// Language & Region's "across or down". Typing writes them as Fcitx's own
// theme "zirah" (nine-slice pictures for the corners) and Fcitx reloads it,
// so the list matches all six looks, light and dark, and follows changes.
Item {
    readonly property var t: Theme.t
    readonly property bool square: t.style === "unix" || t.style === "gray" || t.style === "mono"
    readonly property var look: ({
        bg: t.popSolid,
        border: t.style === "mono" ? t.text : square ? t.popBorder : t.dark ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16),
        text: t.text, muted: t.muted, accent: t.accent, accentText: t.onAccent,
        radius: square ? 0 : t.popRadius, borderWidth: t.style === "mono" ? 2 : 1,
        font: t.font, fontPx: Theme.fs(15),
        vertical: (Shell.prefs["typing.candidates"] || "across") === "down"
    })
    onLookChanged: Qt.callLater(apply)
    Component.onCompleted: apply()
    function apply() { Typing.setLook(look) }
}
