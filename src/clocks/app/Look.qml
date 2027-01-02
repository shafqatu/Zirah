pragma Singleton
import QtQuick
import Zirah.Ui
import Zirah.Clocks

// Zirah Clocks' colours in each theme, from the design's boards (the same
// rules as Zirah Jobs' and Store's): deep cards per page (alarms indigo,
// timers teal, the stopwatch wine), washed cards, the status colours, the
// map's land and sea. Mono stays one bit: black and white, patterns.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool gel: t.style === "gel"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool dark: t.dark === true
    readonly property bool square: t.appRadius === 0
    readonly property color ink: c.text
    readonly property color paper: mono ? c.bg : (dark ? "#1E1E21" : "#FFFFFF")

    // The pages' own colours (the board's CLK, timers and stopwatch)
    readonly property color alarmHue: "#4338CA"
    readonly property color timerHue: "#0F766E"
    readonly property color watchHue: "#9D174D"

    // "Now", ticking every second (the sample's moment in pictures)
    property double now: ClocksApp.sample ? ClocksApp.sampleNow : Date.now()
    property Timer ticker: Timer {
        interval: 1000; repeat: true; running: !ClocksApp.sample
        onTriggered: look.now = Date.now()
    }
    // Ten times a second while the stopwatch runs (its tenths)
    property double fine: now
    property Timer fineTicker: Timer {
        interval: 100; repeat: true; running: !ClocksApp.sample && look.fineWanted
        onTriggered: look.fine = Date.now()
    }
    property bool fineWanted: false

    // Corners
    readonly property real ir: square ? 0 : 8
    readonly property real heroR: square ? 0 : 14
    readonly property real cardR: square ? 0 : 12
    readonly property real pillR: square ? 0 : 10
    readonly property real rowR: square ? 0 : 6

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }

    readonly property color line: mono ? ink : (dark ? c.divider : (classic ? c.divider : rgba("#0F172A", 0.10)))
    readonly property color card: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.05) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.82))))
    readonly property color cardSolid: mono ? paper : (dark ? "#27272B" : (unix ? "#D3D6DE" : "#FFFFFF"))
    readonly property color cardBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.09))))
    readonly property color track: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.12) : (unix ? "#9EA3B2" : (gray ? "#CCCCCC" : rgba("#0F172A", 0.08))))
    readonly property color tile: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.06) : (unix ? "#C3C7D2" : (gray ? "#FFFFFF" : rgba("#0F172A", 0.035))))
    readonly property color accent: mono ? ink : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    readonly property color accentFill: mono ? ink : c.accent
    readonly property color accentSoft: mono ? paper : rgba(c.accent, dark ? 0.18 : 0.10)
    readonly property color night: mono ? ink : (dark ? Qt.rgba(0, 0, 0, 0.35) : (unix ? "#9EA3B2" : rgba("#0F172A", 0.10)))

    // Status: ok, warn, bad, info, none → { ink, fill, soft }
    function tone(kind) {
        if (mono) return { ink: ink, fill: ink, soft: paper }
        const map = {
            ok: { ink: dark ? "#4ADE80" : (unix ? "#2F7D32" : (gray ? "#1E7B1E" : "#15803D")), fill: dark ? "#22C55E" : (unix ? "#2F7D32" : "#16A34A"), base: "#16A34A" },
            warn: { ink: dark ? "#FBBF24" : "#B45309", fill: "#F59E0B", base: "#F59E0B" },
            bad: { ink: dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"), fill: dark ? "#EF4444" : (unix ? "#9B2335" : "#DC2626"), base: "#DC2626" },
            info: { ink: accent, fill: accentFill, base: String(c.accent) },
            none: { ink: c.muted, fill: dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8", base: "#94A3B8" }
        }
        const m = map[kind] || map.none
        return { ink: m.ink, fill: m.fill, soft: kind === "none" ? (dark ? Qt.rgba(1, 1, 1, 0.08) : rgba("#0F172A", 0.06)) : rgba(m.base, dark ? 0.16 : 0.12) }
    }
    // A light card washed in a colour
    function heroOf(h) {
        if (mono) return { a: paper, b: paper, border: ink, ink: ink, mid: ink, soft: paper }
        if (dark) return { a: rgba(h, 0.26), b: rgba(h, 0.12), border: rgba(h, 0.38), ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.12), soft: rgba(h, 0.24) }
        if (unix) return { a: mix(h, "#D3D6DE", 0.85), b: mix(h, "#D3D6DE", 0.9), border: "#5E6373", ink: mix(h, "#1F2330", 0.45), mid: mix(h, "#8A8F9E", 0.35), soft: mix(h, "#D3D6DE", 0.78) }
        if (gray) return { a: mix(h, "#FFFFFF", 0.88), b: mix(h, "#FFFFFF", 0.92), border: "#888888", ink: mix(h, "#000000", 0.35), mid: mix(h, "#808080", 0.15), soft: mix(h, "#FFFFFF", 0.8) }
        return { a: mix(h, "#FFFFFF", gel ? 0.78 : 0.82), b: mix(h, "#FFFFFF", 0.94), border: mix(h, "#FFFFFF", 0.7), ink: mix(h, "#0F172A", 0.3), mid: h, soft: mix(h, "#FFFFFF", 0.85) }
    }
    // A deep card in a colour, with white text
    function deepOf(h) {
        if (mono) return { a: ink, b: ink, text: paper, muted: paper, border: ink, track: Qt.rgba(1, 1, 1, 0.35), chip: "transparent", chipLine: paper }
        if (unix) return { a: mix(h, "#2A2D38", 0.55), b: mix(h, "#2A2D38", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#2A2D38", track: Qt.rgba(1, 1, 1, 0.22), chip: Qt.rgba(1, 1, 1, 0.12), chipLine: Qt.rgba(1, 1, 1, 0.4) }
        if (gray) return { a: mix(h, "#000000", 0.35), b: mix(h, "#000000", 0.35), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#000000", track: Qt.rgba(1, 1, 1, 0.22), chip: Qt.rgba(1, 1, 1, 0.12), chipLine: Qt.rgba(1, 1, 1, 0.4) }
        if (dark) return { a: mix(h, "#18181B", 0.3), b: mix(h, "#18181B", 0.68), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.78), border: Qt.rgba(1, 1, 1, 0.14), track: Qt.rgba(1, 1, 1, 0.16), chip: Qt.rgba(1, 1, 1, 0.1), chipLine: Qt.rgba(1, 1, 1, 0.3) }
        return { a: mix(h, "#0F172A", 0.18), b: mix(h, "#0F172A", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.8), border: "transparent", track: Qt.rgba(1, 1, 1, 0.18), chip: Qt.rgba(1, 1, 1, 0.12), chipLine: Qt.rgba(1, 1, 1, 0.38) }
    }
    // An icon in a small rounded square of its colour
    function iconBox(h) {
        if (mono) return { bg: paper, ink: ink, border: ink }
        if (dark) return { bg: rgba(h, 0.28), ink: mix(h, "#FFFFFF", 0.55), border: "transparent" }
        if (classic) return { bg: mix(h, unix ? "#D3D6DE" : "#FFFFFF", 0.75), ink: mix(h, "#000000", 0.25), border: unix ? "#5E6373" : "#888888" }
        return { bg: mix(h, "#FFFFFF", 0.86), ink: h, border: "transparent" }
    }
    // The world map
    readonly property color sea: mono ? "#FFFFFF" : dark ? Qt.rgba(1, 1, 1, 0.05) : unix ? "#B9C3D6" : gray ? "#C9CCEB" : gel ? "#DCE8F8" : "#E3ECF8"
    readonly property color land: mono ? "#FFFFFF" : dark ? Qt.rgba(1, 1, 1, 0.30) : unix ? "#8F96A8" : gray ? "#9A9A9A" : "#B8C6DA"
    readonly property color nightFill: mono ? Qt.rgba(0, 0, 0, 0.55) : dark ? Qt.rgba(0, 0, 0, 0.42) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.24)

    // Icons (24-unit SVG paths, as on the board)
    readonly property var icons: ({
        alarm: "M12 5.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0-15z M12 9.5v3.5l2.5 1.5 M4.5 4.5L2.5 6.5 M19.5 4.5l2 2",
        timer: "M12 6.5a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M12 10v3.5 M9.5 2.5h5 M18 6l1.5-1.5",
        stopwatch: "M12 6.5a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M12 13.5l3-3 M10 2.5h4 M12 2.5v4",
        world: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
        moon: "M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z",
        sun: "M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 2.5v2 M12 19.5v2 M2.5 12h2 M19.5 12h2 M5.3 5.3l1.4 1.4 M17.3 17.3l1.4 1.4 M5.3 18.7l1.4-1.4 M17.3 6.7l1.4-1.4",
        flag: "M5 21V4 M5 4h11l-2 4 2 4H5",
        laptop: "M5 5h14v10H5z M2.5 19h19",
        lid: "M4 17h16 M6 17l2-9h8l2 9",
        bellOff: "M6 16V11a6 6 0 0 1 9.6-4.8 M18 11v5l2 2H8 M10 21h4 M3 3l18 18",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 21h4",
        reset: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4.5h4.5",
        plus: "M12 5v14 M5 12h14", x: "M6 6l12 12 M18 6L6 18",
        play: "M7 5v14l12-7z", stop: "M7 7h10v10H7z", pause: "M8 5v14 M16 5v14",
        sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6",
        check: "M5 12.5l4.5 4.5L19 7.5", warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        lock: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z",
        power: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
        battery: "M4 8h14v8H4z M20 11v2", batteryLow: "M4 8h14v8H4z M20 11v2 M6 10v4",
        headphones: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15h3v5H4z M17 15h3v5h-3z",
        screen: "M3 5h18v12H3z M8 21h8 M12 17v4",
        user: "M12 11a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4 21c.8-4 4-6 8-6s7.2 2 8 6",
        copy: "M8 8h11v11H8z M5 16V5h11",
        calendar: "M4 6h16v14H4z M4 10h16 M8 3v4 M16 3v4",
        music: "M9 18V6l11-2v12 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        pin: "M12 21s-7-6.2-7-11.5a7 7 0 0 1 14 0C19 14.8 12 21 12 21z M12 7a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        up: "M6 15l6-6 6 6", down: "M6 9l6 6 6-6",
        jobs: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
        back: "M15 5l-7 7 7 7", next: "M9 5l7 7-7 7",
        panel: "M4 4h16v16H4z M4 9h16"
    })

    // ---- times in words
    readonly property var dayNames: [qsTr("Sunday"), qsTr("Monday"), qsTr("Tuesday"), qsTr("Wednesday"), qsTr("Thursday"), qsTr("Friday"), qsTr("Saturday")]
    readonly property var dayShort: [qsTr("Sun"), qsTr("Mon"), qsTr("Tue"), qsTr("Wed"), qsTr("Thu"), qsTr("Fri"), qsTr("Sat")]
    readonly property var monthNames: [qsTr("January"), qsTr("February"), qsTr("March"), qsTr("April"), qsTr("May"), qsTr("June"), qsTr("July"), qsTr("August"), qsTr("September"), qsTr("October"), qsTr("November"), qsTr("December")]
    readonly property var dayLetters: [qsTr("M", "Monday"), qsTr("T", "Tuesday"), qsTr("W", "Wednesday"), qsTr("T", "Thursday"), qsTr("F", "Friday"), qsTr("S", "Saturday"), qsTr("S", "Sunday")]
    function two(n) { return String(n).padStart(2, "0") }
    // A time of day as the person's clock is set ("16:57", or "4:57 pm" with
    // the 12-hour clock: Control Panel › Language & Region), in their digits
    function hm(ms) { return Say.clock(new Date(ms)) }
    // (an hour and minute of no day in particular: a day with every hour)
    function hmOf(h, m) { return Say.clock(new Date(2001, 0, 15, h, m)) }
    function dayStart(ms) { const d = new Date(ms); d.setHours(0, 0, 0, 0); return d.getTime() }
    function daysFrom(ms, now) { return Math.round((dayStart(ms) - dayStart(now)) / 86400000) }
    function longDate(ms) { const d = new Date(ms); return dayNames[d.getDay()] + " " + d.getDate() + " " + monthNames[d.getMonth()] }
    // "tomorrow, Monday 7 December", "today", "Tuesday", "Friday 18 December"
    function dayWords(ms, now, withDate) {
        const n = daysFrom(ms, now)
        if (n === 0) return qsTr("today")
        if (n === 1) return withDate ? qsTr("tomorrow, %1").arg(longDate(ms)) : qsTr("tomorrow")
        if (n < 7) return withDate ? longDate(ms) : dayNames[new Date(ms).getDay()]
        return longDate(ms)
    }
    // "9 h 25 min", "45 min", "2 days"
    function span(ms) {
        const m = Math.max(1, Math.round(Math.abs(ms) / 60000))
        if (m < 60) return qsTr("%1 min").arg(m)
        const h = Math.floor(m / 60), r = m % 60
        if (h < 24) return r ? qsTr("%1 h %2 min").arg(h).arg(r) : qsTr("%1 h").arg(h)
        const d = Math.round(h / 24)
        return d === 1 ? qsTr("1 day") : qsTr("%1 days").arg(d)
    }
    // A timer's time: "6:42", "1:30:00"
    function clockOf(sec) {
        sec = Math.max(0, Math.ceil(sec))
        const h = Math.floor(sec / 3600), m = Math.floor(sec % 3600 / 60), s = sec % 60
        return h > 0 ? h + ":" + two(m) + ":" + two(s) : m + ":" + two(s)
    }
    // The stopwatch's: "12:48.3", "1:02:03.4"
    function watchOf(ms) {
        ms = Math.max(0, ms)
        const tenth = Math.floor(ms / 100) % 10, s = Math.floor(ms / 1000) % 60, m = Math.floor(ms / 60000) % 60, h = Math.floor(ms / 3600000)
        return (h > 0 ? h + ":" + two(m) : String(m)) + ":" + two(s) + "." + tenth
    }
    function plural(n, one, many) { return n === 1 ? one : many.arg(n) }
    // The stopwatch's laps as text (its page's link, and Stopwatch › Copy the Laps as Text)
    function lapsText(sw) {
        const totals = (sw && sw.laps) || []
        let s = qsTr("Lap\tTime\tTotal") + "\n"
        for (let i = 0; i < totals.length; i++)
            s += (i + 1) + "\t" + watchOf(totals[i] - (i > 0 ? totals[i - 1] : 0)) + "\t" + watchOf(totals[i]) + "\n"
        return s
    }
}
