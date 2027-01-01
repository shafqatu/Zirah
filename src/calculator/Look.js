.pragma library
// The calculator's body, keys and LCD in each Zirah look, light and dark: a
// real object's colours (plastic, brushed metal, gel), taken from the look's
// own tokens where the look has them (the classic looks, Mono). The LCD
// keeps its own green in every look: backlit in the dark looks, grey in Mono
// so Mono stays black and white. (Glass was charcoal by day until 0.9.13; it
// is clear green-edged glass now, smoked at night.)

function mix(a, b, k) {
    const x = Qt.color(a), y = Qt.color(b)
    return Qt.rgba(x.r + (y.r - x.r) * k, x.g + (y.g - x.g) * k, x.b + (y.b - x.b) * k, x.a + (y.a - x.a) * k)
}
function key(top, bot, side, text) { return { top: top, bot: bot, side: side, text: text } }

function palette(t) {
    const s = t.style, night = t.night === true
    const acc = t.accent
    let p
    if (s === "frosted" && !night) p = {
        body1: "#F5F7FA", body2: "#D8DEE7", edge: "#B4BDCA", print: "#5B6678", rim: "#FFFFFF",
        digit: key("#FFFFFF", "#EEF1F6", "#C2CAD6", "#0F172A"),
        fn: key("#E4E9F0", "#D4DBE5", "#ABB5C4", "#1E293B"),
        op: key("#DCE6F6", "#C9D6EC", "#A0B1CD", acc),
        mem: key("#CDD5E0", "#BCC6D3", "#97A3B5", "#334155"),
        clear: key("#FB923C", "#EA580C", "#B4430B", "#FFFFFF"),
        eq: key(mix(acc, "#FFFFFF", 0.18), acc, mix(acc, "#000000", 0.42), "#FFFFFF")
    }
    else if (s === "frosted" || (s === "glass" && night)) p = {
        body1: s === "glass" ? "#1C2624" : "#2C3444", body2: s === "glass" ? "#101816" : "#1B212C", edge: "#0B0E13", print: "#94A3B8", rim: Qt.rgba(1, 1, 1, 0.14),
        digit: key("#4A5568", "#3D4657", "#1A1F28", "#F8FAFC"),
        fn: key("#3B4352", "#313846", "#141820", "#E2E8F0"),
        op: key("#334061", "#2A3552", "#121827", t.accentInk || "#93C5FD"),
        mem: key("#2F3542", "#272C37", "#11141A", "#CBD5E1"),
        clear: key("#F97316", "#C2410C", "#7C2A08", "#FFFFFF"),
        eq: key("#4F8DF5", "#2563EB", "#173A85", "#FFFFFF")
    }
    else if (s === "glass") p = {   // clear glass, green where it is thick
        body1: "#F4FBF8", body2: "#D3EAE3", edge: "#7FB5A6", print: "#35504A", rim: "#FFFFFF", gloss: true,
        digit: key("#FFFFFF", "#EEF7F3", "#B4D3C9", "#0B1A17"),
        fn: key("#E4F2ED", "#D3E8E1", "#A2C4B9", "#123A32"),
        op: key("#DCEAF8", "#C9DCF2", "#9FB6D6", acc),
        mem: key("#D2E6DF", "#C0D9D0", "#93B1A7", "#24453D"),
        clear: key("#FB923C", "#EA580C", "#B4430B", "#FFFFFF"),
        eq: key(mix(acc, "#FFFFFF", 0.18), acc, mix(acc, "#000000", 0.42), "#FFFFFF")
    }
    else if (s === "gel" && !night) p = {
        body1: "#FBFCFE", body2: "#D9E1EC", edge: "#9FAEC4", print: "#4B5563", rim: "#FFFFFF", gloss: true,
        digit: key("#FFFFFF", "#DCE3EC", "#A9B5C6", "#111827"),
        fn: key("#E9EEF5", "#C9D3E0", "#98A6BA", "#111827"),
        op: key("#C4DCFF", "#7DAEF5", "#4F7FC4", "#0B3A85"),
        mem: key("#E2E7EE", "#BFC9D6", "#909DB0", "#1F2937"),
        clear: key("#FFA08F", "#E9472F", "#A62A17", "#FFFFFF"),
        eq: key("#8CC3FF", "#1E6FE0", "#123F82", "#FFFFFF")
    }
    else if (s === "gel") p = {
        body1: "#3A4558", body2: "#222A37", edge: "#0E131B", print: "#A9B4C4", rim: Qt.rgba(1, 1, 1, 0.2), gloss: true,
        digit: key("#5D6B82", "#3C475A", "#1A2029", "#F8FAFC"),
        fn: key("#4A566A", "#323C4D", "#151A22", "#E5E7EB"),
        op: key("#5B8FDA", "#2B5FAF", "#173764", "#FFFFFF"),
        mem: key("#465165", "#2F384A", "#131820", "#E5E7EB"),
        clear: key("#FF8F7C", "#D23D27", "#7E2315", "#FFFFFF"),
        eq: key("#7DB8FF", "#1E6FE0", "#0F3A78", "#FFFFFF")
    }
    else if (s === "mono") {
        const ink = t.text, paper = night ? "#000000" : "#FFFFFF"
        p = {
            body1: paper, body2: paper, edge: ink, print: ink, rim: paper, mono: true,
            digit: key(paper, paper, ink, ink), fn: key(paper, paper, ink, ink), op: key(paper, paper, ink, ink),
            mem: key(paper, paper, ink, ink), clear: key(paper, paper, ink, ink), eq: key(ink, ink, ink, paper)
        }
    }
    else {   // Unix Classic, Gray Classic: their own bevelled grey
        const face = s === "unix" ? (night ? "#3A3F4D" : "#B4B8C5") : (night ? "#3C3C3C" : "#D4D4D4")
        const deep = s === "unix" ? (night ? "#2C303B" : "#9EA3B2") : (night ? "#2E2E2E" : "#BDBDBD")
        const ink = night ? "#F2F2F2" : "#111111"
        const body = s === "unix" ? (night ? "#343845" : "#A8ADBB") : (night ? "#333333" : "#C3C3C3")
        p = {
            body1: body, body2: body,
            edge: night ? "#000000" : "#2A2D38", print: night ? "#C8CCD6" : "#2F3440", rim: t.bevelLight, bevel: true,
            digit: key(face, face, t.bevelDark, ink), fn: key(deep, deep, t.bevelDark, ink),
            op: key(deep, deep, t.bevelDark, s === "unix" ? (night ? "#B9C6E8" : "#2E3D66") : (night ? "#A9A9FF" : "#2B2BA0")),
            mem: key(deep, deep, t.bevelDark, ink),
            clear: key(s === "unix" ? "#A8564C" : "#B23A32", s === "unix" ? "#A8564C" : "#B23A32", "#5A2420", "#FFFFFF"),
            eq: key(acc, acc, mix(acc, "#000000", 0.45), "#FFFFFF")
        }
    }
    p.mono = p.mono === true; p.bevel = p.bevel === true; p.gloss = p.gloss === true
    p.style = s
    p.night = night
    p.dark = night
    p.square = s === "unix" || s === "gray" || s === "mono"
    p.lcd = lcdKind(t)
    // the amber of second functions printed above the keys
    p.second = p.mono ? (night ? "#FFFFFF" : "#000000") : (p.dark ? "#FBBF24" : "#B45309")
    return p
}

// The LCD: classic green glass; backlit in the dark looks; Mono's is grey
function lcdKind(t) {
    return t.style === "mono" ? "mono" : (t.night === true ? "lit" : "green")
}

// LCD glass colours: [top, bottom, ink]
function lcd(kind) {
    switch (kind) {
    case "lit": return ["#B7E06A", "#8DC447", "#0F1F07"]
    case "mono": return ["#E4E5E0", "#CFD1CA", "#000000"]
    default: return ["#C7D1A6", "#A9B784", "#18220F"]
    }
}
// The LCD's ink, its glass (for words written inverted on the ink) and a faint ink
function ink(t) { return lcd(lcdKind(t))[2] }
function glass(t) { return lcd(lcdKind(t))[0] }
function faint(t, k) { const c = Qt.color(ink(t)); return Qt.rgba(c.r, c.g, c.b, k === undefined ? 0.4 : k) }

// The type everything on an LCD is written in
var lcdFont = "IBM 3270"
