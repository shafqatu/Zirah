pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Doctor's colours in each look, by day and at night (boards DoctorMain,
// DoctorClean, DoctorAround): the tones (ok, warn, bad, info, none), each
// area's own colour (speed orange, space blue, safety teal, disk violet,
// updates sky, internet pink, heat red, the doctor's teal), the cards, tracks
// and hatching, and the line icons. Mono is one ink on one paper.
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
    readonly property bool dk: !mono && t.dark === true
    readonly property color ink: c.text
    readonly property color paper: c.bg
    readonly property color text: c.text
    readonly property color muted: c.muted

    function mix(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    function alpha(a, x) { a = Qt.color(a); return Qt.rgba(a.r, a.g, a.b, x) }

    readonly property real cardR: square ? 0 : c.radius
    readonly property real itemR: square ? 0 : c.itemRadius
    readonly property real pillR: square ? 0 : 10
    readonly property color card: c.card
    readonly property color cardBorder: c.cardBorder
    readonly property color line: c.divider
    readonly property color track: mono ? paper : dk ? Qt.rgba(1, 1, 1, 0.12) : unix ? "#9EA3B2" : gray ? "#CCCCCC" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
    readonly property color accent: mono ? ink : c.accent
    readonly property color accentSoft: mono ? paper : alpha(c.accent, dk ? 0.2 : 0.1)
    readonly property color onAccent: mono ? paper : "#FFFFFF"
    // What can go, hatched on the bars
    readonly property color hatch: mono ? ink : alpha(dk ? "#FFFFFF" : "#0F172A", 0.22)

    // ---- tones: ok, warn, bad, info, none ----
    function toneOf(hex) {
        if (mono) return { ink: ink, fill: ink, soft: paper, line: ink, on: paper }
        return { ink: dk ? mix(hex, "#FFFFFF", 0.3) : mix(hex, "#000000", 0.28), fill: hex, soft: alpha(hex, dk ? 0.18 : 0.12), line: alpha(hex, 0.5), on: "#FFFFFF" }
    }
    readonly property var tones: ({
        ok: toneOf(c.ok), warn: toneOf(c.warn), bad: toneOf(c.bad), info: toneOf(c.accent),
        none: mono ? toneOf("#000000") : { ink: c.muted, fill: dk ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8", soft: dk ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06), line: c.divider, on: "#FFFFFF" }
    })
    function tone(name) { return tones[name] || tones.none }
    // A dot that says a state only by its colour: Mono has one ink, so one that isn't "ok" is hollow
    function dotFill(name) { return mono && name !== "ok" ? "transparent" : tone(name).fill }
    function dotRing(name) { return mono && name !== "ok" ? 1.5 : 0 }

    // ---- each area's own colour ----
    readonly property color cardSolid: unix ? "#C3C7D2" : gray ? "#EEEEEE" : "#FFFFFF"
    function hueOf(hex) {
        if (mono) return { ink: ink, fill: ink, soft: paper, wash: paper, line: ink, deep: ink }
        if (dk) return { ink: mix(hex, "#FFFFFF", 0.35), fill: hex, soft: alpha(hex, 0.22), wash: alpha(hex, 0.11), line: alpha(hex, 0.5), deep: mix(hex, "#FFFFFF", 0.15) }
        if (classic) return { ink: mix(hex, "#1F2330", 0.45), fill: mix(hex, "#8A8F9E", 0.25), soft: mix(hex, cardSolid, 0.72), wash: mix(hex, cardSolid, 0.85), line: unix ? "#5E6373" : "#888888", deep: mix(hex, "#1F2330", 0.5) }
        return { ink: mix(hex, "#0F172A", 0.3), fill: hex, soft: mix(hex, "#FFFFFF", 0.82), wash: mix(hex, "#FFFFFF", 0.93), line: mix(hex, "#FFFFFF", 0.55), deep: mix(hex, "#0F172A", 0.4) }
    }
    readonly property var hues: ({
        speed: hueOf("#F97316"), space: hueOf("#3B82F6"), safety: hueOf("#14B8A6"), disk: hueOf("#8B5CF6"),
        updates: hueOf("#0EA5E9"), net: hueOf("#EC4899"), heat: hueOf("#EF4444"), doc: hueOf("#0D9488")
    })
    // The lent colour (the Lent tag's brass): the owner's note on the repair shop's sidebar
    readonly property var lent: hueOf("#D97706")
    // A finding's area → its colour and icon
    function hue(area) {
        const h = { speed: "speed", startup: "speed", space: "space", copies: "space", temps: "space", disk: "disk", battery: "disk",
                    updates: "updates", safety: "safety", virus: "safety", net: "net", heat: "heat", log: "doc",
                    hardware: "doc", drivers: "updates", firmware: "updates" }[area] || "doc"
        return hues[h]
    }
    function iconOf(area) {
        return icons[{ speed: "gauge", startup: "power", space: "disk", copies: "image", temps: "clock", disk: "disk", battery: "battery",
                       updates: "refresh", safety: "shield", virus: "bug", net: "wifi", heat: "thermo", log: "doc",
                       hardware: "cpu", drivers: "plug", firmware: "firmware" }[area] || "steth"]
    }

    // ---- line icons (24-unit box, PathIcon) ----
    readonly property var icons: ({
        check: "M5 12.5l4.5 4.5L19 7.5",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        info: "M12 3a9 9 0 1 0 0.01 0 M12 11v6 M12 7.5h.01",
        x: "M6 6l12 12 M18 6L6 18",
        clock: "M12 3a9 9 0 1 0 0.01 0 M12 7v5l3 2",
        lock: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3",
        undo: "M9 14L4 9l5-5 M4 9h10a6 6 0 0 1 0 12h-3",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        arrow: "M5 12h14 M13 6l6 6-6 6",
        back: "M19 12H5 M11 6l-6 6 6 6",
        down: "M6 9l6 6 6-6",
        up: "M6 15l6-6 6 6",
        friend: "M8.5 4.5a3.2 3.2 0 1 0 0.01 0 M2.5 20c.6-3.4 2.9-5.2 6-5.2s5.4 1.8 6 5.2 M16 6a2.8 2.8 0 1 0 0.01 0 M15.6 14.9c2.9-.3 5.2 1.3 5.9 4.6",
        refresh: "M4 12a8 8 0 0 1 14-5.3L20 9 M20 4v5h-5 M20 12a8 8 0 0 1-14 5.3L4 15 M4 20v-5h5",
        gauge: "M4 16a8 8 0 1 1 16 0 M12 16l4-5",
        disk: "M4 6h16v12H4z M4 13h16 M8 16h.01",
        shield: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5",
        battery: "M3 8h15v8H3z M21 11v2 M6 11v2 M9 11v2",
        wifi: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
        sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a7.5 7.5 0 0 1 0 11",
        printer: "M7 9V4h10v5 M5 9h14v7h-2 M7 16H5V9 M7 13h10v7H7z",
        thermo: "M10 4a2 2 0 0 1 4 0v9.5a4 4 0 1 1-4 0z M12 10v6",
        memory: "M4 7h16v10H4z M8 7v10 M12 7v10 M16 7v10 M2 10h2 M2 14h2 M20 10h2 M20 14h2",
        cpu: "M7 7h10v10H7z M10 10h4v4h-4z M9 3v4 M15 3v4 M9 17v4 M15 17v4 M3 9h4 M3 15h4 M17 9h4 M17 15h4",
        backup: "M12 3v10 M8 9l4 4 4-4 M4 15v4h16v-4",
        box: "M4 8l8-4 8 4v8l-8 4-8-4z M4 8l8 4 8-4 M12 12v8",
        image: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 9.5h.01",
        doc: "M6 3h8l4 4v14H6z M14 3v4h4",
        film: "M4 5h16v14H4z M8 5v14 M16 5v14 M4 9h4 M4 15h4 M16 9h4 M16 15h4",
        zip: "M6 3h12v18H6z M12 3v2 M12 7v2 M12 11v2 M11 15h2v3h-2z",
        model: "M12 3l2.2 5.3L20 9l-4.5 3.8L17 19l-5-3-5 3 1.5-6.2L4 9l5.8-.7z",
        globe: "M12 3a9 9 0 1 0 0.01 0 M3 12h18 M12 3c2.5 2.6 3.5 5.6 3.5 9s-1 6.4-3.5 9c-2.5-2.6-3.5-5.6-3.5-9s1-6.4 3.5-9",
        router: "M4 14h16v5H4z M8 16.5h.01 M12 16.5h.01 M7 14l-2-6 M17 14l2-6 M9.5 9.5a4 4 0 0 1 5 0",
        laptop: "M5 5h14v10H5z M3 19h18",
        vpn: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M10 11V9.5a2 2 0 0 1 4 0V11 M9 11h6v4H9z",
        names: "M4 6h16 M4 12h10 M4 18h7 M17 15l3 3-3 3",
        mic: "M9 4a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0 M12 18v3",
        bug: "M9 7a3 3 0 0 1 6 0 M7 9h10v6a5 5 0 0 1-10 0z M12 9v11 M3 13h4 M17 13h4 M4 8l3 2 M20 8l-3 2 M4 19l3-2 M20 19l-3-2",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0",
        calendar: "M4 6h16v14H4z M4 10h16 M8 3v4 M16 3v4",
        plug: "M9 3v5 M15 3v5 M6 8h12v4a6 6 0 0 1-12 0z M12 18v3",
        star: "M12 3l2.6 5.6 6.1.7-4.5 4.2 1.2 6-5.4-3-5.4 3 1.2-6-4.5-4.2 6.1-.7z",
        folder: "M3 6h7l2 2h9v11H3z",
        eye: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0.01 0",
        steth: "M6 3v5a4 4 0 0 0 8 0V3 M10 12v3a5 5 0 0 0 10 0v-2.5 M20 8.5a2 2 0 1 0 0.01 0",
        power: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
        search: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M16 16l4.5 4.5",
        heart: "M3 12h4l2-5 4 10 2-5h6",
        // The repair shop's pages (Lend it safely): a part's chip, firmware (a chip with an arrow up), keys, a key
        firmware: "M7 7h10v10H7z M9 3v4 M15 3v4 M9 17v4 M15 17v4 M3 9h4 M3 15h4 M17 9h4 M17 15h4 M12 14.5v-5 M10 11.5l2-2 2 2",
        keyboard: "M3 7h18v10H3z M7 10.5h.01 M10.5 10.5h.01 M14 10.5h.01 M17.5 10.5h.01 M8 14h8",
        key: "M7 9a4 4 0 1 0 0.01 0 M11 13h10 M18 13v3 M21 13v2",
        screen: "M4 5h16v11H4z M9 20h6 M12 16v4"
    })

    // The sidebar's pages, in its order (board DoctorMain): id, label, icon. A repair shop's own
    // account (Lend it safely, the Repair shop preset: Shop) has its pages instead (board LendDesktop)
    readonly property var pages: Shop.on ? shopPages : ThisComputer.stick ? stickPages : ownPages
    // Trying Zirah from the install stick: the check of this computer first (board PcCheck)
    readonly property var stickPages: [
        { id: "computer", label: qsTr("This computer"), icon: icons.laptop },
        { id: "net", label: qsTr("Internet & sound"), icon: icons.wifi }
    ]
    readonly property var shopPages: [
        { id: "checkup", label: qsTr("Check-up"), icon: icons.steth },
        { id: "hardware", label: qsTr("Hardware"), icon: icons.cpu, on: Shop.tests },
        { id: "drivers", label: qsTr("Drivers"), icon: icons.plug, on: Shop.addons },
        { id: "firmware", label: qsTr("Firmware"), icon: icons.firmware, on: Shop.firmware },
        { id: "log", label: qsTr("Doctor’s log"), icon: "M5 4h11l3 3v13H5z M8 10h8 M8 14h8 M8 18h5" }
    ].filter((p) => p.on !== false)
    readonly property var ownPages: [
        { id: "checkup", label: qsTr("Check-up"), icon: icons.steth },
        { id: "speed", label: qsTr("Speed"), icon: icons.gauge },
        { id: "startup", label: qsTr("Start-up"), icon: icons.power },
        { id: "space", label: qsTr("Space", "room on the disk"), icon: icons.disk },
        { id: "safety", label: qsTr("Safety"), icon: icons.shield },
        { id: "repair", label: qsTr("Updates & repair"), icon: icons.refresh },
        { id: "health", label: qsTr("Disk & battery"), icon: icons.battery },
        { id: "net", label: qsTr("Internet & sound"), icon: icons.wifi },
        { id: "computer", label: qsTr("This computer"), icon: icons.laptop },
        { id: "log", label: qsTr("Doctor’s log"), icon: "M5 4h11l3 3v13H5z M8 10h8 M8 14h8 M8 18h5" }
    ]
    // Pages that live under another's sidebar row
    function rowOf(page) { return ({ monthly: "checkup", copies: "space", temps: "space" })[page] || page }
}
