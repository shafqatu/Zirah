.pragma library

// Control Panel › Accounts: the drawings and words its parts share (the
// canvas board "Accounts", must-have B). Icons are 24-unit line drawings.

var icon = {
    mail: "M4 6h16v12H4z M4 7l8 6 8-6",
    calendar: "M4 6h16v14H4z M4 10h16 M8 3v4 M16 3v4",
    person: "M12 4a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M4.5 20c.8-4 3.8-6 7.5-6s6.7 2 7.5 6",
    cloud: "M6 18a4 4 0 0 1-.6-8A6 6 0 0 1 17 8.5a4.5 4.5 0 0 1 1 9.5z",
    key: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z",
    globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
    briefcase: "M4 8h16v11H4z M9 8V6a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v2 M4 13h16",
    computer: "M3 4h18v12H3z M8 20h8 M12 16v4",
    plus: "M12 5v14 M5 12h14",
    star: "M12 3l2.6 5.3 5.9.9-4.3 4.1 1 5.8-5.2-2.7-5.2 2.7 1-5.8-4.3-4.1 5.9-.9z",
    refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4",
    lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z",
    link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
    check: "M5 12.5l4.5 4.5L19 7.5",
    hidden: "M3 3l18 18 M10.6 6.1A9.8 9.8 0 0 1 12 6c6 0 9.5 6 9.5 6a16 16 0 0 1-3 3.7 M6.5 7.6A16 16 0 0 0 2.5 12s3.5 6 9.5 6a9 9 0 0 0 4.2-1",
    browser: "M3 5h18v14H3z M3 9h18",
    bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0",
    folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
    undo: "M9 14L4 9l5-5 M4 9h10a6 6 0 0 1 0 12h-3",
    more: "M6 12h.01 M12 12h.01 M18 12h.01",
    shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4",
    warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
    arrow: "M5 12h14 M13 6l6 6-6 6",
    back: "M19 12H5 M11 6l-6 6 6 6",
    nearby: "M12 12h.01 M8.5 8.5a5 5 0 0 0 0 7 M15.5 8.5a5 5 0 0 1 0 7 M5.5 5.5a9.5 9.5 0 0 0 0 13 M18.5 5.5a9.5 9.5 0 0 1 0 13"
}

// The three parts, with the colours of their apps' icons
var parts = [
    { id: "mail", label: "Mail", d: icon.mail, hue: "#0EA5E9" },
    { id: "calendar", label: "Calendar", d: icon.calendar, hue: "#E11D48" },
    { id: "contacts", label: "Contacts", d: icon.person, hue: "#B45309" },
    // Files' cloud drives (src/clouds, nx-cl): the account's drive in ~/Clouds
    { id: "files", label: "Files", d: icon.folder, hue: "#2563EB" }
]

// The kinds that can bring a drive to Files (iCloud's is experimental)
function hasFiles(kind) {
    return ["google", "microsoft", "nextcloud", "caldav", "icloud", "dropbox", "webdav"].indexOf(kind) >= 0
}
// What an account is called on its card and in the picture: its address,
// or for a cloud drive on a server, the drive's own name (a WebDAV server)
// or the server's host (Nextcloud), so two accounts on one server differ
function accountTitle(a, drive) {
    // (the service gives the server as `server`; accounts.json keeps it in `dav`)
    var server = (a.dav || {}).server || a.server || (drive && drive.server) || ""
    if (a.kind === "webdav") return (drive && drive.name) || hostOf(server) || a.email || a.label || ""
    if ((a.kind === "nextcloud" || a.kind === "caldav") && server) return hostOf(server)
    return a.email || a.label || ""
}
// The account's cloud drive (zirah-clouds' state), or null
function driveOf(a, drives) {
    for (var i = 0; i < (drives || []).length; ++i) if (drives[i].account === a.id) return drives[i]
    return null
}

// Which sign-in a kind's drive uses (AccountsFiles.qml)
function filesKind(kind) {
    return kind === "caldav" ? "nextcloud" : kind
}

// What each kind of account is called and looks like
var kinds = {
    google: { label: "Google", hue: "#2563EB", d: icon.globe },
    microsoft: { label: "Microsoft 365", hue: "#7C3AED", d: icon.briefcase },
    icloud: { label: "iCloud", hue: "#64748B", d: icon.cloud },
    fastmail: { label: "Fastmail", hue: "#0EA5E9", d: icon.mail },
    nextcloud: { label: "Nextcloud", hue: "#16A34A", d: icon.cloud },
    caldav: { label: "Calendar server", hue: "#16A34A", d: icon.cloud },
    mail: { label: "Mail", hue: "#0EA5E9", d: icon.mail },
    webcal: { label: "Web calendar", hue: "#E11D48", d: icon.calendar },
    local: { label: "On this computer", hue: "#0F766E", d: icon.computer },
    dropbox: { label: "Dropbox", hue: "#4F46E5", d: icon.folder },
    webdav: { label: "WebDAV server", hue: "#475569", d: icon.folder }
}
function kind(k) { return kinds[k] || kinds.caldav }

// "2 minutes ago", "at 09:40", "yesterday"
function ago(seconds) {
    if (!seconds) return ""
    var d = Date.now() / 1000 - seconds
    if (d < 60) return "just now"
    if (d < 3600) { var m = Math.round(d / 60); return m === 1 ? "1 minute ago" : m + " minutes ago" }
    if (d < 86400) { var h = Math.round(d / 3600); return h === 1 ? "an hour ago" : h + " hours ago" }
    var days = Math.round(d / 86400)
    return days === 1 ? "yesterday" : days + " days ago"
}

function plural(n, one, many) { return n === 1 ? "1 " + one : n + " " + many }

// "Gym, Birthdays and Holidays"
function andList(names) {
    if (!names.length) return ""
    if (names.length === 1) return names[0]
    return names.slice(0, -1).join(", ") + " and " + names[names.length - 1]
}

// Bytes in words for the traffic bars
function size(bytes) {
    if (bytes < 1000) return Math.round(bytes) + " B"
    if (bytes < 1000 * 1000) return (bytes / 1000).toFixed(bytes < 10000 ? 1 : 0) + " kB"
    return (bytes / 1000 / 1000).toFixed(1) + " MB"
}

// The server's name from a link or an address
function hostOf(text) {
    var s = String(text || "").trim()
    var m = s.match(/^[a-z]+:\/\/([^\/:?#]+)/i)
    if (m) return m[1]
    if (s.indexOf("@") > 0) return s.slice(s.indexOf("@") + 1)
    return s.split("/")[0]
}
