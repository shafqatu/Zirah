import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Drivers (the canvas board "Drivers as signed add-ons").
// A graphics card that needs its maker's driver (NVIDIA) is drawn as Zirah
// found it, in a top card whose colour says how things stand: found (with
// the free driver), ready at the next restart, in use, waiting for the next
// version, or didn't load (safe graphics). Below it NVIDIA's driver is drawn
// as an add-on: a piece that joins the sealed system, signed by Zirah for
// this version, with Install (an administrator's password) or Remove. An
// update that waits for the add-on and an add-on that didn't load get a card
// of their own. Last, the rest of this computer, which needs nothing.
//
// Add-ons come from zirah-updated (the Addons singleton, src/updated's
// Addons()). A computer with nothing to add shows what runs now instead.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool dark: Paint.isDark(c)
    readonly property bool mono: c.mono
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property color hueColor: "#F97316"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var inUse: Hardware.driversInUse
    readonly property var nonFreeInUse: inUse.filter(d => !d.free)
    readonly property int freeCount: inUse.length - nonFreeInUse.length

    // ---- the graphics add-on and its card ---------------------------------------------
    readonly property var gpus: (Hardware.facts.gpuList || [])
    // NVIDIA's card from the hardware probe, when the update service isn't there
    // (a development image): shown, but nothing can be installed
    readonly property var probeCard: {
        for (let i = 0; i < gpus.length; ++i) if (gpus[i].vendorId === "10de") return gpus[i]
        return null
    }
    readonly property var gx: {
        Addons.list
        const g = Addons.graphics()
        if (g && g.name) return g
        if (probeCard) return { name: "nvidia", title: qsTr("NVIDIA driver"), kind: "graphics", state: "none", driver: "550.163.01", nonfree: true,
                                deviceFound: true, devices: [{ slot: probeCard.slot, driver: probeCard.driver }], noService: true }
        return null
    }
    readonly property bool hasCard: gx !== null
    readonly property string st: hasCard ? (gx.state || "none") : ""
    readonly property string holding: hasCard && gx.holding ? gx.holding : ""
    readonly property var held: Addons.held || ({})
    readonly property string current: Addons.current || (gx && gx.current) || ControlPanel.about.version || ""
    // found | installing | ready | on | holding | simple | bad | removing | none (nothing to add)
    readonly property string view: !hasCard ? "none"
                                 : st === "installing" ? "installing" : st === "ready" ? "ready" : st === "on" ? (holding ? "holding" : "on")
                                 : st === "waiting" ? "simple" : st === "bad" ? "bad" : st === "removing" ? "removing" : "found"
    readonly property string driverVersion: hasCard ? (gx.driver || "") : ""
    readonly property string shortDriver: driverVersion.split(".").slice(0, 2).join(".")   // 550.163
    // The card's name: "NVIDIA GeForce RTX 4070", from pci.ids' "AD104 [GeForce RTX 4070]"
    readonly property var cardInfo: {
        if (!hasCard) return null
        const slot = gx.devices && gx.devices.length ? gx.devices[0].slot : ""
        for (let i = 0; i < gpus.length; ++i) if (gpus[i].slot === slot) return gpus[i]
        return probeCard
    }
    readonly property string cardName: {
        if (hasCard && gx.deviceName) return gx.deviceName
        if (!cardInfo) return hasCard ? gx.title : ""
        const m = /\[([^\]]+)\]/.exec(cardInfo.model || "")
        const model = m ? m[1] : (cardInfo.model || "")
        return (cardInfo.maker || "NVIDIA") + " " + model
    }
    readonly property string cardSlot: {
        const slot = hasCard && gx.devices && gx.devices.length ? gx.devices[0].slot : (cardInfo ? cardInfo.slot : "")
        return slot ? qsTr("PCI %1").arg(slot.replace(/^0000:/, "").replace(/\.\d$/, "")) : ""
    }
    // The other graphics chip (an AMD or Intel one built in), with its free driver
    readonly property string otherChip: {
        for (let i = 0; i < gpus.length; ++i) {
            const g = gpus[i]
            if (g.vendorId === "10de" || g.vendorId === "1af4" || g.vendorId === "1b36" || g.vendorId === "1234") continue
            const m = /\[([^\]]+)\]/.exec(g.model || "")
            return qsTr("%1: free driver, in Zirah").arg((g.maker || "") + " " + (m ? m[1] : g.model || ""))
        }
        return ""
    }
    readonly property real sizeBytes: hasCard ? (gx.downloadSize || gx.installedSize || 0) : 0
    // NVIDIA's list says which add-on is for the card: yes | no | unknown (not read yet)
    readonly property string suits: hasCard ? (gx.suits || "yes") : ""
    readonly property bool cardUnsupported: hasCard && gx.cardUnsupported === true
    readonly property bool busy: Addons.pending !== ""

    Binding { target: Addons; property: "watching"; value: page.visible && (page.view === "on" || page.view === "holding") }
    // Leaving the page: the Loader stops the binding above before the page
    // goes, so it never says false and nvidia-smi would go on every 2 s
    Component.onDestruction: Addons.watching = false

    // ---- colours -------------------------------------------------------------------------
    function toneInk(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#4ADE80" : t.style === "unix" ? "#2F7D32" : t.style === "gray" ? "#1E7B1E" : "#15803D"
        if (kind === "warn") return dark ? "#FBBF24" : "#B45309"
        if (kind === "bad") return dark ? "#F87171" : c.bad
        if (kind === "info") return dark ? "#60A5FA" : c.accent
        return c.muted
    }
    function toneFill(kind) {
        if (mono) return c.text
        if (kind === "ok") return dark ? "#22C55E" : t.style === "unix" ? "#2F7D32" : "#16A34A"
        if (kind === "warn") return "#F59E0B"
        if (kind === "bad") return dark ? "#EF4444" : c.bad
        if (kind === "info") return dark ? "#3B82F6" : c.accent
        return dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8"
    }
    function toneSoft(kind) {
        if (mono) return c.bg
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", dark ? 0.14 : 0.12)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#F59E0B", 0.14)
        if (kind === "bad") return Paint.alpha(dark ? "#F87171" : c.bad, dark ? 0.12 : 0.08)
        if (kind === "info") return Paint.alpha(dark ? "#60A5FA" : c.accent, dark ? 0.16 : 0.1)
        return dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.06, 0.09, 0.16, 0.06)
    }
    function toneLine(kind) {
        if (mono) return c.text
        if (kind === "ok") return Paint.alpha(dark ? "#4ADE80" : "#16A34A", 0.4)
        if (kind === "warn") return Paint.alpha(dark ? "#FBBF24" : "#D97706", 0.45)
        if (kind === "bad") return Paint.alpha(dark ? "#F87171" : c.bad, 0.45)
        if (kind === "info") return Paint.alpha(dark ? "#60A5FA" : c.accent, 0.45)
        return dark ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(0.06, 0.09, 0.16, 0.25)
    }
    readonly property color tileColor: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.04) : t.style === "unix" ? "#D3D6DE" : t.style === "gray" ? "#E4E4E4" : "#F8FAFC"
    // The top card's colour for each state
    readonly property color heroHue: ({ found: "#C2410C", installing: "#C2410C", ready: "#1D4ED8", on: "#15803D", holding: "#15803D",
                                        simple: "#B45309", bad: "#B91C1C", removing: "#1D4ED8" })[view] || hueColor
    readonly property color heroInk: Paint.mix(heroHue, "#0F172A", 0.45)

    // ---- drawings (24-unit line icons) ------------------------------------------------------
    readonly property string checkD: "M5 12.5l4.5 4.5L19 7.5"
    readonly property string checkedD: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5"
    readonly property string shieldD: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"
    readonly property string lockD: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
    readonly property string plusD: "M12 5v14 M5 12h14"
    readonly property string crossD: "M6 6l12 12 M18 6L6 18"
    readonly property string restartD: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5"
    readonly property string clockD: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18 M12 7v5l3 2"
    readonly property string chipD: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4"
    readonly property string displayD: "M3 5h18v12H3z M9 21h6 M12 17v4"
    readonly property string downD: "M12 4v11 M7 10l5 5 5-5 M5 20h14"
    readonly property string trashD: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13"
    readonly property string reportD: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6"
    function box(x, y, w, h, r) {
        if (r <= 0) return `M${x} ${y}h${w}v${h}h${-w}z`
        r = Math.min(r, w / 2, h / 2)
        return `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}z`
    }
    // A fan's five blades around (cx, cy)
    function blades(cx, cy) {
        let d = ""
        for (const deg of [0, 72, 144, 216, 288]) {
            const a = deg * Math.PI / 180, b = (deg + 40) * Math.PI / 180
            d += ` M${(cx + 8 * Math.cos(a)).toFixed(1)} ${(cy + 8 * Math.sin(a)).toFixed(1)}`
               + ` Q${(cx + 20 * Math.cos(a + 0.35)).toFixed(1)} ${(cy + 20 * Math.sin(a + 0.35)).toFixed(1)}`
               + ` ${(cx + 21 * Math.cos(b)).toFixed(1)} ${(cy + 21 * Math.sin(b)).toFixed(1)}`
        }
        return d
    }
    function fx(v) { return qsTr("Zirah %1").arg(v) }
    function clock(sec) { return new Date(sec * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") }
    function shortDate(sec) { return new Date(sec * 1000).toLocaleDateString(Qt.locale(), "ddd d MMM") }
    function days(sec) {
        const d = Math.max(0, Math.floor((Date.now() / 1000 - sec) / 86400))
        return d === 0 ? qsTr("today") : d === 1 ? qsTr("1 day") : qsTr("%1 days").arg(d)
    }

    // ---- pieces --------------------------------------------------------------------------------
    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "none"        // ok | warn | bad | info | none
        property bool dot: true
        property bool strong: false
        readonly property color tone: page.toneFill(kind)
        width: pillRow.implicitWidth + 18; height: 22
        radius: page.c.square ? 0 : 11
        color: page.mono ? (strong ? page.c.text : page.c.bg) : strong ? tone : page.toneSoft(kind)
        border.width: page.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { visible: pill.dot && !pill.strong; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: pill.tone }
            Text {
                anchors.verticalCenter: parent.verticalCenter; text: pill.text
                color: page.mono ? (pill.strong ? page.c.bg : page.c.text) : pill.strong ? (pill.kind === "warn" ? "#111827" : "#FFFFFF") : page.toneInk(pill.kind)
                font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: pill.strong ? Font.Bold : Font.DemiBold
            }
        }
    }
    component Caps: Text {
        color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8
    }
    component DashedBox: Shape {
        id: db
        property color stroke: "black"
        property real r: 0
        property real lw: 1.5
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: db.stroke; strokeWidth: db.lw; fillColor: "transparent"
            strokeStyle: ShapePath.DashLine; dashPattern: [3, 2.5]
            PathSvg { path: page.box(db.lw / 2, db.lw / 2, Math.max(0, db.width - db.lw), Math.max(0, db.height - db.lw), db.r) }
        }
    }
    // A chip on the deep top card
    component HeroChip: Rectangle {
        id: hc
        property string text
        property string glyph
        property var deep
        width: hcRow.implicitWidth + 16; height: 22
        radius: page.c.square ? 0 : 11
        color: hc.deep.chip; border.width: 1; border.color: hc.deep.chipBorder
        Row {
            id: hcRow
            anchors.centerIn: parent
            spacing: 5
            Glyph { anchors.verticalCenter: parent.verticalCenter; px: 12; stroke: 2.4; d: hc.glyph; ink: hc.deep.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: hc.text; color: hc.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
    }
    // The white button on the top card, and the quiet one beside it
    component GoButton: Rectangle {
        id: gb
        property string text
        signal clicked()
        implicitWidth: gbText.implicitWidth + 36; implicitHeight: 32
        radius: page.t.pRadius
        color: page.mono ? page.c.bg : "#FFFFFF"
        opacity: enabled ? 1 : 0.6
        activeFocusOnTab: enabled
        Accessible.role: Accessible.Button; Accessible.name: text
        Accessible.onPressAction: if (gb.enabled) gb.clicked()
        Keys.onSpacePressed: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Rectangle { anchors.fill: parent; radius: parent.radius; color: gbMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : gbMouse.containsMouse ? Qt.rgba(0, 0, 0, 0.05) : "transparent" }
        Rectangle { visible: gb.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: page.mono ? page.c.bg : "#FFFFFF" }
        Row {
            anchors.centerIn: parent
            spacing: 6
            Glyph { anchors.verticalCenter: parent.verticalCenter; px: 14; stroke: 2.4; d: page.restartD; ink: gbText.color }
            Text { id: gbText; anchors.verticalCenter: parent.verticalCenter; text: gb.text; color: page.mono ? page.c.text : page.heroInk; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        }
        MouseArea { id: gbMouse; anchors.fill: parent; enabled: gb.enabled; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gb.clicked() }
    }
    component GhostButton: Rectangle {
        id: gh
        property string text
        property var deep
        signal clicked()
        implicitWidth: ghText.implicitWidth + 32; implicitHeight: 30
        radius: page.t.pRadius
        color: "transparent"; border.width: 1; border.color: gh.deep.chipBorder
        activeFocusOnTab: true
        Accessible.role: Accessible.Button; Accessible.name: text
        Accessible.onPressAction: gh.clicked()
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Rectangle { anchors.fill: parent; radius: parent.radius; color: ghMouse.containsMouse ? gh.deep.soft : "transparent" }
        Rectangle { visible: gh.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: gh.deep.text }
        Text { id: ghText; anchors.centerIn: parent; text: gh.text; color: gh.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
        MouseArea { id: ghMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gh.clicked() }
    }
    // The graphics card, drawn (the LED says how things stand)
    component CardArt: Item {
        id: art
        property color led: "#F59E0B"
        width: 190; height: 104
        readonly property bool m: page.mono
        readonly property color metal: m ? page.c.bg : "#CBD5E1"
        readonly property color line: m ? page.c.text : page.dark ? Qt.rgba(0, 0, 0, 0.6) : "#0F172A"
        readonly property color board: m ? page.c.bg : "#14532D"
        readonly property color shroud: m ? page.c.bg : page.dark ? "#3F3F46" : "#334155"
        readonly property color fan: m ? page.c.bg : "#1E293B"
        readonly property color blade: m ? page.c.text : "#94A3B8"
        readonly property color hub: m ? page.c.text : "#64748B"
        readonly property color gold: m ? page.c.text : "#EAB308"
        readonly property real r: page.classic || m ? 0 : 6
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Graphics card")
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath { strokeColor: art.line; strokeWidth: 1.2; fillColor: art.metal; PathSvg { path: "M6 8h10v84H6z M2 16h6 M2 84h6" } }
            ShapePath { strokeColor: art.line; strokeWidth: 1.2; fillColor: art.board; PathSvg { path: page.box(16, 10, 170, 72, art.r) } }
            ShapePath { strokeColor: art.line; strokeWidth: 1; fillColor: art.shroud; PathSvg { path: page.box(22, 14, 158, 62, art.r) } }
            ShapePath { strokeColor: art.line; strokeWidth: 1.2; fillColor: art.fan; PathSvg { path: "M41 45a25 25 0 1 0 50 0a25 25 0 1 0 -50 0 M111 45a25 25 0 1 0 50 0a25 25 0 1 0 -50 0" } }
            ShapePath { strokeColor: art.blade; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap; PathSvg { path: page.blades(66, 45) + page.blades(136, 45) } }
            ShapePath { strokeColor: "transparent"; fillColor: art.hub; PathSvg { path: "M60 45a6 6 0 1 0 12 0a6 6 0 1 0 -12 0 M130 45a6 6 0 1 0 12 0a6 6 0 1 0 -12 0" } }
            ShapePath {
                strokeColor: "transparent"; fillColor: art.gold
                PathSvg { path: "M40 82h3v10h-3z M47 82h3v10h-3z M54 82h3v10h-3z M61 82h3v10h-3z M68 82h3v10h-3z M75 82h3v10h-3z M90 82h3v10h-3z M97 82h3v10h-3z M104 82h3v10h-3z M111 82h3v10h-3z M118 82h3v10h-3z M125 82h3v10h-3z M132 82h3v10h-3z" }
            }
            ShapePath { strokeColor: art.m ? page.c.text : Qt.rgba(0, 0, 0, 0.4); strokeWidth: 1.2; fillColor: art.led; PathSvg { path: "M168 20a4 4 0 1 0 8 0a4 4 0 1 0 -8 0" } }
        }
    }

    Text {
        visible: !Hardware.ready && !page.hasCard
        text: qsTr("Looking at this computer…")
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(13)
    }

    // ================= the graphics card, as Zirah found it =================
    PageHero {
        id: hero
        visible: page.hasCard
        width: parent.width
        hue: page.heroHue
        deep: true
        padding: 18
        readonly property var heroDeep: Paint.deep(page.heroHue, page.t, page.c)
        Accessible.role: Accessible.Grouping
        Accessible.name: heroTitle.text
        Item {
            width: parent.width
            height: Math.max(104, heroWords.implicitHeight)
            CardArt {
                id: cardArt
                anchors.verticalCenter: parent.verticalCenter
                led: page.mono ? (page.view === "on" || page.view === "holding" ? page.c.text : page.c.bg)
                   : ({ found: "#F59E0B", installing: "#F59E0B", ready: "#60A5FA", on: "#22C55E", holding: "#22C55E", simple: "#F59E0B", bad: "#EF4444", removing: "#60A5FA" })[page.view] || "#22C55E"
            }
            Column {
                id: heroWords
                x: cardArt.width + 18
                width: parent.width - x - (heroRight.visible ? heroRight.width + 18 : 0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: ({ found: qsTr("FOUND IN THIS COMPUTER"), installing: qsTr("FOUND IN THIS COMPUTER"),
                             ready: qsTr("READY AT THE NEXT RESTART"),
                             on: page.gx && page.gx.since ? qsTr("IN USE SINCE %1").arg(page.clock(page.gx.since)) : qsTr("IN USE"),
                             holding: qsTr("IN USE"), simple: qsTr("SIMPLE GRAPHICS FOR NOW"),
                             bad: qsTr("SAFE GRAPHICS THIS TIME"), removing: qsTr("REMOVED AT THE NEXT RESTART") })[page.view] || ""
                    color: hero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    id: heroTitle
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.view === "ready" ? qsTr("NVIDIA %1 is installed").arg(page.shortDriver)
                        : page.view === "bad" ? qsTr("The NVIDIA add-on didn’t load")
                        : page.view === "simple" ? qsTr("The NVIDIA add-on for %1 isn’t ready yet").arg(page.fx(page.current))
                        : page.cardName
                    color: hero.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: ({
                        found: qsTr("It works now with nouveau, the free driver: the screen is fine, but games and 3D are slow, and CUDA isn’t there."),
                        installing: qsTr("NVIDIA’s driver is being downloaded as an add-on. It switches on when the computer starts again."),
                        ready: qsTr("It switches on when the computer starts again. Until then nouveau keeps the screen going."),
                        on: page.gx && page.gx.deviceFound === false
                            ? qsTr("NVIDIA %1 is merged into the system from its add-on, but this computer has no NVIDIA card for it to drive.").arg(page.shortDriver)
                            : qsTr("Running NVIDIA %1 from its add-on: games, 3D and CUDA use the card at full speed.").arg(page.shortDriver),
                        holding: qsTr("Running NVIDIA %1 from its add-on, on %2.").arg(page.shortDriver).arg(page.fx(page.current)),
                        simple: qsTr("%1 went in for a security fix before its NVIDIA add-on was ready, so the free driver keeps the screen going. The add-on comes by itself once it’s ready.").arg(page.fx(page.current)),
                        bad: qsTr("So Zirah started with the free driver. Your files and apps are fine; games and 3D are slow until it loads."),
                        removing: qsTr("The free driver takes over when the computer starts again. Until then NVIDIA’s driver keeps running.")
                    })[page.view] || ""
                    color: hero.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    lineHeight: 1.1
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    topPadding: 2
                    Repeater {
                        model: {
                            const v = page.view, out = []
                            if (v === "found" || v === "installing") {
                                out.push([[Addons.memory, page.cardSlot].filter(x => x).join(" · ") || qsTr("Graphics card"), page.chipD])
                                if (page.otherChip) out.push([page.otherChip, page.checkD])
                                if (v === "installing") out.push([qsTr("Downloading · %1%").arg(page.gx.progress || 0), page.downD])
                            } else if (v === "ready") {
                                out.push([qsTr("Signed for %1").arg(page.fx(page.current)), page.checkedD])
                            } else if (v === "on" || v === "holding") {
                                out.push([qsTr("Loaded at start-up"), page.checkD])
                                if (page.gx.deviceFound === false) out.push([qsTr("No NVIDIA card found"), page.chipD])
                                if (v === "holding") out.push([qsTr("%1 waits for it").arg(page.fx(page.holding)), page.clockD])
                                else if (Hardware.facts.secureBoot === 1) out.push([qsTr("Secure Boot on"), page.shieldD])
                            } else if (v === "removing") {
                                out.push([qsTr("Free driver at the next restart"), page.displayD])
                            } else {
                                out.push([qsTr("Free driver for now"), page.displayD])
                            }
                            return out
                        }
                        delegate: HeroChip { required property var modelData; deep: hero.heroDeep; text: modelData[0]; glyph: modelData[1] }
                    }
                }
            }
            // Right: the card's last minute (in use), or the restart buttons (ready)
            Item {
                id: heroRight
                visible: (page.view === "on" || page.view === "holding") ? Addons.load.length > 1 : (page.view === "ready" || page.view === "removing")
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: (page.view === "ready" || page.view === "removing") ? heroBtns.width : 150
                height: (page.view === "ready" || page.view === "removing") ? heroBtns.height : spark.height
                Column {
                    id: spark
                    visible: page.view === "on" || page.view === "holding"
                    width: 150
                    spacing: 4
                    Text { text: qsTr("The card, last minute"); color: hero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    Canvas {
                        id: sparkCanvas
                        width: 150; height: 46
                        property var pts: Addons.load
                        onPtsChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.reset()
                            const p = pts || []
                            if (p.length < 2) return
                            const step = width / (p.length - 1)
                            const y = (v) => height - 2 - (height - 4) * Math.max(0, Math.min(100, v)) / 100
                            ctx.beginPath(); ctx.moveTo(0, height)
                            for (let i = 0; i < p.length; ++i) ctx.lineTo(i * step, y(p[i]))
                            ctx.lineTo(width, height); ctx.closePath()
                            ctx.fillStyle = hero.heroDeep.soft; ctx.fill()
                            ctx.beginPath()
                            for (let i = 0; i < p.length; ++i) i ? ctx.lineTo(i * step, y(p[i])) : ctx.moveTo(0, y(p[i]))
                            ctx.lineWidth = 1.8; ctx.lineJoin = "round"; ctx.strokeStyle = hero.text; ctx.stroke()
                        }
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("How busy the card was in the last minute")
                    }
                    Text { text: Addons.loadNow; color: hero.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                Column {
                    id: heroBtns
                    visible: page.view === "ready" || page.view === "removing"
                    spacing: 8
                    readonly property real w: Math.max(restartBtn.implicitWidth, laterBtn.implicitWidth)
                    GoButton {
                        id: restartBtn
                        width: heroBtns.w
                        text: qsTr("Restart now")
                        onClicked: page.askRestart()
                    }
                    GhostButton {
                        id: laterBtn
                        width: heroBtns.w
                        deep: hero.heroDeep
                        text: qsTr("Later")
                        onClicked: if (page.host) page.host.toast(page.view === "removing" ? qsTr("The free driver takes over the next time this computer starts.")
                                                                                          : qsTr("NVIDIA’s driver switches on the next time this computer starts."))
                    }
                }
            }
        }
    }

    // ================= the add-on, drawn beside the sealed system =================
    Card {
        id: addonCard
        visible: page.hasCard
        width: parent.width
        padding: 16
        // none | ready | on | bad (how the add-on's piece is drawn)
        readonly property string ao: ({ found: "none", installing: "none", ready: "ready", on: "on", holding: "on", simple: "none", bad: "bad", removing: "none" })[page.view] || "none"
        readonly property color aoInk: ao === "on" ? page.toneInk("ok") : ao === "ready" ? page.toneInk("info") : ao === "bad" ? page.toneInk("bad") : page.c.muted
        readonly property color aoPlug: ao === "on" ? page.toneFill("ok") : ao === "ready" ? page.toneFill("info") : ao === "bad" ? page.toneFill("bad")
                                     : page.mono ? page.c.bg : page.dark ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(0.06, 0.09, 0.16, 0.12)
        Item {
            width: parent.width
            height: Math.max(drawing.height, aoWords.implicitHeight)
            Column {
                id: drawing
                width: 316
                spacing: 8
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The sealed system and NVIDIA’s driver as an add-on: %1").arg(aoUnder.text)
                Row {
                    // (taller when the words need it, as Urdu's Nastaliq does: under the symbols at the top)
                    height: Math.max(128, Math.max(sysWords.height, aoWords2.height) + 52)
                    // The system: sealed
                    Rectangle {
                        width: 146; height: parent.height
                        radius: page.c.square ? 0 : 8
                        border.width: page.mono ? 1 : 0; border.color: page.c.text
                        gradient: Gradient {
                            GradientStop { position: 0; color: page.mono ? page.c.text : page.dark ? "#3F3F46" : page.t.style === "unix" ? "#5E6373" : page.t.style === "gray" ? "#444444" : "#475569" }
                            GradientStop { position: 1; color: page.mono ? page.c.text : page.dark ? "#3F3F46" : page.t.style === "unix" ? "#5E6373" : page.t.style === "gray" ? "#444444" : "#1E293B" }
                        }
                        Glyph { x: 12; y: 12; px: 22; d: page.lockD; ink: page.mono ? page.c.bg : "#FFFFFF" }
                        Column {
                            id: sysWords
                            x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                            width: parent.width - 24
                            spacing: 1
                            Text { text: page.fx(page.current); color: page.mono ? page.c.bg : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The system: sealed, checked at every start"); color: page.mono ? page.c.bg : Qt.rgba(1, 1, 1, 0.85); font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                    // The plug between them
                    Rectangle { width: 14; height: 34; anchors.verticalCenter: parent.verticalCenter; radius: page.c.square ? 0 : 2; color: addonCard.aoPlug; border.width: page.mono && addonCard.ao === "none" ? 1 : 0; border.color: page.c.text }
                    // The add-on
                    Rectangle {
                        id: aoBox
                        width: 156; height: parent.height
                        radius: page.c.square ? 0 : 8
                        opacity: addonCard.ao === "none" ? 0.9 : 1
                        color: addonCard.ao === "on" ? page.toneSoft("ok") : addonCard.ao === "ready" ? page.toneSoft("info") : addonCard.ao === "bad" ? page.toneSoft("bad") : page.tileColor
                        border.width: addonCard.ao === "none" || addonCard.ao === "ready" ? 0 : 2
                        border.color: addonCard.ao === "on" ? page.toneFill("ok") : page.toneLine("bad")
                        DashedBox {
                            visible: addonCard.ao === "none" || addonCard.ao === "ready"
                            anchors.fill: parent
                            r: parent.radius; lw: addonCard.ao === "ready" ? 2 : 1.5
                            stroke: addonCard.ao === "ready" ? page.toneFill("info") : page.toneLine("none")
                        }
                        Item {
                            x: 12; y: 12; width: parent.width - 24; height: 26
                            FxIcon { id: aoIcon; size: 26; iconId: "drivers" }
                            Glyph { visible: !aoIcon.available; px: 22; d: page.chipD; ink: addonCard.aoInk }
                            Glyph {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                px: 18; stroke: 2.4; ink: addonCard.aoInk
                                d: addonCard.ao === "on" ? page.checkD : addonCard.ao === "ready" ? page.restartD : addonCard.ao === "bad" ? page.crossD : page.plusD
                            }
                        }
                        Column {
                            id: aoWords2
                            x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                            width: parent.width - 24
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: qsTr("NVIDIA %1").arg(page.shortDriver); color: addonCard.aoInk; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            Text {
                                id: aoUnder
                                width: parent.width; wrapMode: Text.Wrap
                                text: ({ none: page.view === "installing" ? qsTr("Add-on · downloading")
                                             : page.view === "simple" ? qsTr("Add-on · not ready for %1").arg(page.current) : qsTr("Add-on · not installed"),
                                         ready: qsTr("Add-on · at the next restart"), on: qsTr("Add-on · in use"), bad: qsTr("Add-on · didn’t load") })[addonCard.ao]
                                color: addonCard.aoInk
                                font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        // Downloading: how far
                        Rectangle {
                            visible: page.view === "installing"
                            x: 12; y: parent.height - 8; width: parent.width - 24; height: 4
                            radius: page.c.square ? 0 : 2
                            color: page.mono ? page.c.bg : Qt.rgba(0.5, 0.5, 0.5, 0.25)
                            border.width: page.mono ? 1 : 0; border.color: page.c.text
                            Rectangle { width: parent.width * Math.min(1, (page.gx && page.gx.progress || 0) / 100); height: parent.height; radius: parent.radius; color: page.toneFill("info") }
                        }
                    }
                }
                // (wraps under the drawing: German's runs wider than the two pieces)
                Row {
                    width: parent.width
                    spacing: 6
                    Glyph { y: Math.max(0, Math.round((signedWords.height / Math.max(1, signedWords.lineCount) - height) / 2)); px: 13; stroke: 2.2; d: page.checkedD; ink: page.toneInk("ok") }
                    Text {
                        id: signedWords
                        width: parent.width - 13 - parent.spacing
                        wrapMode: Text.Wrap
                        text: qsTr("Both signed by Zirah · %1").arg(({ none: page.view === "simple" ? qsTr("joins once it’s ready") : qsTr("joins when you install it"),
                                                                       ready: qsTr("joins at the next start"),
                                                                       on: qsTr("joined at start-up"), bad: qsTr("left out this start") })[addonCard.ao])
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            Column {
                id: aoWords
                anchors.left: drawing.right; anchors.leftMargin: 18; anchors.right: parent.right
                spacing: 7
                Flow {
                    width: parent.width
                    spacing: 8
                    Text { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("NVIDIA’s driver, as a Zirah add-on"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                    Pill {
                        dot: false
                        kind: ({ found: "none", installing: "info", ready: "info", on: "ok", holding: "warn", simple: "warn", bad: "bad", removing: "info" })[page.view] || "none"
                        text: ({ found: qsTr("Not installed"), installing: qsTr("Downloading"), ready: qsTr("At the next restart"), on: qsTr("In use"),
                                 holding: qsTr("In use · %1 not ready").arg(page.holding), simple: qsTr("Waiting for %1’s").arg(page.current),
                                 bad: qsTr("Didn’t load this time"), removing: qsTr("Removed") })[page.view] || ""
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("An add-on is a sealed piece of the system that Zirah builds and signs for each version. It switches on when the computer starts, and you can remove it at any time.")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    lineHeight: 1.1
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (page.gx && page.gx.variant ? page.gx.variant + "\n" : "")
                          + [qsTr("Non-free, from Debian 13"), page.sizeBytes > 0 ? qsTr("about %1").arg(Addons.bytes(page.sizeBytes)) : "",
                           qsTr("signed for %1").arg(page.fx(page.current))].filter(x => x).join(" · ")
                          + "\n" + (Hardware.facts.secureBoot === 1 ? qsTr("Secure Boot: its parts are signed with Zirah’s key, which this computer already trusts.")
                                                                  : qsTr("Its parts are signed with Zirah’s key, so they work with Secure Boot on as well."))
                    color: page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    lineHeight: 1.15
                }
                // A laptop with the add-on that can't switch this card off (addons.cpp: cardKind)
                Text {
                    visible: page.view === "on" && page.gx.sleeps === false
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("On battery the card can’t switch itself off with this version of the driver. Remove it, restart and install it again: Zirah then takes the version that can, and the battery lasts longer.")
                    color: page.toneInk("warn")
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                Item { width: 1; height: 4 }
                Row {
                    spacing: 8
                    PushButton {
                        visible: page.view === "found" || page.view === "removing"
                        text: page.view === "removing" ? qsTr("Install again…") : qsTr("Install…")
                        primary: true
                        enabled: !page.busy && !page.gx.noService && (page.view === "removing" || page.suits === "yes")
                        onClicked: Addons.install(page.gx.name)
                    }
                    PushButton {
                        visible: page.view === "ready"
                        text: qsTr("Don’t install")
                        enabled: !page.busy
                        onClicked: Addons.remove(page.gx.name)
                    }
                    PushButton {
                        visible: page.view === "on" || page.view === "holding" || page.view === "simple"
                        text: qsTr("Remove…")
                        enabled: !page.busy
                        onClicked: page.askRemove()
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Addons.pending.startsWith("install:") ? qsTr("Waiting for the administrator’s password…")
                            : Addons.pending.startsWith("remove:") ? qsTr("Waiting for the administrator’s password…")
                            : page.gx && page.gx.noService ? qsTr("Add-ons come with the sealed Zirah; this build can’t install them.")
                            : page.view === "found" && page.cardUnsupported ? qsTr("This card needs an older NVIDIA driver than Zirah has (550); nouveau keeps it working.")
                            : page.view === "found" && page.suits === "unknown" ? qsTr("Looking up which of NVIDIA’s drivers this card needs…")
                            : ({ found: qsTr("Asks for the administrator’s password"),
                                 installing: qsTr("%1% downloaded; it’s checked before it goes in").arg(page.gx ? page.gx.progress || 0 : 0),
                                 ready: qsTr("Changed your mind? Nothing is switched on yet."),
                                 on: qsTr("Back to the free driver at the next restart"), holding: qsTr("Back to the free driver at the next restart"),
                                 simple: qsTr("It comes by itself once it’s ready"),
                                 removing: qsTr("Nothing changes until the restart") })[page.view] || ""
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    visible: Addons.error !== "" || (page.gx && (page.gx.error || "") !== "")
                    width: parent.width; wrapMode: Text.Wrap
                    text: Addons.error !== "" ? Addons.error : page.gx ? page.gx.error || "" : ""
                    color: page.toneInk("bad")
                    font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }

    // ================= an update that waits for this add-on =================
    Rectangle {
        visible: page.view === "holding"
        width: parent.width
        height: waitCol.implicitHeight + 24
        radius: page.c.radius
        color: page.toneSoft("warn")
        border.width: 1; border.color: page.toneLine("warn")
        Column {
            id: waitCol
            x: 16; y: 12; width: parent.width - 32
            spacing: 10
            Row {
                spacing: 8
                Glyph { anchors.verticalCenter: parent.verticalCenter; px: 16; stroke: 2.2; d: page.clockD; ink: page.toneInk("warn") }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 waits for this add-on").arg(page.fx(page.holding)); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("· you stay on %1, with your driver").arg(page.current); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
            }
            Row {
                width: parent.width
                Repeater {
                    model: [[page.checkD, qsTr("%1 downloaded").arg(page.fx(page.holding)),
                             [page.held.since ? page.shortDate(page.held.since) : "", page.held.size ? Addons.bytes(page.held.size) : ""].filter(x => x).join(" · "), "ok"],
                            [page.clockD, qsTr("NVIDIA add-on for %1").arg(page.holding), qsTr("Not ready yet; Zirah checks every day"), "warn"],
                            [page.restartD, qsTr("You switch at a restart"), qsTr("When both are here; Zirah tells you"), "none"]]
                    delegate: Row {
                        required property var modelData
                        width: parent.width / 3
                        spacing: 9
                        Rectangle {
                            width: 26; height: 26; radius: page.c.square ? 0 : 13
                            color: modelData[3] === "none" ? "transparent" : page.toneFill(modelData[3])
                            border.width: modelData[3] === "none" || page.mono ? 1 : 0
                            border.color: page.mono ? page.c.text : page.toneLine("none")
                            Glyph { anchors.centerIn: parent; px: 14; stroke: 2.6; d: modelData[0]
                                    ink: modelData[3] === "none" ? page.c.muted : page.mono ? page.c.bg : modelData[3] === "warn" ? "#111827" : "#FFFFFF" }
                        }
                        Column {
                            width: parent.width - 45
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[2]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
        }
    }

    // ================= the add-on didn't load: why, and what to do =================
    Rectangle {
        id: badCard
        visible: page.view === "bad"
        width: parent.width
        height: badCol.implicitHeight + 24
        radius: page.c.radius
        color: page.toneSoft("bad")
        border.width: 1; border.color: page.toneLine("bad")
        readonly property bool heldOut: page.gx !== null && page.gx.heldOut === true
        Column {
            id: badCol
            x: 16; y: 12; width: parent.width - 32
            spacing: 8
            Text { text: qsTr("Why it didn’t load"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: (page.gx ? page.gx.reason || "" : "") + " "
                      + (badCard.heldOut ? qsTr("Zirah left it out so the computer starts; it tries again only when you say so.")
                                               : qsTr("This happened at this start; the next start tries again."))
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                visible: text !== ""
                width: parent.width; elide: Text.ElideRight
                text: page.gx ? page.gx.detail || "" : ""
                color: page.c.muted
                font.family: page.t.monoFont; font.pixelSize: Theme.fs(11)
            }
            Row {
                spacing: 8
                topPadding: 2
                PushButton { text: qsTr("Try again at the next restart"); primary: true; enabled: !page.busy; visible: badCard.heldOut; onClicked: Addons.retry(page.gx.name) }
                PushButton { text: qsTr("Remove the add-on"); enabled: !page.busy; onClicked: page.askRemove() }
                PushButton { text: qsTr("Save a report"); onClicked: reportDialog.show() }
            }
        }
    }

    // ================= nothing to add: what runs now =================
    PageHero {
        visible: !page.hasCard && Hardware.ready
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            id: heroRow
            width: parent.width
            spacing: 18
            Column {
                id: usedCol
                width: Math.round((parent.width - heroRow.spacing) * 0.58)
                spacing: 10
                Caps { text: qsTr("IN USE NOW") }
                Row {
                    spacing: 10
                    Text { id: bigCount; text: String(page.inUse.length); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.Bold }
                    Column {
                        anchors.verticalCenter: bigCount.verticalCenter
                        Text { text: page.inUse.length === 1 ? qsTr("driver running") : qsTr("drivers running"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text {
                            text: page.nonFreeInUse.length === 0 ? qsTr("All of them free software") : qsTr("%1 free, %2 non-free").arg(page.freeCount).arg(page.nonFreeInUse.length)
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                Rectangle {
                    width: parent.width; height: 8
                    radius: page.c.square ? 0 : 4
                    color: page.mono ? page.c.bg : Paint.alpha(page.c.warn, 0.55)
                    border.width: page.mono ? 1 : 0; border.color: page.c.text
                    clip: true
                    Rectangle { width: page.inUse.length ? parent.width * page.freeCount / page.inUse.length : 0; height: parent.height; radius: parent.radius; color: page.mono ? page.c.text : page.hue.mid }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("%1 free drivers, %2 non-free").arg(page.freeCount).arg(page.nonFreeInUse.length)
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: page.inUse.slice(0, 18)
                        delegate: Rectangle {
                            id: tile
                            required property var modelData
                            width: modText.implicitWidth + 24; height: 26
                            radius: page.c.square ? 0 : 6
                            color: page.mono ? page.c.bg : tile.modelData.free ? page.c.card : Paint.alpha(page.c.warn, 0.16)
                            border.width: 1
                            border.color: page.mono ? page.c.text : tile.modelData.free ? page.hue.line : page.c.warn
                            Rectangle { x: 7; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: page.c.square ? 0 : 3; color: page.mono ? page.c.text : tile.modelData.free ? page.c.ok : page.c.warn }
                            Text { id: modText; x: 17; anchors.verticalCenter: parent.verticalCenter; text: tile.modelData.module; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11) }
                            Accessible.role: Accessible.StaticText
                            Accessible.name: tile.modelData.module + ", " + (tile.modelData.free ? qsTr("free") : qsTr("non-free")) + ", " + tile.modelData.device
                        }
                    }
                }
            }
            Column {
                width: parent.width - usedCol.width - heroRow.spacing
                spacing: 10
                Caps { text: qsTr("FOR THIS COMPUTER") }
                Rectangle {
                    width: parent.width
                    height: allSet.implicitHeight + 28
                    radius: page.c.itemRadius
                    color: page.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.mono ? page.c.text : page.hue.line
                    Column {
                        id: allSet
                        x: 14; y: 14
                        width: parent.width - 28
                        spacing: 8
                        Rectangle {
                            width: 34; height: 34; radius: page.c.square ? 0 : 17
                            color: page.mono ? page.c.bg : Paint.alpha(page.c.ok, 0.15)
                            border.width: page.mono ? 1 : 0; border.color: page.c.text
                            Glyph { anchors.centerIn: parent; px: 18; stroke: 2.6; d: page.checkD; ink: page.mono ? page.c.text : page.c.ok }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Nothing to add"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Every device in this computer works with Zirah’s free drivers. A card that needs its maker’s driver, such as NVIDIA’s, is offered here as a signed add-on."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }
    }

    // ================= other add-ons on this computer =================
    readonly property var others: {
        Addons.list
        return Addons.list.filter(a => a.kind !== "graphics" && (a.installed || a.merged))
    }
    Card {
        visible: page.others.length > 0
        width: parent.width
        Item {
            width: parent.width; height: 44
            Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Other add-ons"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        Repeater {
            model: page.others
            delegate: Item {
                id: oa
                required property var modelData
                width: page.width; height: 56
                FxIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 30; iconId: "drivers" }
                Column {
                    x: 58; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - oaPill.width - oaBtn.width - 48
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: oa.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: [oa.modelData.size > 0 ? Addons.bytes(oa.modelData.size) : "", (oa.modelData.versions || []).length ? qsTr("kept for %1").arg(oa.modelData.versions.join(", ")) : "",
                               oa.modelData.reason || ""].filter(x => x).join(" · ")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Pill {
                    id: oaPill
                    anchors.right: oaBtn.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    kind: ({ on: "ok", ready: "info", installing: "info", waiting: "warn", bad: "bad", removing: "info" })[oa.modelData.state] || "none"
                    text: ({ on: qsTr("In use"), ready: qsTr("At the next restart"), installing: qsTr("Downloading"), waiting: qsTr("Waiting for this version’s"),
                             bad: qsTr("Didn’t load"), removing: qsTr("Removed at the next restart") })[oa.modelData.state] || qsTr("Not installed")
                }
                PushButton {
                    id: oaBtn
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    visible: oa.modelData.installed
                    text: qsTr("Remove…")
                    enabled: !page.busy
                    onClicked: Addons.remove(oa.modelData.name)
                }
            }
        }
    }

    // ================= the rest of this computer =================
    Column {
        visible: Hardware.ready
        width: parent.width
        spacing: 7
        Text { text: qsTr("The rest of this computer"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
        Row {
            width: parent.width
            spacing: 10
            Repeater {
                model: {
                    const out = []
                    const groups = Hardware.groups || []
                    for (let i = 0; i < groups.length && out.length === 0; ++i) {
                        if (groups[i].key !== "Network") continue
                        const r = (groups[i].rows || [])[0]
                        if (r) out.push(["network", (r.detail.indexOf("Wi-Fi") >= 0 ? qsTr("Wi-Fi") : qsTr("Network")) + " · " + r.name,
                                         r.kind === "ok" ? qsTr("Free driver, in Zirah") : r.driver])
                    }
                    out.push(["hardware", qsTr("Firmware for every part"), qsTr("In the system image, updated with Zirah")])
                    out.push(["printers", qsTr("Printers"), qsTr("Driverless printing: no driver needed")])
                    return out
                }
                delegate: Rectangle {
                    required property var modelData
                    width: (parent.width - 20) / 3
                    height: Math.max(52, restText.implicitHeight + 20)
                    radius: page.c.radius
                    color: page.c.card
                    border.width: 1; border.color: page.c.cardBorder
                    FxIcon { id: restIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 30; iconId: modelData[0] }
                    Column {
                        id: restText
                        x: 52; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 12
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[2]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
    }

    // ---- every driver running now (depth on demand) ------------------------------------------
    Card {
        visible: Hardware.ready && page.hasCard
        width: parent.width
        Item {
            width: parent.width; height: 44
            Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Drivers in use"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Pill { text: qsTr("%1 free").arg(page.freeCount); kind: "ok" }
                Pill { visible: page.nonFreeInUse.length > 0; text: qsTr("%1 non-free").arg(page.nonFreeInUse.length); kind: "warn" }
            }
        }
        Flow {
            x: 16; width: parent.width - 32
            spacing: 6
            bottomPadding: 14
            Repeater {
                model: page.inUse
                delegate: Rectangle {
                    required property var modelData
                    width: drvText.implicitWidth + 16; height: 24
                    radius: page.c.square ? 0 : 5
                    color: page.mono ? page.c.bg : modelData.free ? Paint.alpha(page.c.text, 0.06) : Paint.alpha(page.c.warn, 0.16)
                    border.width: page.mono ? 1 : 0; border.color: page.c.text
                    Text { id: drvText; anchors.centerIn: parent; text: modelData.module; color: page.c.text; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11) }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.module + ", " + modelData.device + ", " + (modelData.free ? qsTr("free") : qsTr("non-free"))
                }
            }
        }
    }

    function askRestart() {
        if (!host) { UpdatesInfo.restart(); return }
        host.confirm.ask(qsTr("Restart now?"), qsTr("This computer restarts so the change takes effect. Save your work in other apps first."),
                         qsTr("Restart now"), () => UpdatesInfo.restart(), { danger: false })
    }
    function askRemove() {
        if (!host) { Addons.remove(gx.name); return }
        host.confirm.ask(qsTr("Remove NVIDIA’s driver?"),
                         qsTr("The free driver takes over at the next restart. Games and 3D are slower with it. You can install the add-on again at any time."),
                         qsTr("Remove…"), () => Addons.remove(gx.name), { danger: true })
    }
    ReportDialog { id: reportDialog; host: page.host }
}
