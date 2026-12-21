pragma Singleton
import QtQuick
import Zirah.Ui

// Travel mode's own colours and pictures (boards TravelMode, TravelHome): the
// leather of the suitcase, the blue of the house. The cards and tones under
// them are VirusLook's, as in "Check for viruses".
QtObject {
    id: look
    readonly property var v: VirusLook
    readonly property color leather: "#A8622F"
    readonly property color house: "#2F5F9E"
    readonly property var bag: VirusLook.hue(leather)
    readonly property var home: VirusLook.hue(house)
    readonly property color bagInk: bag.ink
    readonly property color homeInk: home.ink
    readonly property color bagLine: v.mono ? v.ink : v.dk ? v.mix(leather, "#FFFFFF", 0.1) : v.classic ? bag.mid : leather
    readonly property color homeLine: v.mono ? v.ink : v.dk ? v.mix(house, "#FFFFFF", 0.15) : v.classic ? home.mid : house
    readonly property color bagFill: v.mono ? v.paper : bag.wash
    readonly property color homeFill: v.mono ? v.paper : home.wash
    readonly property color stitch: v.mono ? v.ink : v.dk ? v.w(0.22) : bag.line
    readonly property color tile: v.mono ? v.paper : v.dk ? "#2C2C30" : v.unix ? "#D3D6DE" : "#FFFFFF"
    readonly property color dashed: v.mono ? v.ink : v.dk ? v.w(0.28) : v.n(0.28)
    readonly property color okFill: v.mono ? v.ink : v.dk ? "#16A34A" : v.classic ? v.hue(v.green).mid : "#16A34A"
    readonly property color warnSoft: v.mono ? v.paper : v.dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.12) : v.classic ? v.hue(v.amber).wash : "#FFFBEB"
    readonly property color warnLine: v.mono ? v.ink : v.dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.35) : v.classic ? v.hue(v.amber).line : "#FDE68A"

    readonly property var art: ({
        body: v.mono ? v.paper : v.dk ? v.mix(house, "#FFFFFF", 0.12) : v.classic ? home.mid : house,
        line: v.mono ? v.ink : v.dk ? "#D4D4D8" : "#1E293B",
        soft: v.mono ? v.paper : home.soft,
        wood: v.mono ? v.paper : v.dk ? "#7A5A3C" : "#C79A6B",
        glow: v.mono ? v.ink : "#FBBF24",
        sky: v.mono ? v.paper : v.dk ? v.w(0.05) : home.wash,
        paper: v.mono ? v.paper : v.dk ? "#E4E4E7" : "#FFFFFF"
    })
    readonly property var icons: ({
        bag: "M4 8h16v12H4z M9 8V5h6v3 M8 8v12 M16 8v12",
        drive: "M6 3h12v18H6z M10 17h4 M9 7h6",
        eye: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7-10-7-10-7z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
        small: "M4 5h7v6H4z M13 5h7v6h-7z M4 13h7v6H4z M13 13h7v6h-7z",
        clip: "M6 5h12v16H6z M9 3h6v4H9z",
        file: "M6 3h8l4 4v14H6z M14 3v4h4",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 14h10l1-14 M10 11v6 M14 11v6",
        key: "M8 11a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M11 12l9-9 M16 7l3 3",
        mail: "M3 6h18v12H3z M3 7l9 7 9-7",
        cloud: "M7 18a4 4 0 0 1-.5-8A5.5 5.5 0 0 1 17 9.5a4.3 4.3 0 0 1 .5 8.5z",
        power: "M12 3v9 M6.3 6.3a8 8 0 1 0 11.400 0",
        pen: "M4 20l4-1L20 7l-3-3L5 16z M14 7l3 3",
        plus: "M12 5v14 M5 12h14",
        minus: "M5 12h14",
        right: "M9 5l7 7-7 7",
        left: "M15 5l-7 7 7 7",
        down: "M5 9l7 7 7-7",
        home: "M4 11l8-7 8 7v9h-5v-6H9v6H4z",
        again: "M4 12a8 8 0 1 1 2.500 5.800 M4 19v-5h5"
    })

    /** What a password is for on the way, and its tile's colour. */
    function use(u) {
        return ({ ticket: { text: qsTr("Ticket"), hue: "#0369A1" }, hotel: { text: qsTr("Hotel"), hue: "#B45309" }, bank: { text: qsTr("Bank"), hue: "#15803D" },
                  mail: { text: qsTr("Mail"), hue: "#2563EB" }, way: { text: qsTr("On the way"), hue: "#0D9488" }, phone: { text: qsTr("Phone"), hue: "#DB2777" },
                  papers: { text: qsTr("Papers"), hue: "#475569" } })[u] || { text: "", hue: "#64748B" }
    }
    function fill(h) { return v.mono ? v.ink : v.classic ? v.hue(h).mid : h }

    // A ring of keys, as many as there's room for (board "Passwords")
    function keys(n, R, len, from, to) {
        let d = ""
        for (let i = 0; i < n; ++i) {
            const a = from + (to - from) * (n < 2 ? 0 : i / (n - 1)), c = Math.cos(a), s = Math.sin(a), nx = -s * 6, ny = c * 6
            const at = (r) => (90 + r * c).toFixed(1) + " " + (90 + r * s).toFixed(1)
            d += "M" + at(R) + "L" + at(R + len) + " M" + at(R + len - 4) + "l" + nx.toFixed(1) + " " + ny.toFixed(1) + " M" + at(R + len - 11) + "l" + nx.toFixed(1) + " " + ny.toFixed(1) + " "
        }
        return d
    }
    function ring(r) { return "M" + (90 - r) + " 90a" + r + " " + r + " 0 1 0 " + 2 * r + " 0a" + r + " " + r + " 0 1 0 " + -2 * r + " 0z" }

    // Counted things (one has its own words: English has no translation that would pick them)
    function folders(n) { return n === 1 ? qsTr("1 folder") : qsTr("%n folders", "", n) }
    function passwords(n) { return n === 1 ? qsTr("1 password") : qsTr("%n passwords", "", n) }
    function accounts(n) { return n === 1 ? qsTr("1 account") : qsTr("%n accounts", "", n) }
    function mails(n) { return n === 1 ? qsTr("1 mail account") : qsTr("%n mail accounts", "", n) }
    function here(n) { return n === 0 ? qsTr("None are here", "passwords") : n === 1 ? qsTr("1 is here", "passwords") : qsTr("%n are here", "passwords", n) }
}
