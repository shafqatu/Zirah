pragma Singleton
import QtQuick
import Zirah.Ui

// The capture surfaces' own tokens, worked out from the theme the way the
// design boards (Screenshot, ScreenshotEdit) do: square corners in the
// classic themes, one-bit black and white in Mono, the dark chips that sit on
// any screen, and the accent for highlights. Dark versions come from Theme.t.
QtObject {
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool square: t.winRadius === 0
    readonly property bool night: t.night === true

    // Corners
    readonly property int btnR: square ? 0 : 6
    readonly property int barR: square ? 0 : 14
    readonly property int pillR: square ? 0 : 13
    readonly property int segR: square ? 0 : 10
    readonly property int segItemR: square ? 0 : 8
    readonly property int chipR: square ? 0 : 5
    readonly property int cardR: square ? 0 : 8
    readonly property int irR: square ? 0 : 6
    readonly property int hiR: square ? 0 : t.winRadius + 4
    readonly property bool roundHandles: !square
    readonly property bool roundLoupe: !square

    // Ink
    readonly property color ink: mono ? (night ? "#FFFFFF" : "#000000") : "#FFFFFF"          // on chips
    readonly property color hi: mono ? (night ? "#FFFFFF" : "#000000") : t.accent             // highlights, handles
    readonly property color chipBg: mono ? (night ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
    readonly property color chipText: mono && night ? "#000000" : "#FFFFFF"
    readonly property color selInk: mono ? "#000000" : "#FFFFFF"
    readonly property color selRing: mono ? "#FFFFFF" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.45)
    readonly property int selRingWidth: mono ? 2 : 1
    readonly property color shade: t.ovBg
    readonly property bool checkerShade: mono
    readonly property color loupeRing: mono ? "#FFFFFF" : "#DC2626"
    readonly property color segLine: glass && !night ? Qt.rgba(1, 1, 1, 0.25) : t.divider
    readonly property color closeBg: glass ? Qt.rgba(1, 1, 1, 0.12) : (mono ? t.popSolid : (t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)))
    readonly property color closeBorder: mono ? t.text : "transparent"
    readonly property color okInk: mono ? t.text : (t.dark ? "#4ADE80" : (t.style === "unix" ? "#1F5E22" : (t.style === "gray" ? "#1E6B1E" : "#15803D")))
    readonly property color previewBg: glass && !night ? Qt.rgba(1, 1, 1, 0.10)
        : mono ? t.popSolid
        : t.style === "unix" ? (night ? "#2A2F3A" : "#9EA3B2")
        : t.style === "gray" ? (night ? "#2A2A2A" : "#C8C8C8")
        : (t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06))
    readonly property color swBorder: mono ? t.text : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.2)
    readonly property color pinBar: mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.78)
    readonly property color recDot: mono ? t.text : "#DC2626"
    // Codes and numbers: the board's JetBrains Mono (Mono keeps its pixel face),
    // or the monospaced font the person chose
    readonly property string code: mono ? t.font : (t.monoFont !== t.themeMonoFont ? t.monoFont : "JetBrains Mono")
    // Handles: white with a dark rim in Mono, light or inverted, so they show on any screen
    readonly property color handleBorder: mono ? "#000000" : hi
    // Mono's highlight gets a line in the other colour beside it, for dark and light screens alike
    readonly property color hiRing: mono ? (night ? "#000000" : "#FFFFFF") : "transparent"

    // The capture surfaces aren't blurred by the compositor (only the shell's
    // panels are), so they use the theme's solid panel colour
    readonly property color panel: t.popSolid
}
