pragma Singleton
import QtQuick
import Zirah.Ui

// Install Zirah's colours and shapes, from the design board "Installer"
// (its shared install/update tokens): cards, tones, washed and deep cards,
// and the pictures' colours, for each theme. Built from Theme.t and Theme.c,
// so the dark versions (Frosted Night, Glass Midnight, Gel Slate, Unix
// Classic Night, Gray Classic Charcoal, Mono Inverted) follow: the board's
// dark content (charcoal Glass) is the pattern for every dark page, and Mono
// is one ink on one paper, whichever way round.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool gel: t.style === "gel"
    readonly property bool classic: unix || gray
    readonly property bool square: c.square
    // The page is dark: Glass, and every theme's dark version
    readonly property bool dk: !mono && t.dark === true
    // Glass-like dark pages (see-through white on dark); the classic and Gel
    // dark versions keep their own solid colours
    readonly property bool glassDark: dk && !classic && !gel
    readonly property color ink: c.text
    readonly property color paper: c.bg

    function mix(a, b, f) {
        a = Qt.color(a); b = Qt.color(b)
        return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1)
    }
    function alpha(a, x) { a = Qt.color(a); return Qt.rgba(a.r, a.g, a.b, x) }
    function w(x) { return Qt.rgba(1, 1, 1, x) }
    function n(x) { return Qt.rgba(15 / 255, 23 / 255, 42 / 255, x) }

    // ---- the page's own tokens (the board's k) ----
    readonly property var k: ({
        r: square ? 0 : 10, ir: square ? 0 : 8, tileR: square ? 0 : 10, rowR: square ? 0 : 6, pillR: square ? 0 : 10,
        heroR: square ? 0 : 12, chipR: square ? 0 : 12, boxR: square ? 0 : 4, round: !square,
        text: c.text, muted: c.muted,
        card: mono ? paper : (classic || gel) ? t.cardBg : dk ? w(0.05) : Qt.rgba(1, 1, 1, 0.82),
        cardBorder: mono ? ink : (classic || gel) ? t.cardBorder : dk ? w(0.10) : n(0.09),
        cardBevel: classic ? t.bevelLight : "transparent",
        tile: mono ? paper : dk ? (classic || gel ? c.bg : w(0.06)) : unix ? "#D3D6DE" : "#FFFFFF",
        tileBorder: mono ? ink : classic ? t.cardBorder : dk ? w(0.10) : n(0.10),
        line: mono ? ink : classic ? (dk ? t.divider : (unix ? "#8A8F9E" : "#AAAAAA")) : gel && dk ? t.divider : dk ? w(0.10) : n(0.10),
        track: mono ? paper : classic ? (dk ? mix(t.text, c.bg, 0.72) : (unix ? "#9EA3B2" : "#CCCCCC")) : dk ? w(0.12) : n(0.08),
        trackBorder: mono ? ink : "transparent",
        acc: mono ? ink : t.accent,
        accFill: mono ? ink : glassDark ? "#3B82F6" : t.accent,
        accSoft: mono ? paper : alpha(t.accent, dk ? 0.16 : 0.10),
        ringOff: mono ? ink : classic ? t.cardBorder : dk ? w(0.14) : n(0.12),
        dashed: mono ? ink : dk ? w(0.22) : n(0.22),
        iconBg: mono ? paper : dk ? w(0.08) : n(0.05),
        mono: "JetBrains Mono"
    })

    // ---- tones: ok, warn, bad, info, none ----
    readonly property var tone: ({
        ok: { ink: mono ? ink : dk ? (classic ? t.okDot : "#4ADE80") : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D",
              fill: mono ? ink : dk ? (classic ? t.okDot : "#22C55E") : unix ? "#2F7D32" : "#16A34A",
              soft: mono ? paper : dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.14) : alpha("#16A34A", 0.12),
              line: mono ? ink : dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.4) : alpha("#16A34A", 0.4) },
        warn: { ink: mono ? ink : dk ? "#FBBF24" : "#B45309", fill: mono ? ink : "#F59E0B",
                soft: mono ? paper : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : alpha("#F59E0B", 0.14),
                line: mono ? ink : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.45) : alpha("#D97706", 0.45) },
        bad: { ink: mono ? ink : dk ? (classic ? t.danger : "#F87171") : t.danger,
               fill: mono ? ink : dk ? (classic ? t.danger : "#EF4444") : t.danger,
               soft: mono ? paper : dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.12) : alpha(unix ? "#9B2335" : "#DC2626", 0.08),
               line: mono ? ink : dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.55) : alpha(unix ? "#9B2335" : "#DC2626", 0.55) },
        info: { ink: mono ? ink : t.accent, fill: mono ? ink : glassDark ? "#3B82F6" : t.accent,
                soft: mono ? paper : alpha(t.accent, dk ? 0.16 : 0.10), line: mono ? ink : alpha(t.accent, 0.45) },
        none: { ink: c.muted, fill: mono ? ink : dk ? w(0.4) : "#94A3B8", soft: mono ? paper : dk ? w(0.08) : n(0.06),
                line: mono ? ink : classic ? t.divider : dk ? w(0.10) : n(0.10) }
    })

    // A colour of the page, finished for the theme: {ink, soft, wash, line}
    function hue(h) {
        if (mono) return { ink: ink, soft: paper, wash: paper, line: ink }
        if (dk) return { ink: mix(h, "#FFFFFF", 0.45), soft: alpha(h, 0.2), wash: alpha(h, 0.12), line: alpha(h, 0.55) }
        if (unix) return { ink: mix(h, "#1F2330", 0.45), soft: mix(h, "#D3D6DE", 0.78), wash: mix(h, "#D3D6DE", 0.88), line: "#5E6373" }
        if (gray) return { ink: mix(h, "#000000", 0.35), soft: mix(h, "#FFFFFF", 0.8), wash: mix(h, "#FFFFFF", 0.9), line: "#888888" }
        return { ink: mix(h, "#0F172A", 0.3), soft: mix(h, "#FFFFFF", 0.85), wash: mix(h, "#FFFFFF", 0.93), line: mix(h, "#FFFFFF", 0.55) }
    }
    // A card washed in a colour (Before you start, Repair): gradient stops, edge, eyebrow ink
    function hero(h) {
        const p = hue(h)
        return {
            stops: mono ? [paper, paper, paper] : dk ? [alpha(h, 0.26), alpha(h, 0.10), alpha(h, 0.18)]
                 : classic ? [p.wash, p.wash, p.wash] : gel ? [mix(h, "#FFFFFF", 0.78), mix(h, "#FFFFFF", 0.855), mix(h, "#FFFFFF", 0.93)]
                 : [mix(h, "#FFFFFF", 0.8), mix(h, "#FFFFFF", 0.94), mix(h, "#FFFFFF", 0.86)],
            vertical: gel,
            border: mono ? ink : dk ? alpha(h, 0.38) : classic ? t.cardBorder : mix(h, "#FFFFFF", 0.7),
            ink: p.ink, line: mono ? ink : dk ? w(0.12) : p.line,
            chip: mono ? paper : dk ? w(0.08) : Qt.rgba(1, 1, 1, 0.75),
            chipBorder: mono ? ink : dk ? w(0.12) : p.line
        }
    }
    // A deep card in a colour, with white writing (Installing, Secure Boot, Done)
    function deep(h) {
        if (mono) return { a: ink, b: ink, text: paper, muted: paper, border: ink, chip: "transparent", chipBorder: paper,
                           track: alpha(paper, 0.3), fill: paper, soft: alpha(paper, 0.15), flat: true }
        if (unix) { const x = mix(h, dk ? "#15171C" : "#2A2D38", 0.55)
                    return { a: x, b: x, text: "#FFFFFF", muted: w(0.85), border: "#2A2D38", chip: w(0.16), chipBorder: w(0.35),
                             track: w(0.22), fill: "#FFFFFF", soft: w(0.12), flat: true } }
        if (gray) { const y = mix(h, "#000000", 0.35)
                    return { a: y, b: y, text: "#FFFFFF", muted: w(0.85), border: "#000000", chip: w(0.16), chipBorder: w(0.4),
                             track: w(0.22), fill: "#FFFFFF", soft: w(0.12), flat: true } }
        if (dk) return { a: mix(h, "#18181B", 0.3), b: mix(h, "#18181B", 0.68), text: "#FFFFFF", muted: w(0.78), border: w(0.14),
                         chip: w(0.12), chipBorder: w(0.2), track: w(0.16), fill: "#FFFFFF", soft: w(0.09), flat: false }
        return { a: mix(h, "#0F172A", 0.18), b: mix(h, "#0F172A", 0.55), text: "#FFFFFF", muted: w(0.8), border: "transparent",
                 chip: w(0.16), chipBorder: w(0.22), track: w(0.2), fill: "#FFFFFF", soft: w(0.12), flat: false }
    }
    // The colour the deep cards start from
    readonly property color installHue: dk && !classic ? "#3B82F6" : gel ? "#1E6FE0" : t.accent
    readonly property color doneHue: unix ? "#2F7D32" : gray ? "#1E7B1E" : "#16A34A"

    // ---- the pictures ----
    readonly property var pic: ({
        frame: mono ? paper : dk ? "#3F3F46" : classic ? (unix ? "#5E6373" : "#808080") : "#334155",
        frameLine: mono ? ink : "transparent",
        screen: mono ? paper : dk ? "#0B0C0E" : classic ? (unix ? "#1F2330" : "#202020") : "#13203A",
        base: mono ? paper : dk ? "#52525B" : classic ? (unix ? "#8A8F9E" : "#A8A8A8") : "#94A3B8",
        stick: mono ? paper : dk ? "#E4E4E7" : "#1F2937", stickCap: mono ? ink : "#DC2626", metal: mono ? paper : "#CBD5E1",
        dash: mono ? ink : t.accent, track: mono ? ink : w(0.22), fill: mono ? ink : "#60A5FA",
        line: mono ? ink : "transparent"
    })
    readonly property var ssd: ({
        body: mono ? paper : dk ? "#27272A" : "#1F2937", chip: mono ? ink : dk ? "#52525B" : "#475569",
        pins: mono ? ink : "#D9A93B", line: mono ? ink : "transparent"
    })
    // The disk drawn as a bar
    readonly property var dsk: ({
        winUsed: mono ? ink : dk ? "#71717A" : unix ? "#5E6373" : gray ? "#808080" : "#64748B",
        winUsedHatch: mono,
        winFree: mono ? paper : dk ? w(0.22) : unix ? "#B4B8C5" : gray ? "#D4D4D4" : "#CBD5E1",
        zirah: mono ? ink : glassDark ? "#3B82F6" : classic && dk ? mix(t.accent, "#000000", 0.3) : t.accent,
        zirahSoft: mono ? paper : alpha(glassDark ? "#3B82F6" : t.accent, dk ? 0.22 : 0.16),
        gold: mono ? ink : "#D9A93B", winInk: mono ? ink : "#FFFFFF",
        outline: mono ? ink : "transparent", r: square ? 0 : 6,
        handle: mono ? ink : dk ? "#FFFFFF" : "#0F172A", handleRing: mono ? ink : glassDark ? "#3B82F6" : t.accent,
        handleInk: mono ? ink : glassDark ? "#1E3A8A" : t.accent,
        hatch: mono ? ink : dk ? w(0.14) : n(0.10),
        // "Choose my own" (the board "InstallerOwn"): Windows' small parts, another Linux, a shared place
        winBoot: mono ? ink : dk ? "#A1A1AA" : unix ? "#3F4350" : gray ? "#505050" : "#334155",
        linux: unix && !dk ? "#A8641A" : "#D97706",
        shared: dk ? "#14B8A6" : unix ? "#2F7F78" : gray ? "#138A80" : "#0D9488",
        bracket: mono ? ink : dk ? "#93C5FD" : mix(mono ? ink : t.accent, "#0F172A", 0.15)
    })
    // One part of a disk bar (DiskBar) by its kind, as "Choose my own" draws them: winBoot, win,
    // linux, free, gold (Zirah's start-up), sys (its two sealed copies), files, shared, swap,
    // gone (removed). Mono draws each in its own pattern, its label on paper.
    function piece(kind, f, label, extra) {
        const z = dsk.zirah
        const red = dk ? "#F87171" : unix ? "#9B2335" : "#DC2626"
        const p = ({
            win: { color: dsk.winUsed, hatch: dsk.winUsedHatch },
            winBoot: { color: dsk.winBoot },
            linux: mono ? { color: paper, pattern: "lines", color2: ink, boxed: true } : { color: dsk.linux },
            free: { color: dsk.winFree, ink: c.text },
            gold: mono ? { color: paper, pattern: "vlines", color2: ink, boxed: true } : { color: dsk.gold },
            sys: mono ? { color: paper, pattern: "stripes", color2: ink, band: 2, every: 8, boxed: true }
                      : { color: mix(z, "#0F172A", 0.25), pattern: "stripes", color2: mix(z, "#0F172A", 0.45), band: 4, every: 8 },
            files: { color: z },
            shared: mono ? { color: paper, pattern: "dots", color2: ink, boxed: true } : { color: dsk.shared },
            // Zirah's swap part (0.9.6): Zirah's colour, lighter, in dots (Mono: a grid,
            // as no other part has one)
            swap: mono ? { color: paper, pattern: "grid", color2: ink, boxed: true }
                       : { color: mix(z, dk ? "#0F172A" : "#FFFFFF", 0.55), pattern: "dots", color2: z, ink: c.text },
            gone: { color: mono ? paper : alpha(red, 0.1), pattern: "stripes", color2: mono ? ink : alpha(red, 0.5), band: mono ? 1 : 2,
                    every: 8, ink: c.text, boxed: mono }
        })[kind] || { color: dsk.winFree, ink: c.text }
        return Object.assign({ f: f, label: label || "", kind: kind }, p, extra || {})
    }
    // The firmware's own blue screen (MokManager), in its real colours
    // (measured from QEMU screenshots): dark blue, grey text and lines, the
    // chosen line on black. Mono keeps to one ink on one paper.
    readonly property var mok: ({
        bg: mono ? "#000000" : "#000098", ink: mono ? "#FFFFFF" : "#989898", selBg: mono ? "#FFFFFF" : "#000000",
        selInk: mono ? "#000000" : "#989898",
        bezel: mono ? paper : dk ? "#09090B" : "#1F2937", bezelLine: mono ? ink : dk ? w(0.12) : "transparent",
        stand: mono ? ink : dk ? "#3F3F46" : "#94A3B8"
    })
    // Buttons on the page: primary, secondary and the red one
    readonly property var btn: ({
        r: t.pRadius,
        dA: mono ? ink : gel ? "#FCA5A5" : unix ? "#9B2335" : gray ? "#E35050" : (dk ? "#DC2626" : t.danger),
        dB: mono ? ink : gel ? "#DC2626" : unix ? "#9B2335" : gray ? "#B91C1C" : (dk ? "#DC2626" : t.danger),
        dBorder: mono ? ink : gel ? "#B91C1C" : unix ? "#111111" : gray ? "#000000" : "transparent",
        dText: mono ? paper : "#FFFFFF"
    })
}
