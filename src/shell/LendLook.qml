pragma Singleton
import QtQuick
import Zirah.Ui

// Lend it safely's colours in each look (the boards' "ln" palette): brass for
// everything that says "lent", steel for what stays locked, the vault door,
// and the cards and tones the boards draw with. Day and night follow Theme.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool square: c.square === true

    readonly property color brass: "#B7791F"
    readonly property color brass2: "#E3B04B"
    // Mono's ink: black by day, white at night
    readonly property color pen: c.text
    readonly property color paper: c.bg

    // a, with k of b over it
    function mix(a, b, k) { return Qt.tint(a, Qt.alpha(b, k)) }

    // Words and small signs in brass, the soft brass behind them, brass itself
    readonly property color ink: mono ? pen : dark ? mix(brass2, "#FFFFFF", 0.2) : mix(brass, "#000000", 0.25)
    readonly property color fill: mono ? pen : brass
    readonly property color soft: mono ? paper : Qt.alpha(brass, dark ? 0.22 : 0.13)

    // The Lent tag (the top bar's, the lock's, the cards')
    readonly property color tagTop: mono ? pen : unix ? "#C9A24A" : gray ? "#E8C766" : brass2
    readonly property color tagBottom: mono ? pen : unix ? "#C9A24A" : gray ? "#E8C766" : brass
    readonly property color tagInk: mono ? paper : classic ? "#1F1400" : "#FFFFFF"
    readonly property color tagBorder: mono ? pen : classic ? "#5C4300" : Qt.rgba(1, 1, 1, 0.35)
    readonly property bool tagShadow: !mono && !classic
    readonly property real tagRadius: square ? 0 : 11

    // The key badge (the sheets' heads)
    readonly property color badgeTop: mono ? paper : brass2
    readonly property color badgeBottom: mono ? paper : brass
    readonly property color badgeInk: mono ? pen : "#FFFFFF"
    readonly property bool badgeShadow: !mono && !classic

    // What stays yours: the icon dimmed under a steel lock
    readonly property real sealOpacity: mono ? 1 : 0.55
    readonly property color lockTop: mono ? pen : "#C9D3DE"
    readonly property color lockMid: mono ? pen : "#7B8A9C"
    readonly property color lockBottom: mono ? pen : "#4A5868"
    readonly property color lockInk: mono ? paper : "#FFFFFF"
    readonly property color lockBorder: mono ? paper : (dark ? "#1F2937" : "#FFFFFF")
    readonly property real lockBorderWidth: mono ? 1 : 1.5

    // The vault door (Switching)
    readonly property var vault: mono
        ? { p1: paper, p2: paper, p3: paper, r1: paper, r2: paper, line: pen, bolt: paper, ring: pen, spoke: pen, knob: paper, hub: pen }
        : { p1: "#E2E8F0", p2: "#94A3B8", p3: "#475569", r1: "#64748B", r2: "#1E293B", line: Qt.rgba(0, 0, 0, 0.45), bolt: "#CBD5E1",
            ring: Qt.rgba(1, 1, 1, 0.35), spoke: "#334155", knob: "#E3B04B", hub: "#B7791F" }

    // The time ring's track, the lanes' and bars' ground
    readonly property color track: mono ? paper : dark ? Qt.rgba(1, 1, 1, 0.12) : unix ? "#9EA3B2" : gray ? "#CCCCCC" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)

    // A big card of the shell's own (the Lend sheet, Hello, the note)
    readonly property real sheetRadius: Math.max(t.popRadius, square ? 0 : 14)
    readonly property real radius: c.radius
    readonly property real itemRadius: c.itemRadius
    readonly property real chipRadius: c.chipRadius

    // The kind and time cards: picked, or not
    readonly property color pickedBg: mono ? paper : Qt.alpha(c.accent, dark ? 0.18 : 0.08)
    readonly property color pickedBorder: mono ? pen : c.accent

    // Tones: ok, warn, bad, info (the accent), none
    function tone(kind) {
        const hex = kind === "ok" ? c.ok : kind === "warn" ? c.warn : kind === "bad" ? c.bad : kind === "info" ? c.accent : ""
        if (mono) return { ink: pen, fill: pen, soft: paper, line: pen, on: paper, border: 1 }
        if (hex === "") return { ink: c.muted, fill: dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8", soft: dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06),
                                 line: c.divider, on: "#FFFFFF", border: 0 }
        return { ink: dark ? mix(hex, "#FFFFFF", 0.3) : mix(hex, "#000000", 0.28), fill: hex, soft: Qt.alpha(hex, dark ? 0.18 : 0.12),
                 line: Qt.alpha(hex, 0.5), on: "#FFFFFF", border: 0 }
    }

    // The board's icons (a 24-unit box)
    readonly property string keyPath: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01"
    readonly property string lockPath: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
    readonly property string eyePath: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0.01 0"
    readonly property string eyeOffPath: "M3 3l18 18 M10.6 6.1A9.7 9.7 0 0 1 12 6c6.5 0 10 6 10 6a17 17 0 0 1-3.3 4 M6.2 7.8A16.6 16.6 0 0 0 2 12s3.5 6 10 6a9.4 9.4 0 0 0 4.2-1"
    readonly property string checkPath: "M5 12.5l4.5 4.5L19 7.5"
    readonly property string xPath: "M6 6l12 12 M18 6L6 18"
    readonly property string warnPath: "M12 4l9 16H3z M12 10v4 M12 17h.01"
    readonly property string infoPath: "M12 3a9 9 0 1 0 0.01 0 M12 11v6 M12 7.5h.01"
    readonly property string clockPath: "M12 3a9 9 0 1 0 0.01 0 M12 7v5l3 2"
    readonly property string hourglassPath: "M7 3h10 M7 21h10 M8 3c0 5 8 5 8 9s-8 4-8 9 M16 3c0 5-8 5-8 9"
    readonly property string sunPath: "M12 8a4 4 0 1 0 0.01 0 M12 2v2 M12 20v2 M4.9 4.9l1.4 1.4 M17.7 17.7l1.4 1.4 M2 12h2 M20 12h2 M4.9 19.1l1.3-1.4 M17.7 6.3l1.4-1.4"
    readonly property string homePath: "M4 11l8-7 8 7 M6 9.5V20h12V9.5 M10 20v-6h4v6"
    readonly property string layersPath: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5"
    readonly property string zapPath: "M13 3L5 13.5h6L10 21l8-10.5h-6z"
    readonly property string boxPath: "M4 8l8-4 8 4v8l-8 4-8-4z M4 8l8 4 8-4 M12 12v8"
    readonly property string globePath: "M12 3a9 9 0 1 0 0.01 0 M3 12h18 M12 3c2.5 2.6 3.5 5.6 3.5 9s-1 6.4-3.5 9c-2.5-2.6-3.5-5.6-3.5-9s1-6.4 3.5-9"
    readonly property string stickPath: "M8 10h8v10H8z M10 4h4v6h-4z M11 6h.01 M13 6h.01"
    readonly property string arrowPath: "M5 12h14 M13 6l6 6-6 6"
    readonly property string docPath: "M6 3h8l4 4v14H6z M14 3v4h4"
    readonly property string folderPath: "M3 6h7l2 2h9v11H3z"
    readonly property string trashPath: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13"
    readonly property string plusPath: "M12 5v14 M5 12h14"
    readonly property string banPath: "M12 3a9 9 0 1 0 0.01 0 M5.6 5.6l12.8 12.8"
    readonly property string usbPath: "M12 3v15 M12 21a1.6 1.6 0 1 0 0.01 0 M12 7l-3.5 3v3 M12 9l3.5 2.5V14 M8.5 13h.01 M14.5 14h2v2h-2z M10.5 4.5L12 3l1.5 1.5"
    readonly property string wifiPath: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
    readonly property string shieldPath: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5"
    readonly property string downPath: "M6 9l6 6 6-6"
}
