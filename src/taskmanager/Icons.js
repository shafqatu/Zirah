.pragma library

// Icons for rows: Zirah's own apps and well-known ones get theirs; other
// apps, background tasks and system parts get a generic one.
var apps = {
    "org.zirah.Files": { fg: "#1D4ED8", bg: "#DBEAFE", d: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z" },
    "org.zirah.Notes": { fg: "#B45309", bg: "#FEF3C7", d: "M6 3h9l4 4v14H6z M9 11h7 M9 15h7" },
    "org.zirah.Terminal": { fg: "#1E293B", bg: "#E2E8F0", d: "M4 5h16v14H4z M7 10l3 2-3 2 M12 15h5" },
    "org.zirah.ControlPanel": { fg: "#334155", bg: "#E2E8F0", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z" },
    "org.zirah.TaskManager": { fg: "#15803D", bg: "#DCFCE7", d: "M3 12h4l3-8 4 16 3-8h4" },
    "org.zirah.Console": { fg: "#E2E8F0", bg: "#1E293B", d: "M4 5h16v14H4z M7 10l3 2-3 2 M12 15h5" },
    "org.zirah.DiskUsage": { fg: "#A16207", bg: "#FEF9C3", d: "M12 3a9 9 0 1 0 9 9h-9z M14 3.2A9 9 0 0 1 20.8 10H14z" },
    "firefox-esr": { fg: "#C2410C", bg: "#FFEDD5", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9" }
}
var app = { fg: "#475569", bg: "#F1F5F9", d: "M4 5h16v14H4z M4 9h16" }
var background = { fg: "#7E22CE", bg: "#F3E8FF", d: "M12 6v6l4 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z" }
var system = { fg: "#334155", bg: "#F1F5F9", d: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3" }

function forRow(appId, category) {
    if (appId && apps[appId]) return apps[appId]
    if (category === "apps") return app
    if (category === "background") return background
    return system
}
