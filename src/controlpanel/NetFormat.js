.pragma library

// Words and numbers for Network's VPN, Hotspot, Metered networks and Data
// used pages: sizes, how long ago, dates, the icons they share.

// 182 MB, 3.2 GB, 940 kB (decimal, as phone plans count)
function bytes(b) {
    b = Number(b) || 0
    if (b < 1000) return qsTr("%1 B").arg(Math.round(b))
    const units = [qsTr("kB"), qsTr("MB"), qsTr("GB"), qsTr("TB")]
    let v = b / 1000, i = 0
    while (v >= 1000 && i < units.length - 1) { v /= 1000; ++i }
    const shown = v >= 100 || (i === 0 && v >= 10) ? Math.round(v) : Math.round(v * 10) / 10
    return shown.toLocaleString(Qt.locale(), "f", shown % 1 === 0 ? 0 : 1) + " " + units[i]
}

// 42 min, 2 h 5 min, 3 days (seconds)
function span(s) {
    s = Math.max(0, Math.round(Number(s) || 0))
    if (s < 60) return qsTr("%1 s").arg(s)
    const m = Math.floor(s / 60)
    if (m < 60) return qsTr("%1 min").arg(m)
    const h = Math.floor(m / 60)
    if (h < 24) return m % 60 ? qsTr("%1 h %2 min").arg(h).arg(m % 60) : qsTr("%1 h").arg(h)
    const d = Math.floor(h / 24)
    return d === 1 ? qsTr("1 day") : qsTr("%1 days").arg(d)
}

function nowSecs() { return Date.now() / 1000 }
// How long since an epoch time in seconds ("" if unknown)
function since(t) { return t > 0 ? span(nowSecs() - t) : "" }
// "just now", "5 min", "2 days"
function sinceWords(t) {
    if (!(t > 0)) return ""
    const s = nowSecs() - t
    return s < 60 ? qsTr("just now") : span(s)
}

// "12 Nov" from "2026-11-12" or a Date
function day(d) {
    if (!d) return ""
    const x = typeof d === "string" ? new Date(d + "T12:00:00") : d
    return x.toLocaleDateString(Qt.locale(), "d MMM")
}
function clock(t) { return t > 0 ? new Date(t * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") : "" }
function dateOf(t) { return t > 0 ? new Date(t * 1000).toLocaleDateString(Qt.locale(), "d MMM yyyy") : "" }
// "12th", for a plan's start day
function nth(n) {
    const s = (n % 10 === 1 && n !== 11) ? qsTr("st") : (n % 10 === 2 && n !== 12) ? qsTr("nd") : (n % 10 === 3 && n !== 13) ? qsTr("rd") : qsTr("th")
    return n + s
}

// A country's name from its two letters ("GB" → United Kingdom), or the letters
function country(code) {
    if (!code) return ""
    const loc = Qt.locale("en_" + code)
    return loc.name === "en_" + code && loc.nativeTerritoryName ? loc.nativeTerritoryName : code
}

// The line icons these pages share (24-unit boxes, as on the boards)
const icons = {
    shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
    vpn: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M10 11.5V10a2 2 0 0 1 4 0v1.5 M9 11.5h6v4H9z",
    lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z",
    globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
    laptop: "M5 5h14v10H5z M2.5 18.5h19",
    server: "M4 4h16v6H4z M4 14h16v6H4z M8 7h.01 M8 17h.01",
    file: "M6 3h8l4 4v14H6z M14 3v4h4 M9 13h6 M9 17h4",
    qr: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h2v2h-2z M18 18h2v2h-2z M18 14h2 M14 18h2",
    type: "M3 6h18v12H3z M7 10h.01 M11 10h.01 M15 10h.01 M7 14h10",
    camera: "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
    area: "M4 8V4h4 M16 4h4v4 M20 16v4h-4 M8 20H4v-4",
    picture: "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15 9h.01",
    power: "M12 3v8 M6.4 6.6a8 8 0 1 0 11.2 0",
    wifi: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
    phone: "M8 3h8v18H8z M11.5 18h1",
    tablet: "M5 3h14v18H5z M11.5 18h1",
    plug: "M9 3v5 M15 3v5 M7 8h10v3a5 5 0 0 1-10 0z M12 16v5",
    usb: "M12 21V5 M9 7l3-3 3 3 M12 15l-4-2.5V10 M12 13l4-2.5V8 M7 9h2v2H7z M15 6h2v2h-2z",
    adapter: "M7 9h10v11H7z M10 9V4h4v5 M10 13h4",
    hotspot: "M12 12h.01 M8.5 15.5a5 5 0 0 1 0-7 M15.5 8.5a5 5 0 0 1 0 7 M5.6 18.4a9 9 0 0 1 0-12.8 M18.4 5.6a9 9 0 0 1 0 12.8",
    gauge: "M3.5 17a8.5 8.5 0 0 1 17 0 M12 17l4-5.5 M6.5 17h.01 M17.5 17h.01",
    check: "M5 12.5l4.5 4.5L19 7.5",
    cross: "M6 6l12 12 M18 6L6 18",
    pause: "M9 5v14 M15 5v14",
    arrow: "M5 12h14 M13 6l6 6-6 6",
    block: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.6 5.6l12.8 12.8",
    eye: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
    eyeOff: "M3 3l18 18 M10.6 6.1A10.6 10.6 0 0 1 12 6c6.4 0 10 6 10 6a17 17 0 0 1-3 3.6 M6.6 6.6C3.8 8.4 2 12 2 12s3.6 7 10 7a9.7 9.7 0 0 0 5.4-1.6 M9.9 9.9a3 3 0 0 0 4.2 4.2",
    copy: "M8 8h12v12H8z M16 8V4H4v12h4",
    refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5",
    clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
    battery: "M3 8h15v8H3z M21 11v2 M5.5 10.5h5v3h-5z",
    printer: "M7 9V4h10v5 M5 9h14v7H5z M8 14h8v6H8z",
    warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
    info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
    names: "M4 6h16 M4 12h16 M4 18h10",
    down: "M12 4v11 M7 10l5 5 5-5 M5 20h14",
    plus: "M12 5v14 M5 12h14",
    key: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z",
    chevron: "M9 6l6 6-6 6",
    router: "M4 14h16v6H4z M8 17h.01 M12 17h.01 M9 10a4 4 0 0 1 6 0 M6.5 7.5a7.5 7.5 0 0 1 11 0",
    house: "M4 11l8-7 8 7v9H4z M10 20v-5h4v5",
    train: "M6 4h12v11H6z M6 11h12 M9 18l-2 3 M15 18l2 3 M9 14h.01 M15 14h.01",
    bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 21h4",
    question: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M9.5 9.5a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6v.6 M12 17h.01",
    swap: "M4 12h16 M8 8l-4 4 4 4 M16 8l4 4-4 4",
    apps: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z",
    trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
    sliders: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M16 5v4 M10 15v4",
    calendar: "M4 6h16v14H4z M4 10h16 M8 3v5 M16 3v5"
}

// A network's own picture: a phone, a cable, a house…
function netIcon(n) {
    if (!n) return icons.wifi
    if (n.guess === "usb" || n.kind === "usb") return icons.usb
    if ((n.guess || "").indexOf("phone") === 0 || n.kind === "mobile") return icons.phone
    if (n.kind === "wired") return icons.plug
    return icons.wifi
}
