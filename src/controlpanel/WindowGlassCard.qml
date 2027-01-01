import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel

// Control Panel › Appearance › See-through windows: how much of the desktop
// behind shows through the windows, and the cards that open over them. Every
// look has it since 0.9.14 (the board in out/glass-0914, sheet 3), drawn in
// the look's own controls: Frosted's and Glass's glass lets the blurred
// desktop through, Gel's gradient thins into tinted gel, the classic looks'
// striped frames open like slats, Mono's frame opens in an ordered dither
// onto its own 1-bit wallpaper. Panels and pages stay solid in all of them.
// Kept for each look on its own, in shell.json prefs "look.window.<style>"
// ("look.window.glass"; 0..100, -1 Zirah's own: 30% for Frosted and Glass,
// Solid for the others; common/windowlevel.h): the card and Back to Zirah's
// own change the current look's only, and every app's Theme.winSee follows
// it, held to the look's own clear end (Theme.winMost). Without blur
// (on battery under Auto, Balanced, Basic, no GPU) nothing behind shows.
// The pictures are drawn by the windows' own backdrop over a drawn desktop.
Card {
    id: card
    property var host
    padding: 16
    spacing: 14
    readonly property var t: Theme.t
    readonly property var prefs: Appearance.prefs || ({})
    readonly property string look: t.style           // frosted glass gel unix gray mono
    readonly property bool mono: look === "mono"
    readonly property bool classic: look === "unix" || look === "gray"
    readonly property bool radios: classic || mono
    readonly property bool solidOnly: prefs["a11y.solid"] === true
    // The slider's clear end and Zirah's own, in percent
    readonly property int most: Math.round(Theme.winMost * 100)
    readonly property int own: Math.round(Theme.winOwn * 100)
    // This look's own level: each look keeps its own (0.9.14)
    readonly property string levelKey: "look.window." + look
    readonly property int chosen: { const v = Number(prefs[levelKey]); return isNaN(v) || v < 0 ? -1 : v }
    readonly property int value: solidOnly ? 0 : Math.min(most, chosen < 0 ? own : chosen)
    readonly property bool noGpu: Appearance.effects === "Auto" && !Appearance.gpu
    readonly property bool onBattery: Appearance.effects === "Auto" && Appearance.level === "Balanced"
    // Mono's dither needs no blur: it only ever shows its own wallpaper
    readonly property bool canSet: !solidOnly && (mono || !noGpu)
    function set(v) { const why = ControlPanel.setPref(levelKey, v); if (why && host) host.toast(why) }
    function pick(v) { set(v === own ? -1 : v) }
    function percent(v) { return qsTr("%1%", "a percentage").arg(v) }

    // The layout: the picture beside the controls, or above them when narrow
    readonly property real inner: width - 2 * padding
    readonly property bool wide: inner >= 640
    readonly property real picW: wide ? Math.min(330, Math.round(inner * 0.42)) : Math.min(inner, 344)
    readonly property real picH: Math.round(picW * 0.64)
    readonly property real colW: wide ? inner - picW - 24 : inner
    readonly property real tileW: Math.min(132, Math.floor((colW - 28) / 3))
    readonly property real tileH: Math.round(tileW * 0.64)
    readonly property var choices: [0, 30, most]
    readonly property color ink: c.text
    readonly property color link: mono ? c.text : c.accent

    component Small: Text { width: parent ? parent.width : 0; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap; lineHeight: 1.1 }
    component Link: Text {
        signal activated()
        color: card.link
        font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.underline: card.mono || linkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: activated()
        MouseArea { id: linkMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.activated() }
    }

    // ---- A desktop with a window of the look in front of a busy one ---------------
    // level: how open (0..1), as chosen; what shows is what a window shows at it
    component Scene: Item {
        id: sc
        property real level: 0
        readonly property var t: Theme.t
        readonly property real open: Math.max(0, Math.min(Theme.winMost, level))
        readonly property real clear: Theme.level !== "Full" || t.winKind === "checker" ? 0 : open
        readonly property real blend: t.winKind === "glass" ? Math.min(1, clear / Math.max(0.01, 1 - Qt.color(t.winTint).a))
                                                            : (open > 0 ? Math.min(1, clear / open) : 0)
        readonly property bool mono: t.style === "mono"
        readonly property color paper: { const k = Qt.color(t.cBg); return Qt.rgba(k.r, k.g, k.b, 1) }
        readonly property color ink: t.cText
        readonly property real gap: Math.min(t.panelGap, 5)
        readonly property bool zirahs: Theme.wallpaperSource.startsWith("file:///usr/share/zirah/wallpapers/")
        clip: true

        // The desktop: the person's wallpaper (Mono's at one picture pixel to
        // one screen pixel, so it stays black and white)
        Rectangle { anchors.fill: parent; color: sc.t.wall }
        Image {
            visible: !sc.mono || !sc.zirahs
            anchors.fill: parent
            source: Theme.wallpaperSource
            sourceSize: Qt.size(480, 300)
            fillMode: Image.PreserveAspectCrop
            smooth: !sc.mono
            asynchronous: true
        }
        Image {
            readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
            readonly property int pw: Math.min(3840, Math.ceil(sc.width * dpr))
            readonly property int ph: Math.min(2400, Math.ceil(sc.height * dpr))
            visible: sc.mono && sc.zirahs
            source: visible ? Theme.wallpaperSource : ""
            sourceClipRect: Qt.rect(Math.floor((3840 - pw) / 2), Math.floor((2400 - ph) / 2), pw, ph)
            width: pw / dpr; height: ph / dpr
            smooth: false
            asynchronous: true
        }
        // The top bar
        Rectangle { width: parent.width; height: 10; color: sc.t.barSolid; opacity: 0.94 }
        // The window behind: a page of words
        Rectangle {
            id: behind
            x: Math.round(sc.width * 0.04); y: Math.round(sc.height * 0.12)
            width: Math.round(sc.width * 0.5); height: Math.round(sc.height * 0.76)
            radius: sc.t.winRadius ? Math.round(sc.t.winRadius * 0.6) : 0
            color: sc.paper
            border.width: 1; border.color: sc.mono ? sc.ink : sc.t.winOutline
            Column {
                x: 9; y: 9; width: parent.width - 18
                spacing: 5
                Rectangle { width: parent.width * 0.62; height: 4; radius: 2; color: sc.ink }
                Repeater {
                    model: [0.92, 0.78, 0.88, 0.6, 0.95, 0.82, 0.7, 0.9, 0.55, 0.86, 0.74, 0.9, 0.66]
                    delegate: Rectangle { required property real modelData; width: parent.width * modelData; height: 3; radius: 1.5; color: sc.ink; opacity: sc.mono ? 1 : 0.55 }
                }
            }
        }
        // The window in front
        Item {
            id: front
            x: Math.round(sc.width * 0.36); y: Math.round(sc.height * 0.26)
            width: Math.round(sc.width * 0.6); height: Math.round(sc.height * 0.68)
            readonly property real r: sc.t.winRadius || 0
            Rectangle {
                visible: sc.t.hardShadow === true
                x: 3; y: 3; width: parent.width; height: parent.height
                color: sc.mono ? sc.ink : Qt.rgba(0, 0, 0, 0.4)
            }
            Rectangle {
                visible: sc.t.hardShadow !== true
                x: -1; y: 3; width: parent.width + 2; height: parent.height + 1; radius: front.r + 1
                color: Qt.rgba(0, 0, 0, sc.t.dark ? 0.35 : 0.16)
            }
            Item {
                anchors.fill: parent
                clip: true
                // What's behind the window, blurred by the compositor: colours
                // without words (only where the window lets it through)
                Item {
                    visible: sc.blend > 0
                    x: -front.x; y: -front.y; width: sc.width; height: sc.height
                    Image {
                        anchors.fill: parent
                        source: Theme.wallpaperSource
                        sourceSize: Qt.size(40, 25)
                        fillMode: Image.PreserveAspectCrop
                        smooth: true
                    }
                    Rectangle {
                        x: behind.x - 3; y: behind.y - 3; width: behind.width + 6; height: behind.height + 6; radius: behind.radius + 4
                        color: behind.color; opacity: 0.88
                        Column {
                            x: 10; y: 10; width: parent.width - 20
                            spacing: 4
                            Repeater {
                                model: 7
                                delegate: Rectangle { width: parent.width * (0.6 + 0.3 * ((index * 7) % 4) / 3); height: 5; radius: 2.5; color: sc.ink; opacity: 0.16 }
                            }
                        }
                    }
                }
                WindowBackdrop { anchors.fill: parent; radius: front.r; open: sc.open; clear: sc.clear; soft: Math.max(12, Math.round(144 * front.width / 900)) }
                // Its buttons
                Row {
                    x: 7; y: 5; spacing: 3
                    Repeater {
                        model: 3
                        delegate: Rectangle {
                            width: 7; height: 7
                            radius: sc.t.wbShape === "square" ? 0 : 3.5
                            gradient: Gradient {
                                GradientStop { position: 0; color: sc.t.wbFill[0] || "#CBD5E1" }
                                GradientStop { position: 1; color: sc.t.wbFill[sc.t.wbFill.length - 1] || "#CBD5E1" }
                            }
                            border.width: sc.t.wbBorder ? 1 : 0; border.color: sc.t.wbBorder || "transparent"
                        }
                    }
                }
                // Its sidebar and page, floating as in every Zirah window
                Panel {
                    id: frontSide
                    kind: "side"
                    x: Math.max(sc.gap, 2); y: 18
                    width: Math.round(front.width * 0.3); height: front.height - y - Math.max(sc.gap, 2)
                    Column {
                        x: 6; y: 7; width: parent.width - 12
                        spacing: 6
                        Repeater {
                            model: 5
                            delegate: Rectangle {
                                required property int index
                                width: parent.width * (index === 1 ? 1 : 0.8 - 0.1 * (index % 2)); height: index === 1 ? 7 : 3; radius: index === 1 ? 2 : 1.5
                                color: index === 1 ? sc.t.cSelBg : sc.t.sideText
                                opacity: index === 1 || sc.mono ? 1 : 0.5
                            }
                        }
                    }
                }
                Panel {
                    kind: "content"
                    x: frontSide.x + frontSide.width + Math.max(sc.gap, 2); y: 18
                    width: front.width - x - Math.max(sc.gap, 2); height: frontSide.height
                    Grid {
                        x: 8; y: 8
                        columns: 3; spacing: 7
                        Repeater {
                            model: 6
                            delegate: Rectangle {
                                width: 17; height: 13
                                radius: Theme.c.square ? 0 : 3
                                color: sc.mono ? sc.paper : Theme.c.accent
                                opacity: sc.mono ? 1 : 0.75
                                border.width: sc.mono ? 1 : 0; border.color: sc.ink
                            }
                        }
                    }
                }
            }
            Rectangle { anchors.fill: parent; radius: front.r; color: "transparent"; border.width: 1; border.color: sc.mono ? sc.ink : sc.t.winOutline }
        }
    }

    // ---- The slider, in the look's own controls -----------------------------------
    // Frosted: a thin line and a round knob. Glass: a glass tube and a bead.
    // Gel: a gel bar and a jelly knob. Unix Classic: a sunken trough, a
    // raised thumb and the number above it. Gray Classic: a thin channel, a
    // pointed thumb, ticks. Mono: a box filled in a dither as dense as the
    // window is open.
    component LookSlider: Item {
        id: sl
        property real value: 0
        property real most: 60
        property real own: 30
        signal moved(real v)
        readonly property var t: Theme.t
        readonly property var c: Theme.c
        readonly property string kind: t.style
        readonly property bool night: t.dark === true
        readonly property real inset: kind === "unix" ? 2 : 0
        readonly property real thumbW: kind === "unix" ? 34 : kind === "gray" ? 14 : kind === "mono" ? 12 : kind === "frosted" ? 18 : 24
        readonly property real frac: most > 0 ? Math.max(0, Math.min(1, value / most)) : 0
        readonly property real thumbX: inset + (width - 2 * inset - thumbW) * frac
        readonly property real ownX: inset + thumbW / 2 + (width - 2 * inset - thumbW) * (most > 0 ? Math.min(1, own / most) : 0)
        readonly property real trackBottom: kind === "unix" ? 36 : kind === "gray" ? 14 : kind === "mono" ? 19 : kind === "gel" ? 18 : kind === "glass" ? 17 : 15
        implicitHeight: kind === "unix" ? 40 : kind === "gray" ? 36 : 26
        opacity: enabled ? 1 : 0.5
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("How see-through windows are")
        function w(a) { return Qt.rgba(1, 1, 1, a) }

        // Frosted
        Item {
            visible: sl.kind === "frosted"
            anchors.fill: parent
            Rectangle { y: 11; width: parent.width; height: 4; radius: 2; color: sl.c.tOff; border.width: sl.c.tOffBorder !== "transparent" ? 1 : 0; border.color: sl.c.tOffBorder }
            Rectangle { y: 11; width: Math.max(4, sl.thumbX + sl.thumbW / 2); height: 4; radius: 2; color: sl.c.accent }
            Rectangle {
                x: sl.thumbX; y: 4; width: 18; height: 18; radius: 9
                color: "#FFFFFF"
                border.width: sl.activeFocus ? 2 : 1; border.color: sl.activeFocus ? sl.c.accent : sl.c.sBorder
            }
        }
        // Glass: a tube of glass, the blue inside it, a glass bead
        Item {
            visible: sl.kind === "glass"
            anchors.fill: parent
            Rectangle {
                y: 9; width: parent.width; height: 8; radius: 4
                color: sl.night ? sl.w(0.10) : sl.w(0.55)
                border.width: 1; border.color: sl.night ? Qt.rgba(140 / 255, 210 / 255, 190 / 255, 0.45) : Qt.rgba(30 / 255, 110 / 255, 90 / 255, 0.5)
                Rectangle { x: 4; y: 1; width: parent.width - 8; height: 1; color: sl.w(sl.night ? 0.18 : 1) }
            }
            Rectangle {
                x: 1; y: 10; width: Math.max(6, sl.thumbX + sl.thumbW / 2 - 1); height: 6; radius: 3
                gradient: Gradient {
                    GradientStop { position: 0; color: "#7FB0FF" }
                    GradientStop { position: 0.6; color: "#2563EB" }
                    GradientStop { position: 1; color: "#1E4FC0" }
                }
            }
            Rectangle { x: sl.thumbX + 1; y: 3; width: 24; height: 24; radius: 12; color: Qt.rgba(10 / 255, 50 / 255, 44 / 255, 0.25) }
            Rectangle {
                x: sl.thumbX; y: 1; width: 24; height: 24; radius: 12
                border.width: 1; border.color: sl.night ? Qt.rgba(170 / 255, 236 / 255, 212 / 255, 0.6) : Qt.rgba(14 / 255, 70 / 255, 58 / 255, 0.55)
                gradient: Gradient {
                    GradientStop { position: 0; color: sl.night ? sl.w(0.5) : "#FFFFFF" }
                    GradientStop { position: 0.45; color: sl.night ? Qt.rgba(120 / 255, 190 / 255, 170 / 255, 0.4) : Qt.rgba(230 / 255, 248 / 255, 242 / 255, 0.95) }
                    GradientStop { position: 1; color: sl.night ? Qt.rgba(40 / 255, 110 / 255, 90 / 255, 0.6) : Qt.rgba(150 / 255, 210 / 255, 192 / 255, 0.95) }
                }
                Rectangle {
                    anchors.fill: parent; anchors.margins: 2; radius: 10
                    color: "transparent"
                    border.width: 1.5; border.color: sl.night ? Qt.rgba(84 / 255, 172 / 255, 146 / 255, 0.7) : Qt.rgba(128 / 255, 204 / 255, 180 / 255, 0.9)
                }
                Rectangle { x: 6; y: 3; width: 12; height: 6; radius: 3; color: sl.w(sl.night ? 0.5 : 0.95) }
            }
        }
        // Gel: a bar of blue gel and a jelly knob
        Item {
            visible: sl.kind === "gel"
            anchors.fill: parent
            Rectangle {
                y: 8; width: parent.width; height: 10; radius: 5
                border.width: 1; border.color: sl.night ? "#0B0F16" : "#9AA4B2"
                gradient: Gradient {
                    GradientStop { position: 0; color: sl.night ? "#1A1F27" : "#C3CAD4" }
                    GradientStop { position: 1; color: sl.night ? "#323A46" : "#EEF1F5" }
                }
            }
            Rectangle {
                y: 8; width: Math.max(10, sl.thumbX + sl.thumbW / 2); height: 10; radius: 5
                border.width: 1; border.color: "#2458B8"
                gradient: Gradient {
                    GradientStop { position: 0; color: "#A8CCFF" }
                    GradientStop { position: 0.48; color: "#4C8DF0" }
                    GradientStop { position: 0.52; color: "#2A6BD8" }
                    GradientStop { position: 1; color: "#5FA0F5" }
                }
            }
            Rectangle {
                x: sl.thumbX; y: 1; width: 24; height: 24; radius: 12
                border.width: 1; border.color: "#1A4E9E"
                gradient: Gradient {
                    GradientStop { position: 0; color: "#DCEBFF" }
                    GradientStop { position: 0.45; color: "#6FA5EE" }
                    GradientStop { position: 1; color: "#1E5FC9" }
                }
                Rectangle {
                    x: 5; y: 2; width: 14; height: 9; radius: 4.5
                    gradient: Gradient {
                        GradientStop { position: 0; color: sl.w(0.95) }
                        GradientStop { position: 1; color: sl.w(0.2) }
                    }
                }
            }
        }
        // Unix Classic: a scale of the nineties' workstations
        Item {
            visible: sl.kind === "unix"
            anchors.fill: parent
            Text {
                x: sl.thumbX; width: sl.thumbW
                horizontalAlignment: Text.AlignHCenter
                text: Math.round(sl.value)
                color: sl.c.text; font.family: sl.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Rectangle {
                y: 18; width: parent.width; height: 18
                color: sl.night ? "#2C303B" : "#9EA3B2"
                Rectangle { width: parent.width; height: 2; color: sl.t.bevelDark }
                Rectangle { width: 2; height: parent.height; color: sl.t.bevelDark }
                Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: sl.t.bevelLight }
                Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: sl.t.bevelLight }
            }
            Rectangle {
                x: sl.thumbX; y: 20; width: 34; height: 14
                color: sl.t.sBg
                Rectangle { width: parent.width; height: 2; color: sl.t.bevelLight }
                Rectangle { width: 2; height: parent.height; color: sl.t.bevelLight }
                Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: sl.t.bevelDark }
                Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: sl.t.bevelDark }
                Rectangle { x: 16; y: 2; width: 2; height: 10; color: sl.t.bevelDark }
                Rectangle { x: 18; y: 2; width: 1; height: 10; color: sl.t.bevelLight }
            }
        }
        // Gray Classic: a thin channel, a pointed thumb with grip lines, ticks under it
        Item {
            visible: sl.kind === "gray"
            anchors.fill: parent
            Rectangle {
                y: 9; width: parent.width; height: 5
                color: sl.night ? "#3A3A3A" : "#BBBBBB"
                border.width: 1; border.color: sl.t.cardBorder
                Rectangle { x: 1; y: 1; width: parent.width - 2; height: 1; color: sl.night ? "#000000" : "#555555" }
            }
            Repeater {
                model: Math.floor(sl.most / 10) + 1
                delegate: Rectangle {
                    required property int index
                    x: sl.thumbW / 2 + (sl.width - sl.thumbW) * (index * 10 / Math.max(1, sl.most))
                    y: 28; width: 1; height: (index * 10) % 30 === 0 ? 7 : 4
                    color: sl.c.text
                }
            }
            Canvas {
                id: pointer
                x: sl.thumbX; y: 2; width: 14; height: 22
                readonly property bool night: sl.night
                onNightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const g = ctx.createLinearGradient(0, 0, 14, 22)
                    g.addColorStop(0, sl.night ? "#6A6A6A" : "#FFFFFF")
                    g.addColorStop(1, sl.night ? "#2E2E2E" : "#AAAAAA")
                    ctx.beginPath()
                    ctx.moveTo(0.5, 0.5); ctx.lineTo(13.5, 0.5); ctx.lineTo(13.5, 14.5); ctx.lineTo(7, 21.5); ctx.lineTo(0.5, 14.5)
                    ctx.closePath()
                    ctx.fillStyle = g; ctx.fill()
                    ctx.lineWidth = 1; ctx.strokeStyle = sl.night ? "#000000" : "#000000"; ctx.stroke()
                    for (let i = 0; i < 3; ++i) {
                        ctx.fillStyle = sl.night ? "#1E1E1E" : "#555555"; ctx.fillRect(4, 5 + 3 * i, 6, 1)
                        ctx.fillStyle = sl.night ? "#8A8A8A" : "#FFFFFF"; ctx.fillRect(4, 6 + 3 * i, 6, 1)
                    }
                }
            }
        }
        // Mono: one bit, the chosen part in a dither as dense as the window is open
        Item {
            visible: sl.kind === "mono"
            anchors.fill: parent
            Rectangle { y: 7; width: parent.width; height: 12; color: sl.c.bg; border.width: 1; border.color: sl.c.text }
            Canvas {
                x: 2; y: 9; width: Math.max(0, sl.thumbX + sl.thumbW / 2 - 2); height: 8
                readonly property int level: Math.round(sl.value / 100 * 16)
                readonly property color ink: sl.c.text
                onLevelChanged: requestPaint()
                onInkChanged: requestPaint()
                onWidthChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const bayer = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
                    ctx.fillStyle = ink
                    for (let y = 0; y < height; ++y)
                        for (let x = 0; x < width; ++x)
                            if (bayer[4 * (y % 4) + (x % 4)] < level) ctx.fillRect(x, y, 1, 1)
                }
            }
            Rectangle {
                x: sl.thumbX; y: 2; width: 12; height: 22
                color: sl.c.text
                Rectangle { anchors.fill: parent; anchors.margins: 2; color: "transparent"; border.width: 1; border.color: sl.c.bg }
            }
        }
        // Zirah's own, marked under the track (Unix Classic shows the number instead)
        Rectangle {
            visible: sl.kind !== "unix" && sl.kind !== "gray"
            x: sl.ownX - 1; y: sl.trackBottom + 3; width: 2; height: 5
            color: sl.c.muted
        }
        // Where the keys are, on the looks that draw no ring of their own
        Rectangle {
            visible: sl.activeFocus && sl.kind !== "frosted"
            x: sl.thumbX - 3; y: sl.kind === "unix" ? 17 : 0
            width: sl.thumbW + 6; height: sl.kind === "unix" ? 20 : (sl.kind === "gray" ? 26 : 28)
            radius: sl.kind === "glass" || sl.kind === "gel" ? height / 2 : 0
            color: "transparent"; border.width: 2; border.color: sl.kind === "mono" ? sl.c.text : sl.c.accent
        }
        MouseArea {
            anchors.fill: parent
            enabled: sl.enabled
            cursorShape: Qt.PointingHandCursor
            function set(mx) {
                const f = Math.max(0, Math.min(1, (mx - sl.inset - sl.thumbW / 2) / Math.max(1, sl.width - 2 * sl.inset - sl.thumbW)))
                sl.moved(f * sl.most)
            }
            onPressed: (e) => { sl.forceActiveFocus(); set(e.x) }
            onPositionChanged: (e) => { if (pressed) set(e.x) }
        }
        Keys.onLeftPressed: if (enabled) sl.moved(Math.max(0, value - 5))
        Keys.onRightPressed: if (enabled) sl.moved(Math.min(most, value + 5))
    }

    // ---- The title: what windows are doing now -------------------------------------
    Item {
        width: parent.width
        height: title.implicitHeight
        Row {
            width: parent.width - lookName.implicitWidth - 12
            spacing: 10
            Text { id: title; text: qsTr("See-through windows"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            // The look's own lamp, while windows are open
            Item {
                visible: card.value > 0 && status.open
                width: 10; height: 10
                anchors.verticalCenter: title.verticalCenter
                Rectangle {
                    anchors.centerIn: parent
                    width: card.look === "frosted" ? 7 : card.look === "gel" ? 10 : card.look === "mono" ? 8 : 9
                    height: width
                    radius: card.look === "unix" || card.look === "mono" ? 0 : width / 2
                    color: card.mono ? card.c.text : card.c.ok
                    border.width: card.look === "glass" || card.look === "gel" ? 1 : 0
                    border.color: card.look === "gel" ? "#166534" : Qt.rgba(20 / 255, 86 / 255, 70 / 255, 0.4)
                    gradient: card.look === "glass" || card.look === "gel" ? lampShine : null
                    Gradient {
                        id: lampShine
                        GradientStop { position: 0; color: "#E7FFE9" }
                        GradientStop { position: 0.5; color: "#4ADE80" }
                        GradientStop { position: 1; color: "#15803D" }
                    }
                }
            }
            Text {
                id: status
                anchors.baseline: title.baseline
                // Open now: the look's own words. Mono's dither needs no blur.
                readonly property bool open: !card.solidOnly && (card.mono || !(card.noGpu || Appearance.level !== "Full"))
                text: card.solidOnly ? qsTr("Solid while Reduce transparency is on (Accessibility)")
                    : card.mono ? (card.value === 0 ? qsTr("Solid now") : qsTr("Dither open now"))
                    : card.noGpu ? qsTr("Solid: no GPU to blur with")
                    : card.onBattery ? qsTr("Solid on battery, until you plug in")
                    : Appearance.level === "Balanced" ? qsTr("Solid while Effects is on %1").arg(qsTr("Balanced"))
                    : Appearance.level === "Basic" ? qsTr("Solid while Effects is on %1").arg(qsTr("Basic", "effects"))
                    : card.value === 0 ? qsTr("Solid now")
                    : card.look === "glass" ? qsTr("Clear glass now")
                    : card.look === "gel" ? qsTr("Gel now")
                    : card.classic ? qsTr("Frame open now")
                    : qsTr("Blurred glass now")
                color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Text {
            id: lookName
            anchors.right: parent.right
            y: title.baselineOffset - baselineOffset
            text: Theme.displayName(Appearance.theme, Appearance.dark)
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    Item {
        width: parent.width
        height: card.wide ? Math.max(picCol.height, side.height) : picCol.height + 16 + side.height

        // ---- The live picture, and what this look does ---------------------------
        Column {
            id: picCol
            width: card.picW
            spacing: 10
            Item {
                width: card.picW; height: card.picH
                // Glass: the picture sits in a green-edged pane of its own
                Rectangle {
                    visible: card.look === "glass"
                    anchors.fill: parent; anchors.margins: -4
                    radius: 6
                    color: "transparent"
                    border.width: 3; border.color: (card.t.paneEdge || [])[1] || "transparent"
                }
                Rectangle {
                    visible: card.t.hardShadow === true
                    x: 3; y: 3; width: parent.width; height: parent.height
                    color: card.mono ? card.c.text : Qt.rgba(0, 0, 0, 0.3)
                }
                Scene {
                    anchors.fill: parent
                    level: card.value / 100
                }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 1; border.color: card.mono ? card.c.text : card.t.winOutline
                }
            }
            Text {
                width: parent.width
                text: card.look === "glass" ? qsTr("Clear glass: the pane lets the desktop through, blurred; the panels are painted on it, so words stay sharp at every level.")
                    : card.look === "gel" ? qsTr("Gel: the blue frame thins into tinted gel. The sidebar and the pages stay solid. Zirah’s own: Solid, as Gel has always been.")
                    : card.classic ? qsTr("The panels stay solid; only the striped frame opens, like slats, onto the blurred desktop. Zirah’s own: Solid.")
                    : card.mono ? qsTr("One bit only: the frame opens in an ordered dither, in black and white, never grey. Its holes show Mono’s own pictures; with its pattern or any other picture, plain black (white at night). Zirah’s own: Solid.")
                    : qsTr("Frosted glass: the frame and the sidebar let the blurred desktop through. Words stay on near-solid white.")
                color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap; lineHeight: 1.1
            }
        }

        // ---- The three pictures to pick from, and the slider ---------------------
        Column {
            id: side
            x: card.wide ? card.picW + 24 : 0
            y: card.wide ? 0 : picCol.height + 16
            width: card.colW
            spacing: 10

            Item {
                width: parent.width; height: howName.implicitHeight
                Text { id: howName; text: qsTr("How much shows through"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text {
                    anchors.right: parent.right; anchors.baseline: howName.baseline
                    text: card.value === 0 ? qsTr("Solid") : qsTr("%1% clear").arg(card.value)
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Row {
                spacing: 14
                Repeater {
                    model: card.choices
                    delegate: Column {
                        id: choice
                        required property int modelData
                        readonly property bool on: card.value === modelData
                        readonly property string name: modelData === 0 ? qsTr("Solid") : card.percent(modelData)
                        spacing: 6
                        opacity: card.canSet ? 1 : 0.5
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData === card.own ? qsTr("Zirah’s own · %1").arg(name) : name
                        Accessible.checked: on
                        Accessible.onPressAction: if (card.canSet) card.pick(modelData)
                        Item {
                            width: card.tileW; height: card.tileH
                            Item {
                                anchors.fill: parent
                                clip: true
                                // The front window's corner over the window behind
                                Scene {
                                    width: card.picW; height: card.picH
                                    x: -Math.round(card.picW * 0.36) + 10
                                    y: -Math.round(card.picH * 0.26) + 8
                                    level: choice.modelData / 100
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: choice.on ? -2 : 0
                                radius: card.c.square ? 0 : (choice.on ? 8 : 6)
                                color: "transparent"
                                border.width: choice.on ? (card.mono ? 3 : 2) : 1
                                border.color: choice.on ? card.link : (card.look === "glass" ? ((card.t.paneEdge || [])[1] || card.c.divider) : card.c.divider)
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: card.canSet
                                cursorShape: Qt.PointingHandCursor
                                onClicked: card.pick(choice.modelData)
                            }
                        }
                        Row {
                            spacing: 5
                            // The classic looks and Mono: their own round (or diamond) buttons
                            Item {
                                visible: card.radios
                                width: 12; height: 12
                                anchors.verticalCenter: parent.verticalCenter
                                Rectangle {
                                    visible: card.look === "unix"
                                    anchors.centerIn: parent
                                    width: 9; height: 9; rotation: 45
                                    color: choice.on ? card.c.accent : card.t.sBg
                                    border.width: 1; border.color: choice.on ? card.t.bevelDark : card.t.bevelLight
                                    Rectangle { anchors.fill: parent; anchors.margins: 1; color: "transparent"; border.width: 1; border.color: choice.on ? card.t.bevelLight : card.t.bevelDark; opacity: 0.8 }
                                }
                                Rectangle {
                                    visible: card.look !== "unix"
                                    anchors.fill: parent; radius: 6
                                    color: card.c.bg
                                    border.width: 1; border.color: card.c.text
                                    Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: card.c.text }
                                }
                            }
                            Rectangle {
                                width: capText.implicitWidth + (card.mono && choice.on ? 8 : 0); height: capText.implicitHeight + 2
                                color: card.mono && choice.on ? card.c.text : "transparent"
                                Text {
                                    id: capText
                                    anchors.centerIn: parent
                                    text: choice.modelData === card.own ? qsTr("Zirah’s own · %1").arg(choice.name) : choice.name
                                    color: card.mono && choice.on ? card.c.bg : (choice.on && !card.radios ? card.link : card.c.text)
                                    font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                                    font.weight: choice.on && !card.radios ? Font.DemiBold : Font.Normal
                                }
                            }
                        }
                    }
                }
            }
            LookSlider {
                id: slider
                width: parent.width
                most: card.most
                own: card.own
                value: card.value
                enabled: card.canSet
                // In steps of 5, and the look's own end
                onMoved: (v) => card.set(card.most - v < 2.5 ? card.most : Math.min(card.most, Math.round(v / 5) * 5))
            }
            Item {
                width: parent.width; height: ownLink.implicitHeight
                Text { text: qsTr("Solid"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                // Zirah's own: a link back to it once something else is chosen
                Text {
                    id: ownLink
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(implicitWidth, parent.width - 2 * endText.width - 16)
                    elide: Text.ElideRight
                    readonly property bool back: card.chosen >= 0 && !card.solidOnly
                    text: back ? qsTr("Back to Zirah’s own (%1)").arg(card.own === 0 ? qsTr("Solid") : card.percent(card.own))
                               : qsTr("Zirah’s own", "how see-through windows are")
                    color: back ? card.link : card.c.muted
                    font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.underline: back
                    font.weight: card.chosen < 0 ? Font.DemiBold : Font.Normal
                    MouseArea { anchors.fill: parent; anchors.margins: -4; enabled: parent.back; cursorShape: Qt.PointingHandCursor; onClicked: card.set(-1) }
                    Accessible.role: back ? Accessible.Button : Accessible.StaticText
                    Accessible.name: back ? qsTr("Back to Zirah’s own for windows") : text
                }
                Text {
                    id: endText
                    anchors.right: parent.right
                    text: card.look === "glass" ? qsTr("Clear", "see-through windows: the clear end")
                        : card.look === "gel" ? qsTr("Clear gel")
                        : card.classic ? qsTr("Open", "see-through windows: the open end")
                        : card.mono ? qsTr("Half", "see-through windows: Mono's open end")
                        : qsTr("As in 0.9.6")
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
            Small { text: qsTr("Windows, and the cards that open from the top bar. Each look keeps its own level; the top bar and the dock have theirs, in Desktop & Dock.") }
            // (Mono needs no blur: its holes only ever show its own 1-bit wallpaper)
            Small { visible: !card.mono; text: qsTr("Without blur (on battery, on Basic, without a GPU) windows show your wallpaper softened, never what’s behind them.") }
            Link { text: qsTr("Desktop & Dock…"); onActivated: if (card.host) card.host.open("desktop") }
        }
    }
}
