pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Contacts' colours in each theme, from the design's boards (the same
// rules as Zirah Jobs' and Store's): washed top cards, cards on the page,
// status colours, lines between rows, faces. Mono stays one bit: black and
// white, no colours.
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
    readonly property color muted: c.muted
    readonly property color paper: mono ? c.bg : (dark ? "#1E1E21" : "#FFFFFF")

    // Corners
    readonly property real ir: square ? 0 : 8
    readonly property real heroR: square ? 0 : 12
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
    readonly property color accent: mono ? ink : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    readonly property color accentFill: mono ? ink : c.accent
    readonly property color accentSoft: mono ? paper : rgba(c.accent, dark ? 0.18 : 0.10)
    readonly property color selBg: mono ? ink : (glass || dark ? rgba(c.accent, 0.28) : (classic ? t.cSelBg : rgba(c.accent, 0.13)))
    readonly property color selInk: mono ? paper : (classic ? t.cSelText : (dark ? "#FFFFFF" : mix(c.accent, "#0F172A", 0.35)))
    readonly property color star: mono ? ink : "#F59E0B"
    readonly property color cake: mono ? ink : "#DB2777"
    readonly property color dim: Qt.rgba(0, 0, 0, mono ? 0 : (dark ? 0.45 : 0.28))

    // Status: ok, warn, bad, info, none → { ink, fill, soft, line }
    function tone(kind) {
        if (mono) return { ink: ink, fill: ink, soft: paper, line: ink }
        const map = {
            ok: { ink: dark ? "#4ADE80" : (unix ? "#2F7D32" : (gray ? "#1E7B1E" : "#15803D")), fill: dark ? "#22C55E" : (unix ? "#2F7D32" : "#16A34A"), base: "#16A34A" },
            warn: { ink: dark ? "#FBBF24" : "#B45309", fill: "#F59E0B", base: "#F59E0B" },
            bad: { ink: dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"), fill: dark ? "#EF4444" : (unix ? "#9B2335" : "#DC2626"), base: "#DC2626" },
            info: { ink: accent, fill: accentFill, base: String(c.accent) },
            none: { ink: c.muted, fill: dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8", base: "#94A3B8" }
        }
        const m = map[kind] || map.none
        return { ink: m.ink, fill: m.fill, soft: kind === "none" ? (dark ? Qt.rgba(1, 1, 1, 0.08) : rgba("#0F172A", 0.06)) : rgba(m.base, dark ? 0.16 : (classic ? 0.20 : 0.10)),
                 line: rgba(m.base, dark ? 0.35 : 0.30) }
    }

    // A light card washed in a colour (the person's top card)
    function heroOf(h) {
        if (mono) return { a: paper, b: paper, border: ink, ink: ink, soft: paper }
        if (dark) return { a: rgba(h, 0.26), b: rgba(h, 0.10), border: rgba(h, 0.38), ink: mix(h, "#FFFFFF", 0.45), soft: rgba(h, 0.24) }
        if (unix) return { a: mix(h, "#D3D6DE", 0.82), b: mix(h, "#D3D6DE", 0.9), border: "#5E6373", ink: mix(h, "#1F2330", 0.45), soft: mix(h, "#D3D6DE", 0.78) }
        if (gray) return { a: mix(h, "#FFFFFF", 0.86), b: mix(h, "#FFFFFF", 0.92), border: "#888888", ink: mix(h, "#000000", 0.35), soft: mix(h, "#FFFFFF", 0.8) }
        return { a: mix(h, "#FFFFFF", gel ? 0.76 : 0.8), b: mix(h, "#FFFFFF", 0.95), border: mix(h, "#FFFFFF", 0.7), ink: mix(h, "#0F172A", 0.3), soft: mix(h, "#FFFFFF", 0.85) }
    }
    // A chip in an address book's colour
    function chipOf(h) {
        if (mono) return { bg: paper, ink: ink, dot: ink, border: ink }
        const w = heroOf(h)
        return { bg: dark ? rgba(h, 0.22) : w.soft, ink: w.ink, dot: h, border: classic ? w.border : "transparent" }
    }
    // A face's colour when there's no picture
    function faceBg(h) {
        if (mono) return ink
        if (classic) return mix(h || "#64748B", "#000000", 0.15)
        return h || "#64748B"
    }

    // Icons (24-unit SVG paths, as on the boards)
    readonly property var icons: ({
        plus: "M12 5v14 M5 12h14",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        people: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M3 20c0-3.3 2.7-6 6-6s6 2.7 6 6 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14c2 .7 3 2.8 3 6",
        star: "M12 3l2.8 5.8 6.2.9-4.5 4.4 1 6.2L12 17.4l-5.5 2.9 1-6.2L3 9.7l6.2-.9z",
        person: "M12 4a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M4.5 20c.8-4 3.8-6 7.5-6s6.7 2 7.5 6",
        briefcase: "M4 8h16v11H4z M9 8V5h6v3 M4 13h16",
        home: "M4 11l8-7 8 7 M6 10v10h12V10 M10 20v-6h4v6",
        system: "M4 5h16v11H4z M8 20h8 M12 16v4",
        cloud: "M7 18h10a4 4 0 0 0 .6-8A6 6 0 0 0 6 9.5 4.3 4.3 0 0 0 7 18z",
        cake: "M5 21h14 M6 21v-7h12v7 M12 14V9 M12 9c-1.2 0-2-.8-2-2s2-3.5 2-3.5 2 2.3 2 3.5-.8 2-2 2z",
        lock: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z",
        hidden: "M4 6h16v12H4z M4 7l8 6 8-6 M3 3l18 18",
        mail: "M4 6h16v12H4z M4 7l8 6 8-6",
        nearby: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
        calendar: "M4 6h16v14H4z M4 10h16 M8 3v4 M16 3v4",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
        send: "M4 12l16-8-6 16-2.5-6.5z M11.5 13.5L20 4",
        pen: "M4 20l4-1 11-11-3-3L5 16z M14 7l3 3",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        photo: "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15 9h.01",
        camera: "M4 8h3l2-3h6l2 3h3v11H4z M12 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        merge: "M6 4v5a6 6 0 0 0 6 6h6 M14 11l4 4-4 4 M18 4v5",
        imp: "M12 3v12 M7 10l5 5 5-5 M4 17v3h16v-3",
        exp: "M12 15V3 M7 8l5-5 5 5 M4 17v3h16v-3",
        dup: "M8 8h11v11H8z M5 16V5h11",
        check: "M5 12.5l4.5 4.5L19 7.5",
        x: "M6 6l12 12 M18 6L6 18",
        more: "M5 12h.01 M12 12h.01 M19 12h.01",
        caret: "M6 9l6 6 6-6",
        chevron: "M9 6l6 6-6 6",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
        cert: "M4 4h16v11H4z M8 8h8 M8 11h5 M15 15l-1.5 6 2.5-1.5 2.5 1.5-1.5-6",
        laptop: "M5 6h14v9H5z M3 18h18",
        phone: "M8 3h8v18H8z M11 18h2",
        refresh: "M20 11a8 8 0 0 0-14.5-4.5L4 8 M4 4v4h4 M4 13a8 8 0 0 0 14.5 4.5L20 16 M20 20v-4h-4",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h.01"
    })

    // An address book's icon, from where it lives
    function bookIcon(book) {
        if (!book) return icons.people
        if (book.source === "local") return icons.system
        const n = (book.name || "").toLowerCase()
        if (n.indexOf("work") >= 0 || book.accountKind === "microsoft") return icons.briefcase
        if (n.indexOf("family") >= 0 || n.indexOf("home") >= 0) return icons.home
        return icons.person
    }

    // ---- dates in words
    readonly property var monthNames: [qsTr("January"), qsTr("February"), qsTr("March"), qsTr("April"), qsTr("May"), qsTr("June"), qsTr("July"),
                                        qsTr("August"), qsTr("September"), qsTr("October"), qsTr("November"), qsTr("December")]
    readonly property var monthShort: [qsTr("Jan"), qsTr("Feb"), qsTr("Mar"), qsTr("Apr"), qsTr("May"), qsTr("Jun"), qsTr("Jul"), qsTr("Aug"), qsTr("Sep"), qsTr("Oct"), qsTr("Nov"), qsTr("Dec")]
    readonly property var dayShort: [qsTr("Sun"), qsTr("Mon"), qsTr("Tue"), qsTr("Wed"), qsTr("Thu"), qsTr("Fri"), qsTr("Sat")]
    function plural(n, one, many) { return n === 1 ? one : many.arg(n) }
    function clock(ms) { const d = new Date(ms); return String(d.getHours()).padStart(2, "0") + ":" + String(d.getMinutes()).padStart(2, "0") }
    function sameDay(a, b) { const x = new Date(a), y = new Date(b); return x.getFullYear() === y.getFullYear() && x.getMonth() === y.getMonth() && x.getDate() === y.getDate() }
    // "Tue 8 Dec, 14:00"
    function eventWhen(ms, allDay) {
        const d = new Date(ms)
        const day = dayShort[d.getDay()] + " " + d.getDate() + " " + monthShort[d.getMonth()]
        return allDay ? day : day + ", " + clock(ms)
    }
    // "Today, 09:12", "Yesterday, 17:40", "3 Dec, 10:05", "3 Dec 2025"
    function whenWritten(ms) {
        if (!ms) return ""
        const now = Date.now()
        if (sameDay(ms, now)) return qsTr("Today, %1").arg(clock(ms))
        if (sameDay(ms, now - 86400000)) return qsTr("Yesterday, %1").arg(clock(ms))
        const d = new Date(ms)
        if (d.getFullYear() === new Date(now).getFullYear()) return d.getDate() + " " + monthShort[d.getMonth()] + ", " + clock(ms)
        return d.getDate() + " " + monthShort[d.getMonth()] + " " + d.getFullYear()
    }
    // "12 February", "12 February 1990"
    function birthdayText(b) {
        if (!b) return ""
        let y = 0, m = 0, d = 0
        if (b.startsWith("--")) { m = parseInt(b.substr(2, 2)); d = parseInt(b.substr(5, 2)) }
        else { y = parseInt(b.substr(0, 4)); m = parseInt(b.substr(5, 2)); d = parseInt(b.substr(8, 2)) }
        if (!m || !d) return b
        return d + " " + monthNames[m - 1] + (y > 1800 ? " " + y : "")
    }
    function birthdayHasYear(b) { return !!b && !b.startsWith("--") && parseInt(b.substr(0, 4)) > 1800 }
    // "today", "tomorrow", "in 12 days", "in 10 weeks"
    function inDays(n) {
        if (n === undefined || n === null) return ""
        if (n === 0) return qsTr("today")
        if (n === 1) return qsTr("tomorrow")
        if (n < 21) return qsTr("in %1 days").arg(n)
        if (n < 100) return qsTr("in %1 weeks").arg(Math.round(n / 7))
        return qsTr("in %1 months").arg(Math.round(n / 30.4))
    }
    // "12 Feb", "12 February 1990", "1990-02-12", "--02-12" typed → "1990-02-12" / "--02-12"; "" when it can't be read
    function parseBirthday(text) {
        // (digits as Urdu and Pashto write them read as 0–9; month names in their letters too)
        const s = (text || "").trim().replace(/[\u06F0-\u06F9]/g, d => String(d.charCodeAt(0) - 0x06F0)).replace(/[\u0660-\u0669]/g, d => String(d.charCodeAt(0) - 0x0660)).replace(/[\u0966-\u096F]/g, d => String(d.charCodeAt(0) - 0x0966))
                                     .replace(/[\u0660-\u0669]/g, d => String(d.charCodeAt(0) - 0x0660))
        if (!s) return ""
        let m = s.match(/^(\d{4})-(\d{1,2})-(\d{1,2})$/)
        if (m) return m[1] + "-" + m[2].padStart(2, "0") + "-" + m[3].padStart(2, "0")
        m = s.match(/^--(\d{1,2})-(\d{1,2})$/)
        if (m) return "--" + m[1].padStart(2, "0") + "-" + m[2].padStart(2, "0")
        m = s.match(/^(\d{1,2})[\s./-]+([A-Za-zÀ-ɏ\u0600-\u06FF]+|\d{1,2})\.?(?:[\s,،./-]+(\d{4}))?$/)
        if (!m) return null
        let month = parseInt(m[2])
        if (isNaN(month)) {
            const w = m[2].toLowerCase()
            month = 0
            for (let i = 0; i < 12; ++i)
                if (monthNames[i].toLowerCase() === w || monthNames[i].toLowerCase().startsWith(w.substr(0, 3)) || monthShort[i].toLowerCase() === w.substr(0, 3)) { month = i + 1; break }
        }
        const day = parseInt(m[1])
        if (!month || month > 12 || !day || day > 31) return null
        const mm = String(month).padStart(2, "0"), dd = String(day).padStart(2, "0")
        return m[3] ? m[3] + "-" + mm + "-" + dd : "--" + mm + "-" + dd
    }
}
