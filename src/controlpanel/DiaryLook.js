.pragma library
.import "AiPaint.js" as AiPaint

// What the diary's pages share: the five kinds of entry, each with its own
// sign and colour (the sign carries the meaning in Mono), the steel of the
// locker doors, and their words.

var icons = {
    book: "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h11 M9 8h6",
    rewind: "M4 12a8 8 0 1 0 2.6-5.9 M4 4v4.6h4.6 M12 8v4.5l3 1.8",
    key: "M14.5 4a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M11 12.5L4 19.5V21h3v-2h2v-2h2l1.5-1.5",
    doc: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
    win: "M4 5h16v14H4z M4 9h16",
    stop: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.8 5.8l12.4 12.4",
    globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
    mic: "M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3z M6 11a6 6 0 0 0 12 0 M12 17v4",
    camera: "M3 7h12v10H3z M15 11l6-3v8l-6-3z",
    shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
    up: "M12 20V8 M7 12l5-5 5 5 M5 4h14",
    folder: "M3 6h6l2 2.5h10V19H3z",
    gear: AiPaint.icons.gear, warn: AiPaint.icons.warn, check: AiPaint.icons.check, refresh: AiPaint.icons.restart, cross: AiPaint.icons.cross
}

// {d, ink, fill, soft}: open, file, net, mic, camera, key
function kind(what, t, c) {
    const unixGray = t.style === "unix" || t.style === "gray", dk = !c.mono && t.dark === true
    const h = what === "open" ? (dk ? "#60A5FA" : unixGray ? t.accent : "#2563EB") : what === "file" ? "#16A34A" : what === "net" ? "#0891B2" : what === "key" ? "#7C3AED" : "#EA580C"
    const p = AiPaint.hue(h, t, c)
    return { d: what === "open" ? icons.win : what === "file" ? icons.doc : what === "net" ? icons.globe : what === "key" ? icons.key : what === "camera" ? icons.camera : icons.mic,
             ink: p.ink, soft: p.soft, fill: c.mono ? c.text : dk ? AiPaint.Paint.mix(h, "#FFFFFF", 0.2) : Qt.color(h) }
}

// The locker doors: {face, face2, edge, slot, plate, plateInk, plateEdge, inside, width}
function steel(t, c) {
    if (c.mono) return { face: c.bg, face2: c.bg, edge: c.text, slot: c.text, plate: c.bg, plateInk: c.text, plateEdge: c.text, inside: c.bg, width: 1.5 }
    if (t.dark === true) return { face: "#55585F", face2: "#3A3D43", edge: Qt.rgba(1, 1, 1, 0.18), slot: Qt.rgba(0, 0, 0, 0.5), plate: Qt.rgba(1, 1, 1, 0.12), plateInk: "#F4F4F5", plateEdge: "transparent", inside: "#131417", width: 1 }
    if (t.style === "unix") return { face: "#A6ABBB", face2: "#A6ABBB", edge: "#5E6373", slot: "#5E6373", plate: "#D3D6DE", plateInk: "#1F2330", plateEdge: "#5E6373", inside: "#4A4F60", width: 1 }
    if (t.style === "gray") return { face: "#E3E3E3", face2: "#BDBDBD", edge: "#777777", slot: "#777777", plate: "#FFFFFF", plateInk: "#111111", plateEdge: "#888888", inside: "#555555", width: 1 }
    return { face: "#A9BCD3", face2: "#7F97B4", edge: "#6B84A3", slot: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.45), plate: Qt.rgba(1, 1, 1, 0.85), plateInk: "#0F172A", plateEdge: "transparent", inside: "#1E2B3D", width: 1 }
}

// "Windows app", "Zirah Store", "Debian box"
function kindWords(a) {
    if (a.kind === "windows") return qsTr("Windows app")
    if (a.kind === "flatpak") return qsTr("Zirah Store")
    return boxName(a.system)
}
function boxName(system) {
    const names = { debian: "Debian", ubuntu: "Ubuntu", fedora: "Fedora", arch: "Arch", opensuse: "openSUSE", suse: "openSUSE", alpine: "Alpine", rocky: "Rocky", almalinux: "AlmaLinux" }
    const s = (system || "").toLowerCase()
    for (const key in names) if (s.startsWith(key)) return qsTr("%1 box").arg(names[key])
    return qsTr("Linux box")
}

// Seconds, as a line says them: "40 seconds", "3 min", "2 h 8 min"
function spent(s) {
    s = Math.round(Number(s) || 0)
    if (s < 60) return s === 1 ? qsTr("1 second") : qsTr("%1 seconds").arg(s)
    return minutes(Math.round(s / 60))
}
function minutes(m) {
    m = Math.round(Number(m) || 0)
    if (m < 60) return qsTr("%1 min").arg(m)
    return m % 60 ? qsTr("%1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60) : qsTr("%1 h").arg(m / 60)
}
function files(n) { return n === 1 ? qsTr("1 file") : qsTr("%1 files").arg(n) }
function sites(n) { return n === 0 ? qsTr("no sites") : n === 1 ? qsTr("1 site") : qsTr("%1 sites").arg(n) }

function dateOf(iso) { return new Date(iso + "T12:00:00") }
function isoOf(d) { return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" + String(d.getDate()).padStart(2, "0") }
function daysAgo(iso) { return Math.round((dateOf(isoOf(new Date())).getTime() - dateOf(iso).getTime()) / 86400000) }
// "14:08" from the seconds of a day
function clock(s) { return Math.floor(s / 3600) + ":" + String(Math.floor(s / 60) % 60).padStart(2, "0") }
