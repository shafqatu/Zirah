import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// The computer's parts that have firmware, drawn (the canvas board "Firmware
// updates", Updates & Recovery): its board with the firmware chip, the
// fingerprint reader and the SSD, and a dock on its cable. A part fwupd lists
// gets its row's number; one with an update is outlined in amber, one being
// updated (or ready at the next restart) in the accent. Parts this computer
// doesn't have stay faint.
Item {
    id: art
    // [{ kind, n, state }] for the parts in the list (uefi, disk, fingerprint, dock)
    property var marks: []
    property real dim: 1
    width: 262; height: 250
    opacity: dim

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property bool dark: Paint.isDark(c)
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    HealthTones { id: tone }

    readonly property color board: mono ? c.bg : "#14532D"
    readonly property color lineInk: mono ? c.text : dark ? Qt.rgba(0, 0, 0, 0.65) : "#0F172A"
    readonly property color trace: mono ? c.text : Qt.rgba(0.53, 0.94, 0.67, 0.38)
    readonly property color metal: mono ? c.bg : "#CBD5E1"
    readonly property color die: mono ? c.text : "#64748B"
    readonly property color ram: mono ? c.bg : "#1E293B"
    readonly property color chip: mono ? c.text : "#111827"
    readonly property color pin: mono ? c.text : "#CBD5E1"
    readonly property color fp: mono ? c.bg : "#334155"
    readonly property color fpInk: mono ? c.text : "#CBD5E1"
    readonly property color ssd: mono ? c.bg : "#0F172A"
    readonly property color nand: mono ? c.text : "#334155"
    readonly property color ctrl: mono ? c.text : "#475569"
    readonly property color gold: mono ? c.text : "#EAB308"
    readonly property color cable: mono ? c.text : dark ? "#A1A1AA" : "#475569"
    readonly property color dock: mono ? c.bg : dark ? "#3F3F46" : "#334155"
    readonly property color dockInk: mono ? c.text : "#94A3B8"
    readonly property real r: classic || c.square ? 0 : 12
    readonly property real r2: classic || c.square ? 0 : 4

    function markOf(kind) {
        for (let i = 0; i < marks.length; ++i) if (marks[i].kind === kind) return marks[i]
        return null
    }
    // A part's outline: amber with an update (or one that didn't go in), the accent while it updates
    function stroke(kind) {
        const m = markOf(kind)
        if (!m) return { color: lineInk, width: 1.2, faint: true }
        if (m.state === "upd" || m.state === "fail") return { color: mono ? c.text : "#F59E0B", width: 3, faint: false }
        if (m.state === "ready" || m.state === "run") return { color: tone.acc, width: 3, faint: false }
        return { color: lineInk, width: 1.2, faint: false }
    }
    readonly property var sUefi: stroke("uefi")
    readonly property var sDisk: stroke("disk")
    readonly property var sFp: stroke("fingerprint")
    readonly property var sDock: stroke("dock")

    component P: ShapePath {
        property string d
        fillColor: "transparent"
        strokeColor: "transparent"
        strokeWidth: 1
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: d }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        // the board, its traces, the processor and memory
        P { d: tone.box(6, 18, 196, 214, art.r); fillColor: art.board; strokeColor: art.lineInk; strokeWidth: 1.4 }
        P { d: "M62 57 H84 M144 92 H156 M43 126 V168 M94 122 V168 M120 122 V168 M168 144 V158 H196 M58 111 H84 M186 96 H196"; strokeColor: art.trace; strokeWidth: 1.2 }
        P { d: tone.box(84, 62, 60, 60, art.r2); fillColor: art.metal; strokeColor: art.lineInk; strokeWidth: 1.2 }
        P { d: tone.box(96, 74, 36, 36, art.r2); fillColor: art.die; strokeColor: art.lineInk }
        P { d: tone.box(156, 48, 12, 96, 2); fillColor: art.ram; strokeColor: art.lineInk }
        P { d: tone.box(174, 48, 12, 96, 2); fillColor: art.ram; strokeColor: art.lineInk }
        // the firmware chip (1)
        P { d: tone.box(28, 46, 34, 22, 2); fillColor: art.chip; strokeColor: art.sUefi.color; strokeWidth: art.sUefi.width }
        P { d: "M32 46v-4 M38 46v-4 M44 46v-4 M50 46v-4 M56 46v-4 M32 68v4 M38 68v4 M44 68v4 M50 68v4 M56 68v4"; strokeColor: art.pin; strokeWidth: 1.6 }
        // the fingerprint reader
        P { d: tone.box(28, 96, 30, 30, art.classic || art.c.square ? 0 : 8); fillColor: art.fp; strokeColor: art.sFp.color; strokeWidth: art.sFp.width }
        P { d: "M35 115a8 8 0 0 1 16 0 M38.5 117a4.5 4.5 0 0 1 9 0 M43 118v-2 M33 109a11 11 0 0 1 20 0"; strokeColor: art.fpInk; strokeWidth: 1.4 }
        // the SSD
        P { d: tone.box(30, 168, 128, 30, 3); fillColor: art.ssd; strokeColor: art.sDisk.color; strokeWidth: art.sDisk.width }
        P { d: tone.box(40, 174, 30, 18, 1); fillColor: art.nand }
        P { d: tone.box(76, 174, 30, 18, 1); fillColor: art.nand }
        P { d: tone.box(112, 176, 18, 14, 1); fillColor: art.ctrl }
        P { d: "M146 170v26 M150 170v26 M154 170v26"; strokeColor: art.gold; strokeWidth: 2 }
        // the ports, the cable and the dock
        P { d: tone.box(196, 150, 12, 9, 2); fillColor: art.metal; strokeColor: art.lineInk }
        P { d: tone.box(196, 166, 12, 9, 2); fillColor: art.metal; strokeColor: art.lineInk }
        P { d: "M208 170 C 226 170, 226 214, 214 222"; strokeColor: art.sDock.faint ? Paint.alpha(art.cable, 0.4) : art.cable; strokeWidth: 3 }
        P { d: tone.box(196, 214, 62, 30, art.r2); fillColor: art.sDock.faint && !art.mono ? Paint.alpha(art.dock, 0.4) : art.dock; strokeColor: art.sDock.color; strokeWidth: art.sDock.width }
        P { d: "M206 229h8 M220 229h8 M234 229h4 M242 229h8"; strokeColor: art.dockInk; strokeWidth: 3 }
    }

    // The numbers, as in the list
    Repeater {
        model: [{ kind: "uefi", x: 54, y: 28 }, { kind: "disk", x: 150, y: 150 }, { kind: "fingerprint", x: 50, y: 84 }, { kind: "dock", x: 236, y: 196 }]
        delegate: Rectangle {
            id: mk
            required property var modelData
            readonly property var m: art.markOf(modelData.kind)
            readonly property string st: m ? (m.state === "upd" || m.state === "fail" ? "warn" : m.state === "ready" || m.state === "run" ? "info" : m.state === "done" ? "ok" : "none") : "none"
            visible: m !== null
            x: modelData.x; y: modelData.y
            width: 20; height: 20
            radius: art.c.square ? 0 : 10
            color: st === "none" ? (art.mono ? art.c.bg : "#FFFFFF") : tone.fill(st)
            border.width: st === "none" || art.mono ? 1.5 : 0
            border.color: art.mono ? art.c.text : "#0F172A"
            Text {
                anchors.centerIn: parent
                text: mk.m ? mk.m.n : ""
                color: mk.st === "none" ? (art.mono ? art.c.text : "#0F172A") : tone.onFill(mk.st)
                font.family: art.t.font; font.pixelSize: 11; font.weight: Font.Bold
            }
        }
    }
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("This computer’s parts that have firmware")
}
