pragma Singleton
import QtQuick
import "panetint.js" as PaneTint

// The six Zirah themes from the design, as QML tokens. Main.qml binds
// name/level/accent/reduceMotion from the shell's settings; everything else
// reads Theme.t.<token>.
QtObject {
    id: theme

    property string name: "Frosted"
    property string level: "Full"          // Full, Balanced, Basic
    property string accentOverride: ""     // only Frosted takes a custom accent
    property bool reduceMotion: false
    property string uiFont: ""             // the person's own fonts (Control Panel › Fonts), "" = the theme's
    property string monoFont: ""
    property real textScale: 1.0           // Control Panel › Fonts › Text size
    // How see-through the shell's top bar, dock and All apps grid are, 0
    // (solid) to 1 (clear), or -1 for the theme's own (Control Panel ›
    // Desktop & Dock › See-through; shell.json "look.bar", "look.dock",
    // "look.grid"). Only the shell sets them; Glass reads them.
    property real barSee: -1
    property real dockSee: -1
    property real gridSee: -1
    // How see-through windows are (Control Panel › Appearance › See-through
    // windows, 0.9.7; every look since 0.9.14, each its own level: shell.json
    // prefs "look.window.<t.style>", common/windowlevel.h):
    // 0 (solid) to 1, or -1 for the look's own, winOwn. The shell and every
    // app set it (shell Main.qml, common/zirahapp.cpp); Reduce transparency
    // (Accessibility) sets it to 0.
    property real winSee: -1
    // The look's own (t.winOwn): 30% clear in Frosted and Glass, Solid in Gel,
    // the classic looks and Mono. Until 0.9.6 it was the theme's glass as
    // drawn, 45–60% clear, and other windows' words read through on battery.
    readonly property real winOwn: t.winOwn
    // The slider's clear end, the look's own (t.winTop): Glass 70%, Mono 50%, the others 60%
    readonly property real winMost: t.winTop
    // How open the window is as the person chose, clamped to the look's end:
    // Frosted's and Glass's glass, Gel's gradient thinning into gel, the
    // classic looks' striped frames opening like slats, Mono's checker in a
    // 4×4 ordered dither (WindowBackdrop). Panels and pages stay as they are.
    readonly property real winOpen: Math.max(0, Math.min(winMost, winSee < 0 ? winOwn : winSee))
    // How much of the blurred desktop shows through it now: none without blur
    // (Balanced, Basic, and on battery under Auto), and none in Mono, whose
    // holes show its own 1-bit wallpaper. What is open without blur shows the
    // wallpaper, softened (WindowBackdrop), as in USB Maker: so a window never
    // shows other windows' words unless the person asks for it.
    readonly property real winClear: level !== "Full" || t.winKind === "checker" ? 0 : winOpen
    // The share of what is open that is the desktop (the rest, the wallpaper).
    // Glass: of the glass's own clearness, 1 − its tint
    readonly property real winBlend: t.winKind === "glass"
        ? Math.min(1, winClear / Math.max(0.01, 1 - Qt.color(t.winTint).a))
        : (winOpen > 0 ? winClear / winOpen : 0)
    // The theme's dark version (Frosted Night, Glass Midnight, Gel Slate, Unix
    // Classic Night, Gray Classic Charcoal, Mono Inverted: the canvas board
    // "Fuller themes: light and dark"). shell.json "night".
    property bool night: false
    // The picture behind the desktop: a Zirah wallpaper's id ("silk"), a
    // path to the person's own picture, or "" for the theme's drawn pattern.
    property string wallpaper: ""
    readonly property string wallpaperSource: wallpaper === "" ? ""
        : (wallpaper.startsWith("/") ? "file://" + wallpaper : "file:///usr/share/zirah/wallpapers/" + wallpaper + ".webp")
    // How light each look's wallpaper is, as WindowBackdrop shows it
    // softened: its name as above → { top, dark, light }, 0 (black) to 1
    // (white): the middle of its top, where windows' title rows sit, and its
    // darkest and lightest tenth. The shell measures it once for each picture
    // (shell.json "wallpaperLight", common/windowlevel.h); registerAppTypes
    // sets it. Glass's pane and panels are as strong as the words on them need
    // over it (panetint.js). wallTone: the current one's, null when not known
    // (yet), or no picture.
    property var wallLights: ({})
    readonly property var wallTone: toneOf(wallLights, wallpaper)
    function toneOf(lights, name) {
        if (!lights || name === "") return null
        const v = lights[name]
        if (!v) return null
        const ok = x => typeof x === "number" && x >= 0 && x <= 1
        return ok(v.top) && ok(v.dark) && ok(v.light) ? { top: v.top, dark: v.dark, light: v.light } : null
    }
    // Accessibility › Reduce transparency (prefs "a11y.solid"), which also
    // makes the level Basic and windows Solid: Glass's pane is solid enamel
    // then, not glass over the softened wallpaper. Set by registerAppTypes.
    property bool solid: false

    // This program is in a once-locker ("Open it just this once",
    // src/once/CONTRACT.md): TitleBar leaves room for the compositor's chip.
    // Set by registerAppTypes (src/common/zirahapp.cpp).
    property bool once: false
    // Drawn without a graphics card (virtual machines; prepareRendering in
    // src/common/zirahapp.cpp): PathIcon draws on a Canvas, which lists cut off
    // at their edge, as Qt's software drawing doesn't for Shapes. Set by
    // registerAppTypes.
    property bool softwareDrawing: false

    // Tips (HoverTip.qml): the first waits tipWait after the pointer rests;
    // until tipWarmUntil (a moment after one went) the next comes at once.
    // tipHush goes up when a click, a key or the wheel puts every tip away
    // (src/common/tipwatch.h, only while tipsBusy, the tips waiting or shown).
    readonly property int tipWait: 600
    property double tipWarmUntil: 0
    property int tipHush: 0
    property int tipsBusy: 0

    // How long things move, the same few lengths in every app (none with
    // Reduce motion): durFast a press, a hover, a small thing fading; dur
    // something opening, closing or changing place; durSlow a page, a card or
    // a picture arriving. Two for what goes on and on while work is done:
    // durBreath half a breath of a light that pulses, or one turn of a ring;
    // durRun a band's way along a bar. Those ask reduceMotion themselves, as a
    // loop can't have a length of 0. (Drawings that act something out, and a
    // shake for a wrong password, keep their own timing.)
    readonly property int durFast: reduceMotion ? 0 : 120
    readonly property int dur: reduceMotion ? 0 : 180
    readonly property int durSlow: reduceMotion ? 0 : 300
    readonly property int durBreath: 800
    readonly property int durRun: 1400
    readonly property var t: build(name, level, accentOverride, uiFont, monoFont, night, wallTone, solid)
    // A font size in pixels at the person's text size. Small print is drawn
    // larger than it was designed (19 Dec 2026): nothing one reads is under 12,
    // and the smallest labels, in charts and tags, gain a pixel. With Large and
    // Larger text it's as it was: they're above that already.
    function fs(px) {
        const least = px < 12 ? Math.min(12, px * 1.15) : px
        return Math.round(Math.max(px * textScale, least * Math.min(1, textScale)))
    }
    // A window's footer (its status line) in every app: 24 at the usual text
    // size, its words in 12 (0.9.8: it gave the window's row, TitleBar.qml, its
    // room); larger with Large and Larger text
    readonly property real footerHeight: Math.round(fs(12) * 1.4 + 7)
    // Text size names (shell.json "textSize") and their scale
    function scaleFor(size) { return ({ "Small": 0.9, "Large": 1.15, "Larger": 1.3 })[size] || 1.0 }
    // Zirah's own wallpapers, by theme, and what each theme shows until the
    // person chooses (index.json in /usr/share/zirah/wallpapers, see
    // wallpaperindex.h): [{ id, name }] per theme name.
    readonly property var wallpapers: WallpaperIndex.themes
    function defaultWallpaper(themeName) { return WallpaperIndex.defaults[themeName] || "" }
    readonly property var c: contentTokens(t)
    readonly property bool dark: t.dark
    readonly property bool glassy: t.style === "frosted" || t.style === "glass" || t.style === "gel"

    function rgba(r, g, b, a) { return Qt.rgba(r / 255, g / 255, b / 255, a) }

    function build(name, level, accentOverride, uiFont, monoFont, night, wallTone, solid) {
        const frosted = {
            style: "frosted", dark: false, font: "Inter", brandFont: "Sora",
            text: "#0F172A", muted: "#475569", accent: "#2563EB", onAccent: "#FFFFFF",
            wallKind: "blobs", wall: "#E3EBF7", wall2: "#E3EBF7", blobs: ["#3B82F6", "#818CF8", "#38BDF8", "#93C5FD"], blobOp: 0.55,
            barBg: rgba(255, 255, 255, 0.42), barSolid: "#F8FAFC", barBorder: rgba(255, 255, 255, 0.55), barText: "#0F172A", barHeight: 30,
            popBg: rgba(255, 255, 255, 0.84), popSolid: "#FFFFFF", popBorder: rgba(255, 255, 255, 0.7), popRadius: 10,
            cardBg: rgba(255, 255, 255, 0.8), cardBorder: rgba(15, 23, 42, 0.08), divider: rgba(15, 23, 42, 0.1),
            fieldBg: rgba(255, 255, 255, 0.92), fieldBorder: rgba(15, 23, 42, 0.1), fieldText: "#0F172A",
            dockBg: rgba(255, 255, 255, 0.45), dockSolid: "#EEF2F7", dockBorder: rgba(255, 255, 255, 0.7), dockRadius: 16,
            tileRadius: 11, tileBorder: rgba(15, 23, 42, 0.07), tileGloss: false, iconMono: false,
            hover: rgba(15, 23, 42, 0.06), press: rgba(15, 23, 42, 0.12),
            pBg: "", pBg2: "", pText: "#FFFFFF", pBorder: "transparent", pRadius: 6,
            sBg: "#FFFFFF", sBg2: "#FFFFFF", sText: "#0F172A", sBorder: rgba(15, 23, 42, 0.15),
            tOff: rgba(15, 23, 42, 0.06), tOffBorder: "transparent", danger: "#DC2626",
            segBg: rgba(15, 23, 42, 0.07), segBorder: "transparent", segSelBg: "#FFFFFF", segSelText: "#0F172A", segText: "#475569",
            okDot: "#16A34A", warnDot: "#F59E0B", pillBg: "#FEE2E2", pillText: "#991B1B",
            ovBg: rgba(15, 23, 42, 0.28), shadow: rgba(15, 23, 42, 0.16),
            gloss: false, bevel: false, bevelLight: "#FFFFFF", bevelDark: "#888888", hardShadow: false, barGrad: [],
            winRadius: 6
        }
        // Glass (0.9.14, the board in out/glass-0914, option A "Pane"): clear
        // float window glass, green where you see its edge, the interface
        // printed on it as white enamel. Its night version is the same pane,
        // smoked (nightTokens). Until 0.9.13 Glass was a charcoal glass, dark by day.
        const glass = Object.assign({}, frosted, {
            style: "glass", dark: false,
            text: "#0B1A17", muted: "#35504A", accent: "#2563EB", onAccent: "#FFFFFF",
            wall: "#D5ECE6", wall2: "#B9DDD3", blobs: ["#5EB7A0", "#7CC4E4", "#A7DCCB", "#4F9FC4"], blobOp: 0.5,
            barBg: rgba(236, 250, 245, 0.34), barSolid: "#EEF8F5", barBorder: rgba(70, 160, 134, 0.75), barText: "#0B2A24",
            popBg: rgba(244, 252, 249, 0.86), popSolid: "#F4FBF8", popBorder: rgba(40, 130, 108, 0.45), popRadius: 12,
            cardBg: rgba(255, 255, 255, 0.62), cardBorder: rgba(20, 86, 70, 0.2), divider: rgba(11, 26, 23, 0.12),
            fieldBg: rgba(255, 255, 255, 0.8), fieldBorder: rgba(20, 86, 70, 0.3), fieldText: "#0B1A17",
            dockBg: rgba(236, 250, 245, 0.28), dockSolid: "#E8F5F1", dockBorder: rgba(90, 178, 152, 0.8), dockRadius: 18,
            tileBorder: rgba(20, 86, 70, 0.18),
            hover: rgba(11, 26, 23, 0.06), press: rgba(11, 26, 23, 0.12),
            sBg: "#FFFFFF", sBg2: "#EAF5F1", sText: "#0B1A17", sBorder: rgba(20, 86, 70, 0.3),
            tOff: rgba(11, 26, 23, 0.1), segBg: rgba(11, 26, 23, 0.07), segSelBg: "#FFFFFF", segSelText: "#0B1A17", segText: "#35504A",
            okDot: "#16A34A", warnDot: "#D97706",
            ovBg: rgba(8, 30, 26, 0.28), shadow: rgba(10, 50, 44, 0.22), gloss: true, winRadius: 12
        })
        const gel = Object.assign({}, frosted, {
            style: "gel",
            text: "#111827", muted: "#4B5563", accent: "#1E6FE0",
            wallKind: "gradient", wall: "#3D7BE0", wall2: "#0E2F7A", blobs: ["#7FB2FF", "#A5D0FF", "#5B9BFF", "#C9E2FF"], blobOp: 0.35,
            barBg: "#F1F3F6", barSolid: "#EEF1F5", barBorder: "#A9B1BD", barText: "#111827", barGrad: ["#FFFFFF", "#F1F3F6", "#E4E8EE"],
            popBg: rgba(250, 251, 253, 0.97), popSolid: "#FAFBFD", popBorder: "#B9C0CB", popRadius: 8,
            cardBg: "#FFFFFF", cardBorder: "#D5DAE1", divider: "#D5DAE1",
            fieldBg: "#FFFFFF", fieldBorder: "#9AA4B2", fieldText: "#111827",
            dockBg: rgba(255, 255, 255, 0.4), dockSolid: "#C9D6EA", dockBorder: rgba(255, 255, 255, 0.7), dockRadius: 12,
            tileRadius: 14, tileBorder: rgba(0, 0, 0, 0.1), tileGloss: true,
            pBg: "#A8CCFF", pBg2: "#2A6BD8", pText: "#FFFFFF", pBorder: "#2458B8", pRadius: 14,
            sBg: "#FFFFFF", sBg2: "#E1E6ED", sText: "#111827", sBorder: "#9AA4B2",
            tOff: "#E8ECF2", tOffBorder: "#C3CAD4",
            segBg: "#DDE2EA", segBorder: "#B9C0CB", segSelBg: "#4C8DF0", segSelText: "#FFFFFF", segText: "#374151",
            ovBg: rgba(8, 25, 70, 0.4), shadow: rgba(0, 0, 0, 0.35), gloss: true, winRadius: 8
        })
        const unix = Object.assign({}, frosted, {
            style: "unix", font: "IBM Plex Sans",
            text: "#111111", muted: "#2F3440", accent: "#5D6F99", onAccent: "#FFFFFF",
            wallKind: "stripes", wall: "#4E7480", wall2: "#4A6F7B", blobs: [], blobOp: 0,
            barBg: "#B4B8C5", barSolid: "#B4B8C5", barBorder: "#2A2D38", barText: "#111111",
            popBg: "#B4B8C5", popSolid: "#B4B8C5", popBorder: "#2A2D38", popRadius: 0,
            cardBg: "#C3C7D2", cardBorder: "#5E6373", divider: "#5E6373",
            fieldBg: "#D3D6DE", fieldBorder: "#9EA3B2", fieldText: "#111111",
            dockBg: "#B4B8C5", dockSolid: "#B4B8C5", dockBorder: "#2A2D38", dockRadius: 0,
            tileRadius: 0, tileBorder: "#5E6373",
            hover: rgba(0, 0, 0, 0.08), press: rgba(0, 0, 0, 0.16),
            pBg: "#B4B8C5", pBg2: "#B4B8C5", pText: "#111111", pBorder: "#111111", pRadius: 0,
            sBg: "#B4B8C5", sBg2: "#B4B8C5", sText: "#111111", sBorder: "#2A2D38",
            tOff: "#B4B8C5", tOffBorder: "#2A2D38", danger: "#9B2335",
            segBg: "#9EA3B2", segBorder: "#2A2D38", segSelBg: "#B4B8C5", segSelText: "#111111", segText: "#1F2330",
            okDot: "#2F7D32", warnDot: "#C27C0E", pillBg: "#9B2335", pillText: "#FFFFFF",
            ovBg: rgba(20, 30, 40, 0.45), shadow: rgba(0, 0, 0, 0.35),
            bevel: true, bevelLight: "#E6E8EE", bevelDark: "#5E6373", hardShadow: true, winRadius: 0
        })
        const gray = Object.assign({}, frosted, {
            style: "gray", font: "Chivo",
            text: "#000000", muted: "#3A3A3A", accent: "#4A4AC4",
            wallKind: "stripes", wall: "#7B80C9", wall2: "#7277C0", blobs: [], blobOp: 0,
            barBg: "#E3E3E3", barSolid: "#E3E3E3", barBorder: "#000000", barText: "#000000",
            popBg: "#E3E3E3", popSolid: "#E3E3E3", popBorder: "#000000", popRadius: 0,
            cardBg: "#EEEEEE", cardBorder: "#888888", divider: "#999999",
            fieldBg: "#FFFFFF", fieldBorder: "#000000", fieldText: "#000000",
            dockBg: "#DDDDDD", dockSolid: "#DDDDDD", dockBorder: "#000000", dockRadius: 0,
            tileRadius: 2, tileBorder: "#888888",
            hover: rgba(0, 0, 0, 0.08), press: rgba(0, 0, 0, 0.16),
            pBg: "#F4F4F4", pBg2: "#CFCFCF", pText: "#000000", pBorder: "#000000", pRadius: 4,
            sBg: "#F4F4F4", sBg2: "#CFCFCF", sText: "#000000", sBorder: "#000000",
            tOff: "#D0D0D0", tOffBorder: "#888888",
            segBg: "#C8C8C8", segBorder: "#888888", segSelBg: "#4A4AC4", segSelText: "#FFFFFF", segText: "#000000",
            okDot: "#1E7B1E", warnDot: "#C27C0E",
            ovBg: rgba(30, 30, 60, 0.4), shadow: rgba(0, 0, 0, 0.3),
            bevel: true, bevelLight: "#FFFFFF", bevelDark: "#888888", hardShadow: true, winRadius: 0
        })
        const mono = Object.assign({}, frosted, {
            style: "mono", font: "Atkinson Hyperlegible",   // (0.9.6: made for easy reading; Pixelify Sans before)
            text: "#000000", muted: "#000000", accent: "#000000", onAccent: "#FFFFFF",
            wallKind: "checker", wall: "#000000", wall2: "#FFFFFF", blobs: [], blobOp: 0,
            barBg: "#FFFFFF", barSolid: "#FFFFFF", barBorder: "#000000", barText: "#000000",
            popBg: "#FFFFFF", popSolid: "#FFFFFF", popBorder: "#000000", popRadius: 0,
            cardBg: "#FFFFFF", cardBorder: "#000000", divider: "#000000",
            fieldBg: "#FFFFFF", fieldBorder: "#000000", fieldText: "#000000",
            dockBg: "#FFFFFF", dockSolid: "#FFFFFF", dockBorder: "#000000", dockRadius: 0,
            tileRadius: 0, tileBorder: "#000000", iconMono: true,
            hover: rgba(0, 0, 0, 0.1), press: rgba(0, 0, 0, 0.22),
            pBg: "#FFFFFF", pBg2: "#FFFFFF", pText: "#000000", pBorder: "#000000", pRadius: 8,
            sBg: "#FFFFFF", sBg2: "#FFFFFF", sText: "#000000", sBorder: "#000000",
            tOff: "#FFFFFF", tOffBorder: "#000000", danger: "#000000",
            segBg: "#FFFFFF", segBorder: "#000000", segSelBg: "#000000", segSelText: "#FFFFFF", segText: "#000000",
            okDot: "#000000", warnDot: "#000000", pillBg: "#000000", pillText: "#FFFFFF",
            ovBg: rgba(0, 0, 0, 0.35), shadow: "#000000", hardShadow: true, winRadius: 0
        })
        const all = { "Frosted": frosted, "Glass": glass, "Gel": gel, "Unix Classic": unix, "Gray Classic": gray, "Mono": mono }
        const t = Object.assign({}, all[name] || frosted, appTokens(name))
        t.night = night === true
        if (t.night) Object.assign(t, nightTokens(name))
        if (name === "Frosted" && accentOverride !== "") t.accent = accentOverride
        // The accent for words and thin signs on the theme's own panels: on
        // Frosted Night's navy the chosen colour is too dark to read
        t.accentInk = name === "Frosted" && t.night ? Qt.tint(t.accent, rgba(255, 255, 255, 0.38)) : t.accent
        // Each theme's monospaced type (Terminal, Notes' monospaced mode, code)
        t.monoFont = ({ "Gel": "DejaVu Sans Mono", "Unix Classic": "IBM 3270", "Gray Classic": "DejaVu Sans Mono",
                        "Mono": "Terminus (TTF)" })[name] || "JetBrains Mono"
        t.themeFont = t.font
        t.themeMonoFont = t.monoFont
        if (uiFont) t.font = uiFont
        if (monoFont) t.monoFont = monoFont
        if (t.pBg === "") { t.pBg = t.accent; t.pBg2 = t.accent }
        // Selection colours that follow the accent (the design's accent + 1F).
        if (t.selBg === "") t.selBg = Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, 0.12)
        if (t.selIcon === "") t.selIcon = t.accent
        if (t.cSelBg === "") t.cSelBg = Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, 0.14)
        // The see-through colours as designed, before Basic makes them solid:
        // the floating panels keep them, as they sit on the window's own
        // backdrop (WindowBackdrop: the softened wallpaper, and as much of the
        // blurred desktop as Theme.winClear lets through)
        t.winTint = t.winBg; t.sideTint = t.sideBg; t.cTint = t.cBg
        // Glass (0.9.14): the words on the pane (the title row's, a path) and
        // on the panels over it (the sidebar's, the content's) read at 4.5:1
        // or more on any wallpaper. The paint is as drawn over a light
        // wallpaper and stronger over a dark one (at night, over a light one),
        // as strong as the weakest words on it need (panetint.js): the pane's
        // over the middle of the wallpaper's top, where title rows sit, the
        // panels' over the pane where the wallpaper is darkest (at night,
        // lightest). With Reduce transparency the pane is solid enamel, the
        // wallpaper unseen.
        if (t.style === "glass") {
            if (solid) t.winTint = t.winSolid
            else if (wallTone) {
                const rgba4 = colour => { const q = Qt.color(colour); return [q.r, q.g, q.b, q.a] }
                const alpha = (colour, a) => { const q = Qt.color(colour); return Qt.rgba(q.r, q.g, q.b, a) }
                const pane = rgba4(t.winBg)
                t.winTint = alpha(t.winBg, PaneTint.alpha(pane, [rgba4(t.winText), rgba4(t.winMuted)], wallTone.top))
                const under = PaneTint.over(pane, Qt.color(t.winTint).a, t.night ? wallTone.light : wallTone.dark)
                t.sideTint = alpha(t.sideBg, PaneTint.alpha(rgba4(t.sideBg), [rgba4(t.sideText), rgba4(t.sideMuted)], under))
                t.cTint = alpha(t.cBg, PaneTint.alpha(rgba4(t.cBg), [rgba4(t.cText), rgba4(t.cMuted)], under))
            }
        }
        if (level === "Basic") {
            // No translucency without a GPU: the compositor would have to blur.
            t.barBg = t.barSolid; t.popBg = t.popSolid; t.dockBg = t.dockSolid
            t.winBg = t.winSolid; t.sideBg = t.sideSolid
            if (Qt.color(t.cBg).a < 1) t.cBg = t.cSolid
        }
        return t
    }

    // Tokens for app windows (Files and the other Zirah apps), from the
    // design's window markup: sidebar, toolbar, content, selection, file
    // icons and the window buttons (which match the frames Wayfire draws).
    function appTokens(name) {
        const base = {
            appRadius: 6, winOutline: rgba(15, 23, 42, 0.16), appDrawsOutline: true,
            sideBg: rgba(248, 250, 252, 0.8), sideSolid: "#F1F5F9", sideGrad: [], sideGloss: false,
            sideText: "#0F172A", sideMuted: "#475569", sideBorder: rgba(15, 23, 42, 0.08), sideBorderWidth: 1, sideHover: rgba(15, 23, 42, 0.08),
            toolBg: "#FFFFFF", toolGrad: [], toolText: "#0F172A", toolMuted: "#64748B", toolBorder: rgba(15, 23, 42, 0.08),
            toolInputBg: rgba(15, 23, 42, 0.05), toolInputBorder: "transparent", toolInputInset: false, toolInputText: "#0F172A",
            stripeA: "", stripeB: "",
            cBg: rgba(255, 255, 255, 0.95), cText: "#0F172A", cMuted: "#475569", cHover: rgba(15, 23, 42, 0.06),
            selBg: "", selGrad: [], selText: "#0F172A", selIcon: "", cSelBg: "", cSelText: "#0F172A",
            folderC1: "#60A5FA", folderC2: "#93C5FD", folderStroke: "transparent", docStroke: "#94A3B8",
            imageC1: "#BAE6FD", imageC2: "#0284C7", imageStroke: "transparent", sunFill: "#FDE68A", pkgC1: "#FDE68A", pkgC2: "#B45309",
            wbSize: 18, wbShape: "circle", wbRadius: 0, wbKind: "solid", wbFill: ["#CBD5E1"], wbFillOff: ["#E2E8F0"],
            wbBorder: "", wbBorderOff: "", wbBevel: false, wbGloss: false, wbGlyph: "#334155", wbGlyphOff: "#94A3B8", wbGap: 10,
            // The window as USB Maker draws it: the theme's backdrop (frosted
            // glass the compositor blurs, a gradient or the theme's pattern),
            // with the sidebar and the content floating on it as panels.
            // winKind: glass (translucent), gradient, stripes, checker.
            winKind: "glass", winBg: rgba(236, 241, 248, 0.4), winSolid: "#E6ECF5", winGrad: [], winText: "#0F172A", winMuted: "#475569",
            titleClear: true,                       // the title bar is the backdrop, not a bar
            panelGap: 10, panelRadius: 14, panelBorder: rgba(255, 255, 255, 0.85), panelShadow: rgba(15, 23, 42, 0.10), panelBevel: false,
            cSolid: "#FFFFFF",
            // See-through windows (Theme.winMost, winOwn): the slider's clear end and the look's own
            winTop: 0.6, winOwn: 0.3,
            // Glass's pane (WindowBackdrop, Panel): the window's edge, lit from
            // above (top, upper side, lower side, bottom), the polished line
            // inside it, the panels' own edges (light, middle, dark), the sky
            // reflected on the face, under the words (three strengths), and a
            // halo for the words written straight on the glass (TitleBar)
            paneEdge: [], paneEdgeWidth: 0, panePolish: "transparent", panelEdge: [], sheen: [], titleHalo: "transparent"
        }
        const over = {
            "Glass": {
                appRadius: 12, winOutline: rgba(14, 70, 58, 0.55),
                sideBg: rgba(244, 252, 249, 0.5), sideSolid: "#EEF8F4",
                sideText: "#0B1A17", sideMuted: "#35504A", sideBorder: rgba(20, 86, 70, 0.42), sideHover: rgba(11, 26, 23, 0.06),
                toolBg: rgba(255, 255, 255, 0.3), toolText: "#0B2A24", toolMuted: "#35504A", toolBorder: rgba(20, 86, 70, 0.25),
                toolInputBg: rgba(255, 255, 255, 0.58), toolInputBorder: rgba(40, 130, 108, 0.35), toolInputText: "#0B1A17",
                cBg: rgba(247, 253, 251, 0.66), cSolid: "#F7FCFA", cText: "#0B1A17", cMuted: "#35504A", cHover: rgba(11, 26, 23, 0.05),
                selBg: rgba(37, 99, 235, 0.15), selText: "#0B1A17", selIcon: "#2563EB", cSelBg: rgba(37, 99, 235, 0.13), cSelText: "#0B1A17",
                folderC1: "#5B9BF0", folderC2: "#9CC7FF",
                winBg: rgba(230, 247, 241, 0.13), winSolid: "#DCEFEA", winText: "#0B2A24", winMuted: "#35504A",
                panelGap: 14, panelRadius: 12, panelBorder: rgba(20, 86, 70, 0.42), panelShadow: rgba(20, 70, 60, 0.14),
                wbSize: 18, wbShape: "circle", wbKind: "radial", wbFill: ["#FFFFFF", rgba(228, 246, 240, 0.95), rgba(160, 210, 196, 0.95)],
                wbFillOff: [rgba(255, 255, 255, 0.7), rgba(228, 246, 240, 0.6), rgba(190, 222, 212, 0.6)],
                wbBorder: rgba(24, 100, 82, 0.5), wbBorderOff: rgba(24, 100, 82, 0.3), wbGloss: true, wbGlyph: "#123A32", wbGlyphOff: "#5E7A73",
                winTop: 0.7,
                paneEdge: ["#E2FDF4", rgba(128, 204, 180, 0.96), rgba(64, 152, 126, 0.96), "#1C6854"], paneEdgeWidth: 5,
                panePolish: rgba(255, 255, 255, 0.8),
                panelEdge: ["#ECFFF8", rgba(120, 200, 176, 0.9), rgba(52, 138, 114, 0.9)],
                sheen: [0.4, 0.12, 0.2], titleHalo: rgba(255, 255, 255, 0.6)
            },
            "Gel": {
                appRadius: 8, winOutline: rgba(0, 0, 0, 0.25), winOwn: 0,
                winKind: "gradient", winGrad: ["#4A86E4", "#2357BD"], winSolid: "#3D7BE0", winText: "#FFFFFF", winMuted: rgba(255, 255, 255, 0.8),
                panelRadius: 10, panelBorder: "#8FA6CC", panelShadow: rgba(0, 0, 0, 0.28), cBg: "#FFFFFF",
                sideGrad: ["#E9EEF5", "#DCE3EC"], sideBg: "#E3E9F1", sideSolid: "#E3E9F1",
                sideText: "#111827", sideMuted: "#4B5563", sideBorder: "#B9C0CB",
                toolGrad: ["#F7F8FA", "#E3E7ED"], toolText: "#111827", toolMuted: "#5B6472", toolBorder: "#B9C0CB",
                toolInputBg: "#FFFFFF", toolInputBorder: "#9AA4B2", toolInputText: "#111827",
                cText: "#111827", cMuted: "#4B5563",
                selBg: "#2F72DA", selGrad: ["#6AA4F0", "#2F72DA"], selText: "#FFFFFF", selIcon: "#FFFFFF",
                cSelBg: "#2F72DA", cSelText: "#FFFFFF",
                folderC1: "#5AA0F2", folderC2: "#9CCBFF",
                wbSize: 18, wbShape: "circle", wbKind: "radial", wbFill: ["#DCEBFF", "#6FA5EE", "#1E5FC9"], wbFillOff: ["#F3F4F6", "#D1D5DB", "#9CA3AF"],
                wbBorder: "#1A4E9E", wbBorderOff: "#7B8494", wbGloss: true, wbGlyph: "#0B2E66", wbGlyphOff: "#4B5563"
            },
            "Unix Classic": {
                appRadius: 0, winOutline: "#2A2D38", appDrawsOutline: false, winOwn: 0,
                winKind: "stripes", winGrad: ["#4E7480", "#4A6F7B"], winSolid: "#4E7480", titleClear: false,
                panelGap: 8, panelRadius: 0, panelBorder: "#2A2D38", panelShadow: "transparent", panelBevel: true, cSolid: "#D3D6DE",
                sideBg: "#B4B8C5", sideSolid: "#B4B8C5", sideText: "#111111", sideMuted: "#2F3440", sideBorder: "#5E6373", sideBorderWidth: 2, sideHover: rgba(0, 0, 0, 0.08),
                toolBg: "#5D6F99", toolText: "#FFFFFF", toolMuted: rgba(255, 255, 255, 0.82), toolBorder: "#2A2D38",
                toolInputBg: "#D3D6DE", toolInputBorder: "#9EA3B2", toolInputInset: true, toolInputText: "#111111",
                cBg: "#D3D6DE", cText: "#111111", cMuted: "#2F3440", cHover: rgba(0, 0, 0, 0.08),
                selBg: "#5D6F99", selText: "#FFFFFF", selIcon: "#FFFFFF", cSelBg: "#5D6F99", cSelText: "#FFFFFF",
                folderC1: "#7F8CB0", folderC2: "#A3AECB", folderStroke: "#2A2D38", docStroke: "#2A2D38", imageStroke: "#2A2D38",
                wbSize: 20, wbShape: "square", wbFill: ["#B4B8C5"], wbFillOff: ["#B4B8C5"], wbBorder: "#2A2D38", wbBorderOff: "#2A2D38",
                wbBevel: true, wbGlyph: "#111111", wbGlyphOff: "#2F3440", wbGap: 8
            },
            "Gray Classic": {
                appRadius: 0, winOutline: "#000000", appDrawsOutline: false, winOwn: 0,
                winKind: "stripes", winGrad: ["#7B80C9", "#7277C0"], winSolid: "#7B80C9", titleClear: false,
                panelGap: 8, panelRadius: 0, panelBorder: "#000000", panelShadow: rgba(0, 0, 0, 0.3), panelBevel: true,
                sideBg: "#DDDDDD", sideSolid: "#DDDDDD", sideText: "#000000", sideMuted: "#3A3A3A", sideBorder: "#888888", sideHover: rgba(0, 0, 0, 0.08),
                toolBg: "#E4E4E4", toolText: "#000000", toolMuted: "#555555", toolBorder: "#000000",
                toolInputBg: "#FFFFFF", toolInputBorder: "#000000", toolInputText: "#000000",
                stripeA: "#E4E4E4", stripeB: "#A8A8A8",
                cBg: "#FFFFFF", cText: "#000000", cMuted: "#3A3A3A", cHover: rgba(0, 0, 0, 0.08),
                selBg: "#4A4AC4", selText: "#FFFFFF", selIcon: "#FFFFFF", cSelBg: "#4A4AC4", cSelText: "#FFFFFF",
                folderC1: "#9DA6E0", folderC2: "#C3C8F0", folderStroke: "#000000", docStroke: "#000000", imageStroke: "#000000",
                wbSize: 18, wbShape: "square", wbKind: "diagonal", wbFill: ["#FFFFFF", "#BBBBBB"], wbFillOff: ["#E4E4E4"],
                wbBorder: "#000000", wbBorderOff: "#A8A8A8", wbGlyph: "#000000", wbGlyphOff: "#A8A8A8", wbGap: 8
            },
            "Mono": {
                appRadius: 0, winOutline: "#000000", appDrawsOutline: false, winOwn: 0, winTop: 0.5,
                winKind: "checker", winGrad: ["#FFFFFF", "#000000"], winSolid: "#FFFFFF", titleClear: false,
                panelGap: 8, panelRadius: 0, panelBorder: "#000000", panelShadow: "#000000",
                sideBg: "#FFFFFF", sideSolid: "#FFFFFF", sideText: "#000000", sideMuted: "#000000", sideBorder: "#000000", sideHover: "#D4D4D4",
                toolBg: "#FFFFFF", toolText: "#000000", toolMuted: "#000000", toolBorder: "#000000",
                toolInputBg: "#FFFFFF", toolInputBorder: "#000000", toolInputText: "#000000",
                stripeA: "#FFFFFF", stripeB: "#000000",
                cBg: "#FFFFFF", cText: "#000000", cMuted: "#000000", cHover: "#D4D4D4",
                selBg: "#000000", selText: "#FFFFFF", selIcon: "#FFFFFF", cSelBg: "#000000", cSelText: "#FFFFFF",
                folderC1: "#FFFFFF", folderC2: "#FFFFFF", folderStroke: "#000000", docStroke: "#000000",
                imageC1: "#FFFFFF", imageC2: "#000000", imageStroke: "#000000", sunFill: "#FFFFFF", pkgC1: "#FFFFFF", pkgC2: "#000000",
                wbSize: 18, wbShape: "square", wbFill: ["#FFFFFF"], wbFillOff: ["#FFFFFF"], wbBorder: "#000000", wbBorderOff: "#000000",
                wbGlyph: "#000000", wbGlyphOff: "#000000", wbGap: 8
            }
        }
        return Object.assign(base, over[name] || {})
    }

    // Tokens for the page inside an app window (Control Panel, Task Manager,
    // Console, Disk Usage): cards, rows, fields, switches and segments on the
    // window's content colour. Glass's content is white, so its cards and
    // controls use light-page colours instead of the shell's dark glass.
    function contentTokens(t) {
        // (Glass's content was white until it turned charcoal, and white again as a
        // pane in 0.9.14; it follows its own tokens)
        const glass = false
        const sq = t.appRadius === 0
        return {
            bg: t.cBg, text: t.cText, muted: t.cMuted, hover: glass ? rgba(15, 23, 42, 0.06) : t.cHover,
            selBg: t.cSelBg, selText: t.cSelText,
            card: glass ? "#F8FAFC" : t.cardBg, cardBorder: glass ? rgba(15, 23, 42, 0.1) : t.cardBorder,
            divider: glass ? rgba(15, 23, 42, 0.1) : t.divider,
            segBg: glass ? rgba(15, 23, 42, 0.07) : t.segBg, segBorder: glass ? "transparent" : t.segBorder,
            segSelBg: glass ? "#FFFFFF" : t.segSelBg, segSelText: glass ? "#0F172A" : t.segSelText,
            segText: glass ? "#475569" : t.segText,
            tOff: glass ? rgba(15, 23, 42, 0.12) : t.tOff, tOffBorder: glass ? "transparent" : t.tOffBorder,
            sBg: glass ? "#FFFFFF" : t.sBg, sBg2: glass ? "#F1F5F9" : t.sBg2, sText: glass ? "#0F172A" : t.sText,
            sBorder: glass ? rgba(15, 23, 42, 0.2) : t.sBorder,
            fieldBg: glass ? "#FFFFFF" : t.fieldBg, fieldBorder: glass ? rgba(15, 23, 42, 0.18) : t.fieldBorder,
            fieldText: glass ? "#0F172A" : t.fieldText,
            ok: glass ? "#16A34A" : t.okDot, warn: glass ? "#D97706" : t.warnDot, bad: t.danger,
            accent: glass ? "#2563EB" : t.accent,
            radius: sq ? 0 : 10, itemRadius: sq ? 0 : 7, fieldRadius: sq ? 0 : 6, segRadius: sq ? 0 : 7,
            chipRadius: sq ? 0 : 10, square: sq,
            mono: t.style === "mono"
        }
    }

    // Each theme's dark version: the canvas board's night colours, laid over
    // the light theme's tokens (shapes, bevels and fonts stay)
    function nightTokens(name) {
        const w = (a) => rgba(255, 255, 255, a)
        const k = (a) => rgba(0, 0, 0, a)
        // The floating frame at night: a dark backdrop, faint panel edges
        const shared = { dark: true, hover: w(0.08), press: w(0.16), ovBg: k(0.5), shadow: k(0.5),
                         winBg: rgba(10, 12, 16, 0.5), winSolid: "#0E1116", winText: "#E2E8F0", winMuted: "#94A3B8",
                         panelBorder: w(0.1), panelShadow: k(0.4) }
        const n = {
            "Frosted": {
                text: "#E2E8F0", muted: "#94A3B8", accent: "#60A5FA", onAccent: "#0B1220",
                wall: "#0B1220", wall2: "#0B1220", blobs: ["#1D4ED8", "#4338CA", "#0E7490", "#1E3A8A"], blobOp: 0.55,
                barBg: rgba(17, 24, 39, 0.62), barSolid: "#111827", barBorder: w(0.08), barText: "#E2E8F0",
                popBg: rgba(17, 24, 39, 0.9), popSolid: "#111827", popBorder: w(0.12),
                cardBg: w(0.05), cardBorder: w(0.08), divider: w(0.12),
                fieldBg: "#0B1220", fieldBorder: w(0.16), fieldText: "#E2E8F0",
                dockBg: rgba(17, 24, 39, 0.55), dockSolid: "#111827", dockBorder: w(0.12), tileBorder: w(0.1),
                sBg: "#1E293B", sBg2: "#1E293B", sText: "#E2E8F0", sBorder: w(0.16), tOff: w(0.14), danger: "#EF4444",
                segBg: w(0.08), segSelBg: "#334155", segSelText: "#FFFFFF", segText: "#CBD5E1",
                okDot: "#4ADE80", warnDot: "#FBBF24", pillBg: rgba(239, 68, 68, 0.25), pillText: "#FECACA",
                winOutline: w(0.12), sideBg: rgba(15, 23, 42, 0.86), sideSolid: "#0F172A", sideText: "#E2E8F0", sideMuted: "#94A3B8",
                sideBorder: w(0.08), sideHover: w(0.08), toolBg: "#111827", toolText: "#E2E8F0", toolMuted: "#94A3B8", toolBorder: w(0.08),
                toolInputBg: w(0.06), toolInputText: "#E2E8F0", cBg: "#0B1220", cText: "#E2E8F0", cMuted: "#94A3B8", cHover: w(0.06),
                selText: "#E2E8F0", cSelText: "#E2E8F0", docStroke: "#64748B", imageC1: "#1E3A5F",
                wbFill: ["#475569"], wbFillOff: ["#334155"], wbGlyph: "#E2E8F0", wbGlyphOff: "#64748B"
            },
            // Glass Midnight: the same pane, smoked, with a deep sea-green edge and
            // near-black enamel (0.9.14; a charcoal glass until 0.9.13)
            "Glass": {
                text: "#EEF7F4", muted: rgba(230, 244, 240, 0.74), accent: "#60A5FA", onAccent: "#0B1220",
                wall: "#0A1413", wall2: "#081110", blobs: ["#134E44", "#0F3B4A", "#1E5F55", "#0B2A2E"], blobOp: 0.6,
                barBg: rgba(10, 18, 16, 0.5), barSolid: "#0E1816", barBorder: rgba(100, 190, 164, 0.6), barText: "#EEF7F4",
                popBg: rgba(12, 20, 19, 0.88), popSolid: "#0E1816", popBorder: rgba(100, 190, 164, 0.35),
                cardBg: w(0.06), cardBorder: rgba(120, 200, 176, 0.2), divider: w(0.12),
                fieldBg: w(0.08), fieldBorder: rgba(120, 200, 176, 0.35), fieldText: "#EEF7F4",
                dockBg: rgba(10, 18, 16, 0.42), dockSolid: "#0E1816", dockBorder: rgba(80, 166, 140, 0.6), tileBorder: w(0.14),
                sBg: w(0.1), sBg2: w(0.06), sText: "#EEF7F4", sBorder: rgba(120, 200, 176, 0.35), tOff: w(0.14), danger: "#F87171",
                segBg: w(0.08), segSelBg: rgba(255, 255, 255, 0.88), segSelText: "#0B1A17", segText: rgba(238, 247, 244, 0.85),
                okDot: "#4ADE80", warnDot: "#FBBF24", pillBg: rgba(239, 68, 68, 0.25), pillText: "#FFFFFF",
                winOutline: rgba(0, 16, 12, 0.7),
                sideBg: rgba(14, 24, 22, 0.7), sideSolid: "#0E1816", sideText: "#EEF7F4", sideMuted: rgba(230, 244, 240, 0.74),
                sideBorder: rgba(0, 20, 16, 0.55), sideHover: w(0.08),
                toolBg: w(0.04), toolText: "#EEF7F4", toolMuted: rgba(230, 244, 240, 0.7), toolBorder: w(0.1),
                toolInputBg: w(0.08), toolInputBorder: rgba(120, 200, 176, 0.35), toolInputText: "#EEF7F4",
                cBg: rgba(10, 18, 17, 0.8), cSolid: "#0B1312", cText: "#EEF7F4", cMuted: rgba(230, 244, 240, 0.72), cHover: w(0.06),
                selBg: rgba(96, 165, 250, 0.24), selText: "#FFFFFF", selIcon: "#FFFFFF", cSelBg: rgba(96, 165, 250, 0.22), cSelText: "#FFFFFF",
                folderC1: "#3C7FDB", folderC2: "#6AA6F5", docStroke: "#7D8A94", imageC1: "#1E3A3A",
                // (the words on the pane muted as the look's others are, 74%: they were 60%
                // until 0.9.13, under 4.5:1 over a light wallpaper however smoked the pane)
                winBg: rgba(10, 20, 18, 0.43), winSolid: "#0C1614", winText: "#EEF7F4", winMuted: rgba(230, 244, 240, 0.74),
                panelBorder: rgba(0, 20, 16, 0.55), panelShadow: k(0.3),
                // Beads dimmer than drawn on the board, so their light signs read at night
                wbFill: [rgba(255, 255, 255, 0.3), rgba(120, 190, 170, 0.14), rgba(40, 100, 86, 0.26)],
                wbFillOff: [w(0.3), w(0.08), w(0.06)], wbBorder: rgba(140, 210, 190, 0.6), wbBorderOff: w(0.2),
                wbGlyph: "#EAF6F2", wbGlyphOff: w(0.5), wbGlossAlpha: 0.2,
                paneEdge: [rgba(170, 236, 212, 0.92), rgba(84, 172, 146, 0.82), rgba(38, 114, 94, 0.86), rgba(16, 74, 60, 0.95)],
                panePolish: w(0.16),
                panelEdge: [rgba(150, 222, 198, 0.7), rgba(50, 130, 108, 0.6), rgba(20, 80, 64, 0.8)],
                sheen: [0.12, 0.04, 0.06], titleHalo: rgba(0, 12, 10, 0.55)
            },
            "Gel": {
                text: "#E5E7EB", muted: "#9CA3AF", accent: "#4C8DF0",
                wall: "#1F2937", wall2: "#0B1020", blobs: ["#1E3A8A", "#1F2937", "#111827", "#312E81"], blobOp: 0.3,
                barBg: "#2B313B", barSolid: "#2B313B", barBorder: "#0B0F16", barText: "#E5E7EB", barGrad: ["#3A414C", "#2B313B", "#262C35"],
                popBg: rgba(38, 44, 53, 0.97), popSolid: "#262C35", popBorder: "#0B0F16",
                cardBg: "#20262E", cardBorder: "#3A414C", divider: "#3A414C",
                fieldBg: "#1A1F27", fieldBorder: "#4B5563", fieldText: "#E5E7EB",
                dockBg: rgba(38, 44, 53, 0.6), dockSolid: "#262C35", dockBorder: w(0.12), tileBorder: w(0.12),
                sBg: "#374151", sBg2: "#2B313B", sText: "#F3F4F6", sBorder: "#0B0F16",
                tOff: "#2B313B", tOffBorder: "#4B5563", segBg: "#20262E", segBorder: "#0B0F16", segText: "#D1D5DB",
                okDot: "#4ADE80", warnDot: "#FBBF24",
                winOutline: k(0.6), sideGrad: ["#262C35", "#20262E"], sideBg: "#20262E", sideSolid: "#20262E",
                sideText: "#E5E7EB", sideMuted: "#9CA3AF", sideBorder: "#0B0F16", sideHover: w(0.08),
                toolGrad: ["#3A414C", "#262C35"], toolText: "#E5E7EB", toolMuted: "#9CA3AF", toolBorder: "#0B0F16",
                toolInputBg: "#1A1F27", toolInputBorder: "#4B5563", toolInputText: "#E5E7EB",
                cBg: "#1A1F27", cText: "#E5E7EB", cMuted: "#9CA3AF", cHover: w(0.06), docStroke: "#6B7280", imageC1: "#1E3A5F",
                wbFillOff: ["#4B5563", "#374151", "#1F2937"], wbBorderOff: "#0B0F16", wbGlyphOff: "#9CA3AF"
            },
            "Unix Classic": {
                text: "#E6E8EE", muted: "#AEB4C2", accent: "#8FA3D6",
                wall: "#1E3036", wall2: "#1B2C32",
                barBg: "#3A3F4B", barSolid: "#3A3F4B", barBorder: "#0E1014", barText: "#E6E8EE",
                popBg: "#3A3F4B", popSolid: "#3A3F4B", popBorder: "#0E1014",
                cardBg: "#343946", cardBorder: "#15171C", divider: "#15171C",
                fieldBg: "#2A2F3A", fieldBorder: "#5A6070", fieldText: "#E6E8EE",
                dockBg: "#3A3F4B", dockSolid: "#3A3F4B", dockBorder: "#0E1014", tileBorder: "#15171C",
                pBg: "#3A3F4B", pBg2: "#3A3F4B", pText: "#E6E8EE", pBorder: "#E6E8EE",
                sBg: "#3A3F4B", sBg2: "#3A3F4B", sText: "#E6E8EE", sBorder: "#0E1014",
                tOff: "#3A3F4B", tOffBorder: "#0E1014", danger: "#E05D6F",
                segBg: "#2A2F3A", segBorder: "#0E1014", segSelBg: "#3A3F4B", segSelText: "#E6E8EE", segText: "#AEB4C2",
                okDot: "#6FBF73", warnDot: "#E0A84A", pillBg: "#9B2335", pillText: "#FFFFFF",
                bevelLight: "#5A6070", bevelDark: "#15171C",
                winOutline: "#0E1014", sideBg: "#3A3F4B", sideSolid: "#3A3F4B", sideText: "#E6E8EE", sideMuted: "#AEB4C2", sideBorder: "#15171C",
                toolBg: "#2F4A6B", toolText: "#FFFFFF", toolBorder: "#0E1014",
                toolInputBg: "#2A2F3A", toolInputBorder: "#5A6070", toolInputText: "#E6E8EE",
                cBg: "#2A2F3A", cText: "#E6E8EE", cMuted: "#AEB4C2",
                folderC1: "#5D6F99", folderC2: "#7F8CB0", folderStroke: "#0E1014", docStroke: "#AEB4C2", imageStroke: "#0E1014",
                wbFill: ["#3A3F4B"], wbFillOff: ["#3A3F4B"], wbBorder: "#0E1014", wbBorderOff: "#0E1014", wbGlyph: "#E6E8EE", wbGlyphOff: "#AEB4C2"
            },
            "Gray Classic": {
                text: "#F2F2F2", muted: "#BDBDBD", accent: "#7C7CF0",
                wall: "#2E2F4A", wall2: "#2A2B45",
                barBg: "#3A3A3A", barSolid: "#3A3A3A", barBorder: "#000000", barText: "#F2F2F2",
                popBg: "#3A3A3A", popSolid: "#3A3A3A", popBorder: "#000000",
                cardBg: "#2A2A2A", cardBorder: "#5A5A5A", divider: "#5A5A5A",
                fieldBg: "#1E1E1E", fieldBorder: "#000000", fieldText: "#F2F2F2",
                dockBg: "#333333", dockSolid: "#333333", dockBorder: "#000000", tileBorder: "#5A5A5A",
                pBg: "#5A5A5A", pBg2: "#3A3A3A", pText: "#FFFFFF", pBorder: "#000000",
                sBg: "#555555", sBg2: "#3A3A3A", sText: "#F2F2F2", sBorder: "#000000",
                tOff: "#2A2A2A", tOffBorder: "#5A5A5A", danger: "#FF5A5A",
                segBg: "#2A2A2A", segBorder: "#5A5A5A", segSelBg: "#7C7CF0", segSelText: "#FFFFFF", segText: "#F2F2F2",
                okDot: "#4CAF50", warnDot: "#E0A84A", bevelLight: "#5A5A5A", bevelDark: "#1A1A1A",
                winOutline: "#000000", sideBg: "#333333", sideSolid: "#333333", sideText: "#F2F2F2", sideMuted: "#BDBDBD", sideBorder: "#000000",
                toolBg: "#444444", toolText: "#F2F2F2", toolMuted: "#BDBDBD", toolBorder: "#000000",
                toolInputBg: "#1E1E1E", toolInputBorder: "#000000", toolInputText: "#F2F2F2",
                stripeA: "#444444", stripeB: "#2A2A2A",
                cBg: "#1E1E1E", cText: "#F2F2F2", cMuted: "#BDBDBD",
                selBg: "#7C7CF0", cSelBg: "#7C7CF0", folderStroke: "#000000", docStroke: "#BDBDBD", imageStroke: "#000000",
                wbFill: ["#6A6A6A", "#3A3A3A"], wbFillOff: ["#3A3A3A"], wbBorder: "#000000", wbBorderOff: "#5A5A5A", wbGlyph: "#F2F2F2", wbGlyphOff: "#8A8A8A"
            },
            "Mono": {
                text: "#FFFFFF", muted: "#FFFFFF", accent: "#FFFFFF", onAccent: "#000000",
                wall: "#FFFFFF", wall2: "#000000",
                barBg: "#000000", barSolid: "#000000", barBorder: "#FFFFFF", barText: "#FFFFFF",
                popBg: "#000000", popSolid: "#000000", popBorder: "#FFFFFF",
                cardBg: "#000000", cardBorder: "#FFFFFF", divider: "#FFFFFF",
                fieldBg: "#000000", fieldBorder: "#FFFFFF", fieldText: "#FFFFFF",
                dockBg: "#000000", dockSolid: "#000000", dockBorder: "#FFFFFF", tileBorder: "#FFFFFF",
                hover: w(0.2), press: w(0.32),
                pBg: "#000000", pBg2: "#000000", pText: "#FFFFFF", pBorder: "#FFFFFF",
                sBg: "#000000", sBg2: "#000000", sText: "#FFFFFF", sBorder: "#FFFFFF",
                tOff: "#000000", tOffBorder: "#FFFFFF", danger: "#FFFFFF",
                segBg: "#000000", segBorder: "#FFFFFF", segSelBg: "#FFFFFF", segSelText: "#000000", segText: "#FFFFFF",
                okDot: "#FFFFFF", warnDot: "#FFFFFF", pillBg: "#FFFFFF", pillText: "#000000", shadow: "#FFFFFF",
                panelBorder: "#FFFFFF", panelShadow: "#FFFFFF",   // one bit (0.9.14; the night's faint edge and grey shadow until then)
                winOutline: "#FFFFFF", sideBg: "#000000", sideSolid: "#000000", sideText: "#FFFFFF", sideMuted: "#FFFFFF", sideBorder: "#FFFFFF", sideHover: "#333333",
                toolBg: "#000000", toolText: "#FFFFFF", toolMuted: "#FFFFFF", toolBorder: "#FFFFFF",
                toolInputBg: "#000000", toolInputBorder: "#FFFFFF", toolInputText: "#FFFFFF", stripeA: "#000000", stripeB: "#FFFFFF",
                cBg: "#000000", cText: "#FFFFFF", cMuted: "#FFFFFF", cHover: "#333333",
                selBg: "#FFFFFF", selText: "#000000", selIcon: "#000000", cSelBg: "#FFFFFF", cSelText: "#000000",
                folderC1: "#000000", folderC2: "#000000", folderStroke: "#FFFFFF", docStroke: "#FFFFFF",
                imageC1: "#000000", imageC2: "#FFFFFF", imageStroke: "#FFFFFF", sunFill: "#000000", pkgC1: "#000000", pkgC2: "#FFFFFF",
                wbFill: ["#000000"], wbFillOff: ["#000000"], wbBorder: "#FFFFFF", wbBorderOff: "#FFFFFF", wbGlyph: "#FFFFFF", wbGlyphOff: "#FFFFFF"
            }
        }
        return Object.assign({}, shared, n[name] || n["Frosted"])
    }
    // The name people see: "Frosted", or its dark version's "Frosted Night"
    function displayName(themeName, isNight) {
        if (!isNight) return themeName
        return ({ "Frosted": "Frosted Night", "Glass": "Glass Midnight", "Gel": "Gel Slate", "Unix Classic": "Unix Classic Night",
                  "Gray Classic": "Gray Classic Charcoal", "Mono": "Mono Inverted" })[themeName] || themeName
    }

    // The themes' names stay as they are in every language; what they look
    // like is said in the person's (a program's language is set before its
    // first window, so these are read once, translated)
    readonly property var themeList: [
        { name: "Frosted", desc: qsTr("Light frosted glass. The default.") },
        { name: "Glass", desc: qsTr("Clear window glass, green at its edges.") },
        { name: "Gel", desc: qsTr("Glossy, bubbly buttons. Early-2000s feel.") },
        { name: "Unix Classic", desc: qsTr("Beveled panels in the spirit of Motif.") },
        { name: "Gray Classic", desc: qsTr("Crisp beveled gray. Late-90s feel.") },
        { name: "Mono", desc: qsTr("One-bit black and white. Early-90s feel.") }
    ]
    readonly property var accents: ["#2563EB", "#7C3AED", "#DB2777", "#DC2626", "#EA580C", "#16A34A", "#0D9488", "#475569"]
}
