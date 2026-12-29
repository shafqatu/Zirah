.pragma library

// Words, numbers and icons for Network's post-quantum keys (Rosenpass, on a
// WireGuard VPN) and Tailscale pages (the canvas boards "Rosenpass" and
// "Tailscale"). NetFormat.js has the ones all of Network's pages share.

const icons = {
    // A shield with a tick: post-quantum
    pq: "M12 2.5l7.5 3v5.5c0 4.6-3.2 8.6-7.5 10-4.3-1.4-7.5-5.4-7.5-10V5.5z M8.5 12.5l2.4 2.4 4.6-4.8",
    // Four devices, joined: a tailnet
    mesh: "M6 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M6 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M8 6h8 M8 18h8 M6 8v8 M18 8v8 M7.6 7.6l8.8 8.8",
    up: "M12 20V9 M7 14l5-5 5 5 M5 4h14",
    dots: "M5 12h.01 M12 12h.01 M19 12h.01",
    desktop: "M3 4h18v12H3z M8 20h8 M12 16v4",
    signOut: "M15 4h4v16h-4 M10 8l-4 4 4 4 M6 12h10",
    door: "M6 3h12v18H6z M14 12h.01",
    relay: "M4 12h4 M16 12h4 M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z",
    stack: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5"
}

// "0:47", "1:13" (seconds)
function mmss(s) {
    s = Math.max(0, Math.round(Number(s) || 0))
    const m = Math.floor(s / 60), r = s % 60
    return m + ":" + (r < 10 ? "0" : "") + r
}

// The add-on's sizes as zirah-updated counts them for people: 38 MB, 1.2 GB (binary)
function mib(b) {
    b = Number(b) || 0
    const m = b / 1048576
    if (m < 1) return qsTr("%1 kB").arg(Math.max(1, Math.round(b / 1024)))
    if (m < 1024) return qsTr("%1 MB").arg(Math.round(m))
    return qsTr("%1 GB").arg(Math.round(m / 102.4) / 10)
}

// "Home server" → "home-server" (a key file's name)
function slug(name) {
    const s = String(name || "").split(" · ")[0].toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "")
    return s || "server"
}

// A tailnet device's system, in plain words (no makers' product names)
function osName(os) {
    const o = String(os || "").toLowerCase()
    return ({ linux: qsTr("Linux"), android: qsTr("Android"), windows: qsTr("Windows"), ios: qsTr("Phone"), macos: qsTr("Computer"),
              freebsd: qsTr("FreeBSD"), openbsd: qsTr("OpenBSD") })[o] || (o ? o : qsTr("Device"))
}

// A tailnet device's picture: a phone, a server, a laptop
function deviceIcon(p, F) {
    const o = String((p && p.os) || "").toLowerCase()
    const n = String((p && p.name) || "").toLowerCase()
    if (o === "android" || o === "ios") return F.icons.phone
    if (/laptop|book|desktop|-pc$|^pc-|workstation/.test(n)) return F.icons.laptop
    if (o === "windows" || o === "macos") return F.icons.laptop
    return F.icons.server
}

// A device's own colour in the lists and the bars (the same one everywhere)
const deviceHues = ["#0F766E", "#64748B", "#7C3AED", "#0891B2", "#D97706", "#DB2777"]
function hueOf(list, id) {
    const i = Math.max(0, (list || []).findIndex((p) => p.id === id))
    return deviceHues[i % deviceHues.length]
}

// What a tailnet device tried to reach here, from its port
function portWords(proto, port) {
    const p = Number(port) || 0
    const pr = String(proto || "tcp").toUpperCase()
    if (p === 53317) return qsTr("tried to send you something (Nearby Share)")
    if (p === 22) return qsTr("tried remote login (SSH, port 22)")
    if (p === 3389) return qsTr("tried remote desktop (port 3389)")
    if (p === 4741) return qsTr("tried remote desktop (port 4741)")
    if (p === 5900 || p === 5901) return qsTr("tried to see your screen (VNC, port %1)").arg(p)
    if (p === 445 || p === 139) return qsTr("tried file sharing (SMB, port %1)").arg(p)
    if (p === 80 || p === 443 || p === 8080 || p === 8443) return qsTr("tried a web page here (port %1)").arg(p)
    if (p === 631) return qsTr("tried printing here (port 631)")
    return qsTr("tried %1 port %2").arg(pr).arg(p)
}
function portIcon(port, F) {
    const p = Number(port) || 0
    if (p === 53317) return F.icons.down
    if (p === 22 || p === 3389 || p === 4741 || p === 5900 || p === 5901) return F.icons.key
    if (p === 631) return F.icons.printer
    return icons.dots
}
