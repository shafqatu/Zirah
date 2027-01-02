pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Pictures' colours and shapes over the theme's (started from Paint's,
// the boards' k and w tokens): tiles, chips, sliders, and the picture's stage
// and floating tool bar from the PicturesView board's `stage`. Light in every
// theme but Glass and the dark versions, where they follow the dark content.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool gel: t.style === "gel"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool dark: Theme.dark
    readonly property bool square: c.square
    function rgba(hex, a) { const q = Qt.color(hex); return Qt.rgba(q.r, q.g, q.b, a) }
    function w(a) { return Qt.rgba(1, 1, 1, a) }
    function slate(a) { return Qt.rgba(15 / 255, 23 / 255, 42 / 255, a) }

    // Shapes: square in the classic and one-bit themes
    readonly property real r: square ? 0 : 10
    readonly property real ir: square ? 0 : 8
    readonly property real tileR: square ? 0 : 10
    readonly property real pillR: square ? 0 : 10
    readonly property real boxR: square ? 0 : 4
    readonly property real heroR: square ? 0 : 12
    readonly property bool round: !square           // dots and knobs are circles

    // One-bit ink and paper (white on black in Mono's dark version)
    readonly property color ink: mono ? (dark ? "#FFFFFF" : "#000000") : t.cText
    readonly property color paper: mono ? (dark ? "#000000" : "#FFFFFF") : "#FFFFFF"

    readonly property color text: t.cText
    readonly property color muted: t.cMuted
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color acc: mono ? ink : t.accent
    readonly property color accFill: mono ? ink : (dark && (glass || t.style === "frosted") ? "#3B82F6" : t.accent)
    readonly property color accSoft: mono ? paper : rgba(acc, dark ? 0.16 : 0.10)
    readonly property color ring: acc                                   // 2 px, a chosen tile
    readonly property color ringOff: dark ? (mono ? ink : w(0.14)) : mono ? ink : unix ? "#5E6373" : gray ? "#888888" : slate(0.12)
    readonly property color line: dark ? (mono ? ink : w(0.10)) : mono ? ink : unix ? "#8A8F9E" : gray ? "#AAAAAA" : slate(0.10)
    readonly property color track: dark ? (mono ? paper : w(0.12)) : mono ? paper : unix ? "#9EA3B2" : gray ? "#CCCCCC" : slate(0.08)
    readonly property color trackBorder: mono ? ink : "transparent"
    readonly property color tile: dark ? (mono ? paper : w(0.06)) : unix ? "#D3D6DE" : "#FFFFFF"
    readonly property color iconBg: dark ? (mono ? paper : w(0.08)) : mono ? paper : slate(0.05)
    readonly property color iconRing: mono ? ink : "transparent"
    readonly property color hover: dark ? w(0.08) : mono ? "#D4D4D4" : slate(0.06)
    readonly property color fieldBg: c.fieldBg
    readonly property color fieldBorder: c.fieldBorder
    readonly property color fieldText: c.fieldText
    readonly property color pop: t.popSolid
    readonly property color popBorder: mono ? ink : (dark ? w(0.16) : (classic ? t.popBorder : slate(0.1)))
    readonly property color popText: t.text
    readonly property color popMuted: t.muted
    readonly property color popLine: dark ? w(0.12) : mono ? ink : slate(0.1)
    readonly property color hiShadow: rgba(dark ? "#60A5FA" : (mono ? "#000000" : t.accent), 0.12)   // a chosen tile's glow
    // Around the picture
    readonly property color around: mono ? paper : dark ? Qt.rgba(0, 0, 0, 0.25) : unix ? "#9EA3B2" : gray ? "#BDBDBD" : gel ? "#DCE3EC" : slate(0.06)
    // A status: done
    readonly property color okInk: mono ? ink : dark ? "#4ADE80" : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D"
    // Switches
    readonly property color switchOff: t.tOff
    readonly property color switchOffBorder: mono ? ink : t.tOffBorder
    readonly property color knobLine: mono ? ink : classic ? "#2A2D38" : "transparent"
    readonly property string font: t.font

    // ---- the stage: a neutral backdrop, so pictures look right ----
    readonly property color stage: mono ? paper : (dark || glass) ? "#0C0C0E" : unix ? "#9EA3B2" : gray ? "#D2D2D2" : gel ? "#E4EAF2" : "#E3E9F1"
    readonly property color stageInk: (dark || glass) && !mono ? "#F4F4F5" : ink
    readonly property color stageMuted: (dark || glass) && !mono ? rgba("#F4F4F5", 0.6) : mono ? ink : "#475569"
    // the floating tool bar over the picture
    readonly property color pill: (dark || glass) && !mono ? rgba("#202024", 0.82) : mono ? paper : unix ? "#C3C7D2" : gray ? "#EEEEEE" : gel ? "#F5F8FC" : w(0.86)
    readonly property color pillBorder: (dark || glass) && !mono ? w(0.14) : mono ? ink : unix ? "#2A2D38" : gray ? "#000000" : gel ? "#8FA6CC" : w(0.95)
    readonly property color pillInk: (dark || glass) && !mono ? "#F4F4F5" : classic || mono ? ink : "#0F172A"
    readonly property color pillMuted: (dark || glass) && !mono ? rgba("#F4F4F5", 0.6) : mono ? ink : "#475569"
    readonly property color pillSep: (dark || glass) && !mono ? w(0.14) : mono ? ink : unix ? "#5E6373" : gray ? "#888888" : slate(0.12)
    readonly property color pillOn: mono ? ink : (dark || glass) ? w(0.16) : unix ? "#9EA3B2" : gray ? "#CCCCCC" : rgba(t.accent, 0.12)
    readonly property color pillOnInk: mono ? paper : (dark || glass) ? "#FFFFFF" : classic ? ink : t.accent
    readonly property color pillHover: (dark || glass) && !mono ? w(0.10) : mono ? "#D4D4D4" : slate(0.06)
    readonly property real pillRadius: square ? 0 : 12
    readonly property bool pillShadow: !classic && !mono
    readonly property bool hardShadow: mono
    // the round arrows and the small labels over the picture
    readonly property color hud: mono ? paper : classic ? (unix ? "#C3C7D2" : "#EEEEEE") : rgba("#0F172A", 0.62)
    readonly property color hudInk: mono || classic ? ink : "#FFFFFF"
    readonly property color hudBorder: mono || classic ? ink : "transparent"
    // a status: warning (the location card)
    readonly property color warnInk: mono ? ink : dark || glass ? "#FBBF24" : "#B45309"
    readonly property color warnFill: mono ? ink : "#F59E0B"
    readonly property color warnSoft: mono ? paper : dark || glass ? rgba("#FBBF24", 0.14) : rgba("#F59E0B", 0.14)
    readonly property color warnLine: mono ? ink : dark || glass ? rgba("#FBBF24", 0.45) : rgba("#D97706", 0.45)
    readonly property color badInk: mono ? ink : dark || glass ? "#F87171" : (t.danger || "#DC2626")
    readonly property color badSoft: mono ? paper : dark || glass ? rgba("#F87171", 0.12) : rgba("#DC2626", 0.08)
    readonly property color okSoft: mono ? paper : dark || glass ? rgba("#4ADE80", 0.14) : rgba("#16A34A", 0.12)
    readonly property color okFill: mono ? ink : dark || glass ? "#22C55E" : "#16A34A"
    // colour tags (Files' words)
    function tagColour(name) {
        if (mono) return ink
        const c = { red: "#EF4444", orange: "#F97316", yellow: "#EAB308", green: "#22C55E", blue: "#3B82F6", purple: "#A855F7", gray: "#94A3B8" }
        return c[name] || "transparent"
    }
    // A page colour, finished per theme (the Formats sheet's groups)
    function hueSoft(h) { return mono ? paper : dark || glass ? rgba(h, 0.16) : classic ? Qt.tint(t.cBg, rgba(h, 0.18)) : Qt.tint("#FFFFFF", rgba(h, 0.12)) }
    function hueInk(h) { return mono ? ink : dark || glass ? Qt.lighter(h, 1.45) : Qt.darker(h, 1.3) }
    function hueLine(h) { return mono ? ink : rgba(h, dark || glass ? 0.45 : 0.4) }
}
