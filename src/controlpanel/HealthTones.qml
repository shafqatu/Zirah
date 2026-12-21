import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// A status's colours for the firmware and disk health pictures (as Updates
// & Recovery's): ok, warn, bad, info, none, in every theme. Mono is black and
// white; the classic themes keep their flat greens and ambers.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool dark: Paint.isDark(c)
    readonly property bool mono: c.mono
    readonly property color acc: mono ? c.text : dark ? "#60A5FA" : c.accent
    readonly property color link: mono ? c.text : c.accent
    readonly property color track: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.12) : t.style === "unix" ? "#9EA3B2" : t.style === "gray" ? "#CCCCCC" : Qt.rgba(0.06, 0.09, 0.16, 0.08)
    readonly property color tile: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.06) : t.style === "unix" ? "#D3D6DE" : "#FFFFFF"
    readonly property color line: mono ? c.text : dark ? Qt.rgba(1, 1, 1, 0.14) : t.style === "unix" ? "#5E6373" : t.style === "gray" ? "#888888" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
    readonly property color grid: mono ? c.text : dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0.06, 0.09, 0.16, 0.08)

    function ink(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#4ADE80" : t.style === "unix" ? "#2F7D32" : t.style === "gray" ? "#1E7B1E" : "#15803D"
        if (kind === "warn") return dark ? "#FBBF24" : "#B45309"
        if (kind === "bad") return dark ? "#F87171" : c.bad
        if (kind === "info") return acc
        return c.muted
    }
    function fill(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#22C55E" : t.style === "unix" ? "#2F7D32" : "#16A34A"
        if (kind === "warn") return "#F59E0B"
        if (kind === "bad") return dark ? "#EF4444" : c.bad
        if (kind === "info") return dark ? "#3B82F6" : c.accent
        return dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8"
    }
    // The words' colour on a filled dot
    function onFill(kind) { return mono ? c.bg : kind === "warn" ? "#111827" : "#FFFFFF" }
    function soft(kind) {
        if (mono) return c.bg
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", dark ? 0.14 : 0.12)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#F59E0B", 0.14)
        if (kind === "bad") return Paint.alpha(dark ? "#F87171" : c.bad, dark ? 0.12 : 0.08)
        if (kind === "info") return Paint.alpha(acc, dark ? 0.16 : 0.1)
        return dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.06, 0.09, 0.16, 0.06)
    }
    function edge(kind) {
        if (mono) return c.text
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", 0.4)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#D97706", 0.45)
        if (kind === "bad") return Paint.alpha(dark ? "#F87171" : c.bad, 0.45)
        if (kind === "info") return Paint.alpha(acc, 0.45)
        return dark ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(0.06, 0.09, 0.16, 0.25)
    }
    // A rectangle with round corners, as an SVG path
    function box(x, y, w, h, r) {
        if (r <= 0) return `M${x} ${y}h${w}v${h}h${-w}z`
        r = Math.min(r, w / 2, h / 2)
        return `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}z`
    }
    // Sizes as disks are sold: 18 MB, 3.2 GB
    function size(bytes) {
        if (!(bytes > 0)) return ""
        const units = ["B", "kB", "MB", "GB", "TB"]
        let v = bytes, i = 0
        while (v >= 1000 && i < units.length - 1) { v /= 1000; ++i }
        return (v < 10 && i > 0 ? v.toFixed(1) : Math.round(v)) + " " + units[i]
    }
    // Small numbers in words, as the boards say them ("two security fixes")
    function count(n) {
        const words = [qsTr("no"), qsTr("one"), qsTr("two"), qsTr("three"), qsTr("four"), qsTr("five"), qsTr("six"), qsTr("seven"), qsTr("eight"), qsTr("nine")]
        return n >= 0 && n < words.length ? words[n] : String(n)
    }

    // Line drawings (24-unit)
    readonly property string checkD: "M5 12.5l4.5 4.5L19 7.5"
    readonly property string warnD: "M12 4l9 16H3z M12 10v4 M12 17h.01"
    readonly property string restartD: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5"
    readonly property string clockD: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18 M12 7v5l3 2"
    readonly property string chipD: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3"
    readonly property string keyD: "M14.5 3.5a6 6 0 0 0-5.6 8.1L3 17.5V21h3.5v-2h2v-2h2l1.6-1.6a6 6 0 1 0 2.4-11.9z M16.5 7.5h.01"
    readonly property string reportD: "M7 3h7l4 4v14H7z M14 3v4h4 M10 12h5 M10 16h5"
    readonly property string refreshD: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5"
    readonly property string crossD: "M6 6l12 12 M18 6L6 18"
    readonly property string searchD: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20"
    readonly property string lockD: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"
    readonly property string downD: "M12 4v11 M7 10l5 5 5-5 M5 20h14"
    readonly property string thermoD: "M10 13.5V5a2 2 0 0 1 4 0v8.5a4 4 0 1 1-4 0z"
    readonly property string shieldD: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"
    readonly property string plugD: "M9 3v5 M15 3v5 M7 8h10v4a5 5 0 0 1-10 0z M12 17v4"
    readonly property string windowsD: "M4 5.5l7-1v7H4z M13 4.2l7-1.2v8.5h-7z M4 13.5h7v7l-7-1z M13 13.5h7V22l-7-1.2z"
    readonly property string diskD: "M4 6h16v12H4z M4 13h16 M16 16h.01"
    readonly property string usbD: "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z"
}
