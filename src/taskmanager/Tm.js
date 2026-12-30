.pragma library

// Task Manager's own paint, as the design board draws it (TaskManagerA.dc.html,
// tm.js): the line glyphs of rows without an app icon, their colours, the
// heat of a cell (clear, amber, red) and the five resources' colours, for
// each look by day and by night. t: Theme.t, c: Theme.c.

// ---- colours ----------------------------------------------------------------------
function hx(h) {
    const s = String(h)
    const n = parseInt(s.slice(1, 7), 16)
    return [n >> 16, (n >> 8) & 255, n & 255]
}
function hex2(v) { return Math.max(0, Math.min(255, Math.round(v))).toString(16).padStart(2, "0") }
// a mixed toward b by f (0 … 1)
function mix(a, b, f) {
    const x = hx(a), y = hx(b)
    return "#" + x.map((v, i) => hex2(v + (y[i] - v) * f)).join("")
}
// a colour with alpha, as a #AARRGGBB Qt reads
function A(h, a) { return "#" + hex2(a * 255) + String(h).slice(1, 7) }

function mono(t) { return t.style === "mono" }
function classic(t) { return t.style === "unix" || t.style === "gray" }
function dark(t) { return t.dark === true }
// The paper under the content: Mono's own, a solid white or charcoal
function paper(t) { return String(t.cSolid || t.cBg) }

// ---- glyphs: line drawings on a 24 grid --------------------------------------------
var glyphs = {
    globe: "M12 3a9 9 0 1 0 0.01 0 M3.5 9h17 M3.5 15h17 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9",
    versions: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4h4 M12 8v4l3 2",
    desktop: "M3 5h18v13H3z M3 8.5h18 M8 21h8",
    meaning: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20 M10.5 7.5l1 2 2 1-2 1-1 2-1-2-2-1 2-1z",
    sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a7.5 7.5 0 0 1 0 11",
    guard: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12a5 5 0 0 1 7 0 M10.3 14.6a2.4 2.4 0 0 1 3.4 0",
    shield: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5",
    chip: "M7 7h10v10H7z M10 10h4v4h-4z M9.5 3v4 M14.5 3v4 M9.5 17v4 M14.5 17v4 M3 9.5h4 M3 14.5h4 M17 9.5h4 M17 14.5h4",
    printer: "M7 8V4h10v4 M5 8h14v8h-3 M8 16H5V8 M8 13h8v7H8z",
    backup: "M5 6c0-1.7 3.1-3 7-3s7 1.3 7 3v12c0 1.7-3.1 3-7 3s-7-1.3-7-3z M5 6c0 1.7 3.1 3 7 3s7-1.3 7-3 M5 12c0 1.7 3.1 3 7 3s7-1.3 7-3",
    wifi: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
    update: "M4 12a8 8 0 0 1 14-5.3L20 9 M20 4v5h-5 M20 12a8 8 0 0 1-14 5.3L4 15 M4 20v-5h5",
    clock: "M12 3a9 9 0 1 0 0.01 0 M12 7v5l3 2",
    bluetooth: "M7 7l10 10-5 4V3l5 4L7 17",
    cloud: "M7 18h10a4 4 0 0 0 .6-7.9A6 6 0 0 0 6.1 11.3 3.4 3.4 0 0 0 7 18z",
    down: "M12 4v11 M7 10l5 5 5-5 M5 20h14",
    lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z",
    list: "M8 6h12 M8 12h12 M8 18h12 M4 6h.01 M4 12h.01 M4 18h.01",
    services: "M12 8.5a3.5 3.5 0 1 0 0.01 0 M12 2.5v3 M12 18.5v3 M2.5 12h3 M18.5 12h3 M5.3 5.3l2.1 2.1 M16.6 16.6l2.1 2.1 M5.3 18.7l2.1-2.1 M16.6 7.4l2.1-2.1",
    battery: "M3 8h15v8H3z M21 11v2 M6 11v2 M9 11v2",
    program: "M4 5h16v14H4z M7 10l3 2-3 2 M12 15h5",
    window: "M4 5h16v14H4z M4 9h16",
    // resources and the window's own
    cpu: "M7 7h10v10H7z M10 10h4v4h-4z M9.5 3v4 M14.5 3v4 M9.5 17v4 M14.5 17v4 M3 9.5h4 M3 14.5h4 M17 9.5h4 M17 14.5h4",
    mem: "M3 8h18v8H3z M6.5 8v8 M10 8v8 M13.5 8v8 M17 8v8 M5 19h14",
    net: "M8 4v15 M4 8l4-4 4 4 M16 20V5 M12 16l4 4 4-4",
    gpu: "M3 6h18v11H3z M8 21h8 M12 17v4 M7 13l3-3 2.5 2.5L17 8",
    bolt: "M13 2L4 14h7l-1 8 9-12h-7z",
    search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
    sort: "M7 4v16 M3 16l4 4 4-4 M14 6h7 M14 11h5 M14 16h3",
    check: "M5 12.5l4.5 4.5L19 7",
    chevD: "M6 9l6 6 6-6",
    chevU: "M6 15l6-6 6 6",
    arrowDown: "M12 5v14 M6 13l6 6 6-6",
    arrowUp: "M12 19V5 M6 11l6-6 6 6",
    x: "M6 6l12 12 M18 6L6 18",
    graph: "M4 19V5 M4 19h16 M7 15l4-5 3 3 5-7",
    since: "M12 3a9 9 0 1 0 0.01 0 M12 7v5l3 2 M3 12h2",
    pause: "M8 5v14 M16 5v14",
    play: "M7 5l12 7-12 7z"
}
// Each glyph's colour (its tile), as the board paints them
var hues = {
    globe: "#2563EB", versions: "#D97706", desktop: "#475569", meaning: "#0D9488", sound: "#DB2777", guard: "#16A34A",
    shield: "#2563EB", chip: "#7C3AED", printer: "#64748B", backup: "#0F766E", wifi: "#0EA5E9", update: "#0284C7",
    clock: "#9333EA", bluetooth: "#2563EB", cloud: "#0EA5E9", down: "#0891B2", lock: "#475569", list: "#64748B",
    services: "#64748B", battery: "#16A34A", program: "#475569", window: "#64748B"
}
function glyph(id) { return glyphs[id] || glyphs.program }
function hue(id) { return hues[id] || "#64748B" }

// A glyph tile in the look's icon style: pale in the light looks, deep in Glass
// and at night, ink in Mono, flat and outlined in the classic looks
function tile(id, t) {
    const h = hue(id)
    if (mono(t)) return { bg: paper(t), ink: String(t.cText), border: String(t.cText), r: 0, grad: false }
    if (classic(t)) {
        const unix = t.style === "unix"
        return { bg: mix(h, unix ? "#C3C7D2" : "#EEEEEE", 0.7), ink: mix(h, "#000000", 0.35), border: unix ? "#5E6373" : "#888888", r: 0, grad: false }
    }
    if (t.style === "glass" || dark(t))
        return { bg: mix(h, "#FFFFFF", 0.12), bg2: mix(h, "#000000", 0.35), ink: "#FFFFFF", border: A("#FFFFFF", 0.35), r: 6, grad: true }
    if (t.style === "gel")
        return { bg: mix(h, "#FFFFFF", 0.45), bg2: mix(h, "#000000", 0.2), ink: "#FFFFFF", border: mix(h, "#000000", 0.35), r: 7, grad: true }
    return { bg: mix(h, "#FFFFFF", 0.84), bg2: mix(h, "#FFFFFF", 0.64), ink: mix(h, "#000000", 0.2), border: mix(h, "#FFFFFF", 0.5), r: 6, grad: true }
}

// ---- heat: clear, then amber, then red, as a value nears what this computer can give ----
// [ { bg, border, fg, chip, hatch, w } ] for levels 0 … 3; w is the font weight
function heat(t) {
    const amber = "#F59E0B", red = "#EF4444"
    const ink = String(t.cText)
    if (mono(t)) {
        const p = paper(t)
        return [
            { bg: "transparent", border: "transparent", dashed: false, fg: ink, hatch: false, w: 400 },
            { bg: "transparent", border: ink, dashed: true, fg: ink, hatch: false, w: 600 },
            { bg: "transparent", border: ink, dashed: false, fg: ink, hatch: true, w: 700, chip: p },
            { bg: ink, border: ink, dashed: false, fg: p, hatch: false, w: 700 }]
    }
    if (classic(t)) {
        const unix = t.style === "unix", night = dark(t)
        const base = unix ? (night ? "#2A2F3A" : "#D3D6DE") : (night ? "#1E1E1E" : "#FFFFFF")
        const line = unix ? (night ? "#15171C" : "#5E6373") : (night ? "#5A5A5A" : "#888888")
        const fg = night ? "#FFFFFF" : "#000000"
        return [
            { bg: "transparent", border: "transparent", dashed: false, fg: ink, hatch: false, w: 400 },
            { bg: mix(amber, base, 0.78), border: line, dashed: false, fg: fg, hatch: false, w: 500 },
            { bg: mix(amber, base, 0.45), border: line, dashed: false, fg: fg, hatch: false, w: 700 },
            { bg: mix(red, base, 0.35), border: line, dashed: false, fg: fg, hatch: false, w: 700 }]
    }
    if (dark(t)) return [
        { bg: "transparent", border: "transparent", dashed: false, fg: ink, hatch: false, w: 400 },
        { bg: A(amber, 0.14), border: "transparent", dashed: false, fg: ink, hatch: false, w: 500 },
        { bg: A(amber, 0.3), border: A(amber, 0.45), dashed: false, fg: "#FEF3C7", hatch: false, w: 700 },
        { bg: A(red, 0.34), border: A(red, 0.55), dashed: false, fg: "#FEE2E2", hatch: false, w: 700 }]
    return [
        { bg: "transparent", border: "transparent", dashed: false, fg: ink, hatch: false, w: 400 },
        { bg: A(amber, 0.12), border: "transparent", dashed: false, fg: ink, hatch: false, w: 500 },
        { bg: A(amber, 0.28), border: A(amber, 0.5), dashed: false, fg: "#78350F", hatch: false, w: 700 },
        { bg: A(red, 0.2), border: A(red, 0.45), dashed: false, fg: "#991B1B", hatch: false, w: 700 }]
}

// The five resources' colours: line, fill under it, icon ink
var resBase = { cpu: "#2563EB", mem: "#7C3AED", memory: "#7C3AED", net: "#C2410C", network: "#C2410C", gpu: "#DB2777", power: "#16A34A" }
function res(id, t) {
    const h = resBase[id] || "#2563EB"
    const ink = String(t.cText)
    if (mono(t)) return { line: ink, fill: "transparent", ink: ink }
    if (dark(t)) return { line: mix(h, "#FFFFFF", 0.35), fill: A(mix(h, "#FFFFFF", 0.2), 0.28), ink: mix(h, "#FFFFFF", 0.45) }
    if (classic(t)) return { line: mix(h, "#000000", 0.2), fill: mix(h, t.style === "unix" ? "#C3C7D2" : "#FFFFFF", 0.7), ink: mix(h, "#000000", 0.3) }
    return { line: h, fill: A(h, 0.14), ink: mix(h, "#000000", 0.15) }
}

// The groups' dots: Apps blue, In the background teal, Zirah's violet
var groupHue = { app: "#3B82F6", bg: "#14B8A6", sys: "#8B5CF6", look: "#EF4444", user: "#14B8A6", services: "#94A3B8" }

// A tone (ok, warn, bad, info, none) as the design's chips use it
function tone(kind, t, c) {
    const ink = String(c.text)
    if (mono(t)) return { ink: ink, fill: ink, soft: paper(t), line: ink }
    const h = kind === "ok" ? String(c.ok) : kind === "warn" ? String(c.warn) : kind === "bad" ? String(c.bad) : kind === "info" ? String(c.accent) : ""
    if (h === "")
        return { ink: String(c.muted), fill: dark(t) ? A("#FFFFFF", 0.4) : "#94A3B8", soft: dark(t) ? A("#FFFFFF", 0.08) : A("#0F172A", 0.06), line: String(c.divider) }
    const hh = h.length === 9 ? "#" + h.slice(3) : h
    return { ink: dark(t) ? mix(hh, "#FFFFFF", 0.3) : mix(hh, "#000000", 0.28), fill: hh, soft: A(hh, dark(t) ? 0.18 : 0.12), line: A(hh, 0.5) }
}

// A chip in a group's own hue (Since start-up's Kind column: App, Background, Zirah's)
function hueTone(h, t, c) {
    const ink = String(c.text)
    if (mono(t)) return { ink: ink, fill: ink, soft: paper(t), line: ink }
    return { ink: dark(t) ? mix(h, "#FFFFFF", 0.35) : mix(h, "#000000", 0.3), fill: h, soft: A(h, dark(t) ? 0.2 : 0.12), line: A(h, 0.45) }
}

// The rest of the board's own tokens
function x(t, c) {
    const m = mono(t), dk = dark(t), cl = classic(t)
    const acc = m ? String(c.text) : String(c.accent).length === 9 ? "#" + String(c.accent).slice(3) : String(c.accent)
    return {
        acc: acc,
        rowLine: m ? String(c.text) : dk ? A("#FFFFFF", 0.08) : cl ? (t.style === "unix" ? (dk ? "#15171C" : "#9EA3B2") : (dk ? "#5A5A5A" : "#CCCCCC")) : A("#0F172A", 0.07),
        muted2: m ? String(c.text) : dk ? A("#FFFFFF", 0.6) : cl ? String(c.muted) : "#64748B",
        pillR: c.square ? 0 : 5,
        hitBg: m ? String(c.text) : dk ? A("#FBBF24", 0.35) : "#FDE68A",
        hitInk: m ? paper(t) : dk ? "#FFFFFF" : "#713F12",
        wash: m ? "transparent" : A(acc, dk ? 0.08 : 0.05),
        selRow: m ? String(c.text) : A(acc, dk ? 0.22 : 0.1),
        selInk: m ? paper(t) : String(c.text),
        headOn: m ? String(c.text) : A(acc, dk ? 0.24 : 0.12),
        headOnInk: m ? paper(t) : dk ? mix(acc, "#FFFFFF", 0.4) : cl ? String(c.text) : mix(acc, "#000000", 0.2),
        onChip: m ? String(c.text) : acc,
        onChipInk: m ? paper(t) : "#FFFFFF",
        badBg: m ? String(c.text) : String(c.bad),
        badInk: m ? paper(t) : "#FFFFFF",
        sideCard: m ? paper(t) : dk ? A("#FFFFFF", 0.06) : cl ? (t.style === "unix" ? "#C3C7D2" : "#EEEEEE") : A("#FFFFFF", 0.55),
        battFill: m ? String(c.text) : dk ? "#4ADE80" : "#16A34A",
        battLow: m ? String(c.text) : dk ? "#F87171" : "#DC2626",
        calloutBg: m ? paper(t) : dk ? A("#FBBF24", 0.12) : cl ? mix("#F59E0B", t.style === "unix" ? "#D3D6DE" : "#FFFFFF", 0.82) : A("#F59E0B", 0.1),
        calloutLine: m ? String(c.text) : dk ? A("#FBBF24", 0.3) : A("#F59E0B", 0.35),
        calloutInk: m ? String(c.text) : dk ? "#FDE68A" : cl ? "#5A3A00" : "#92400E",
        badBoxBg: m ? paper(t) : dk ? A("#EF4444", 0.14) : cl ? mix("#EF4444", t.style === "unix" ? "#D3D6DE" : "#FFFFFF", 0.84) : A("#EF4444", 0.07),
        badBoxLine: m ? String(c.text) : dk ? A("#EF4444", 0.45) : A("#EF4444", 0.35),
        badBoxInk: m ? String(c.text) : dk ? "#FCA5A5" : cl ? "#7F1D1D" : "#991B1B",
        tileBg: m ? paper(t) : dk ? A("#FFFFFF", 0.05) : cl ? (t.style === "unix" ? "#C3C7D2" : "#F4F4F4") : A("#0F172A", 0.035),
        track: m ? paper(t) : dk ? A("#FFFFFF", 0.12) : t.style === "unix" ? "#9EA3B2" : t.style === "gray" ? "#CCCCCC" : A("#0F172A", 0.08),
        segOn: m ? String(c.text) : dk ? A("#FFFFFF", 0.8) : cl ? String(c.text) : "#475569",
        link: m ? String(c.text) : acc
    }
}
