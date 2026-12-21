.pragma library
// Disks' colours for kinds of parts, and the "after" drawings of each change

// A part's colours, as the design has them: its solid fill (the used part),
// its light fill (the rest), and the ink of labels on each
function colors(cls, t, c) {
    const card = c.card || c.bg || "#FFFFFF"
    if (c.mono) {
        if (cls === "files") return { bg: c.text, light: c.text, ink: c.bg, lightInk: c.bg, line: c.bg }
        if (cls === "free") return { bg: "transparent", light: "transparent", ink: c.text, lightInk: c.text, line: c.text }
        return { bg: c.bg, light: c.bg, ink: c.text, lightInk: c.text, line: c.text }
    }
    const dark = t.dark
    const base = {
        files: String(t.accent),
        win: t.style === "gray" ? "#0E8A80" : t.style === "unix" ? "#2E7D78" : "#0D9488",
        sys: dark ? "#64748B" : "#5B6577",
        wsys: dark ? "#4C8F8A" : "#7AA9A4",
        new: dark ? "#93C5FD" : "#60A5FA",
        plain: t.style === "unix" ? "#6B5B95" : "#7C3AED",
        // Zirah's own swap part (0.9.6): its accent, lighter
        swap: mix(hex(String(t.accent)), dark ? "#0F172A" : "#FFFFFF", 0.42),
        other: dark ? "#7C8799" : "#8A94A6"
    }[cls]
    if (!base) return { bg: "transparent", light: "transparent", ink: c.muted, lightInk: c.muted, line: c.muted }
    const solid = hex(base)
    const light = cls === "sys" || cls === "wsys" || cls === "swap" ? solid : mix(solid, hex(String(card)), 0.54)
    return { bg: solid, light: light, ink: cls === "swap" && !dark ? mix(solid, "#000000", 0.6) : "#FFFFFF",
             lightInk: cls === "swap" && !dark ? mix(solid, "#000000", 0.6) : dark || cls === "sys" || cls === "wsys" ? "#FFFFFF" : mix(solid, "#000000", 0.55),
             line: "rgba(255,255,255,0.3)" }
}
// "#RRGGBB" from any colour string Qt gives ("#AARRGGBB" too)
function hex(v) {
    let s = String(v)
    if (s.length === 9) s = "#" + s.slice(3)
    return s.length === 7 ? s : "#888888"
}
// Widths of a ruler's blocks: to scale, but each at least a sliver you can click
function widths(segs, W, small) {
    const n = segs.length
    if (!n || W <= 0) return []
    const avail = W - 2 * (n - 1)
    const T = segs.reduce((a, s) => a + s.size, 0) || 1
    const mins = segs.map(s => s.size / T < 0.006 ? (small ? 7 : 13) : (small ? 10 : 18))
    let w = segs.map((s, i) => Math.max(mins[i], avail * s.size / T))
    for (let k = 0; k < 4; ++k) {
        const over = w.reduce((a, b) => a + b, 0) - avail
        if (over <= 0.5) break
        const room = w.reduce((a, x, i) => a + Math.max(0, x - mins[i]), 0)
        if (room <= 0) break
        w = w.map((x, i) => x > mins[i] ? x - over * (x - mins[i]) / room : x)
    }
    return w
}
function mix(a, b, amount) {
    function p(h) { return [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)) }
    const x = p(a), y = p(b)
    return "#" + x.map((v, i) => ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2)).join("")
}

// Copies of a disk's segments with some changed (each a plain object)
function copy(segs) { return segs.map(s => Object.assign({}, s)) }

// Windows made `keep` bytes big: the freed room joins (or becomes) the empty space after it
function windowsSmaller(segs, keep, emptyWords) {
    const out = copy(segs)
    const i = out.findIndex(s => s.role === "windows")
    if (i < 0) return out
    const freed = out[i].size - keep
    out[i].size = keep
    if (freed <= 0) return out
    if (i + 1 < out.length && out[i + 1].kind === "gap") out[i + 1].size += freed
    else out.splice(i + 1, 0, { key: "gap:new", kind: "gap", role: "gap", cls: "free", name: emptyWords, size: freed, used: -1, locked: false })
    return out
}
// A new place in a gap (at its start, `bytes` big)
function withPlace(segs, gapKey, bytes, name, kind) {
    const out = copy(segs)
    const i = out.findIndex(s => s.key === gapKey)
    if (i < 0) return out
    const rest = out[i].size - bytes
    out[i] = { key: "new", kind: "part", role: "place", cls: kind === "zirah" ? "new" : "plain", name: name, size: bytes, used: -1, locked: false }
    if (rest > 64e6) out.splice(i + 1, 0, { key: "gap:rest", kind: "gap", role: "gap", cls: "free", name: "", size: rest, used: -1, locked: false })
    return out
}
// Your files grown into all the empty space right after it
function filesGrown(segs) {
    const out = copy(segs)
    const i = out.findIndex(s => s.role === "files" && s.running)
    if (i < 0 || i + 1 >= out.length || out[i + 1].kind !== "gap") return out
    out[i].size += out[i + 1].size
    out.splice(i + 1, 1)
    return out
}
// Your files made `bytes` big, the rest empty after it
function filesSmaller(segs, bytes) {
    const out = copy(segs)
    const i = out.findIndex(s => s.role === "files" && s.running)
    if (i < 0) return out
    const freed = out[i].size - bytes
    out[i].size = bytes
    if (freed > 0) out.splice(i + 1, 0, { key: "gap:freed", kind: "gap", role: "gap", cls: "free", name: "", size: freed, used: -1, locked: false })
    return out
}
// An empty disk set up as one place or two
function setUp(total, names, first, kind) {
    const cls = kind === "zirah" ? "new" : "plain"
    if (names.length < 2) return [{ key: "new", kind: "part", role: "place", cls: cls, name: names[0], size: total, used: -1, locked: false }]
    return [{ key: "new", kind: "part", role: "place", cls: cls, name: names[0], size: first, used: -1, locked: false },
            { key: "new2", kind: "part", role: "place", cls: cls, name: names[1], size: total - first, used: -1, locked: false }]
}
// Zirah's swap part made `bytes` big, its end where it is: the empty space
// before it grows or shrinks; 0 removes it (into that empty space)
function swapResized(segs, bytes, emptyWords) {
    const out = copy(segs)
    const i = out.findIndex(s => s.role === "zirah-swap")
    if (i < 0) return out
    const before = i > 0 && out[i - 1].kind === "gap" ? out[i - 1] : null
    const room = out[i].size + (before ? before.size : 0)
    const freed = room - bytes
    if (bytes > 0) out[i].size = bytes
    else out.splice(i, 1)
    if (before) {
        if (freed > 16e6) before.size = freed
        else out.splice(i - 1, 1)
    } else if (freed > 16e6) {
        out.splice(i, 0, { key: "gap:swap", kind: "gap", role: "gap", cls: "free", name: emptyWords, size: freed, used: -1, locked: false })
    }
    return out
}
