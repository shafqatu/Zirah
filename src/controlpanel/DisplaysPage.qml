import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Displays (designed on the canvas board "Displays"):
// - your screen drawn with the desktop on it at the size you chose, or your
//   screens where they sit, dragged to place them, with the white bar on the
//   one that has the top bar and the dock;
// - how bright the built-in screen is, with the drawn one going darker along;
// - how big things look, as pictures of the whole screen at each size, with
//   all sizes in quarter steps and what stays sharp at each;
// - resolution, refresh rate and rotation, which ask "Keep?" and go back by
//   themselves after 15 seconds;
// - night light on a day's arc: sunset to sunrise where the time zone is, or
//   hours you set, and how warm.
// Sizes are kept at once; the shell puts them back at login and when a
// screen is plugged in (see common/screens.h).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#2563EB"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property bool dark: Paint.isDark(c)
    readonly property string style: t.style || "frosted"
    readonly property bool classic: style === "unix" || style === "gray"

    // ---- The screens -------------------------------------------------------------
    readonly property bool ready: Displays.available
    readonly property var outputs: Displays.outputs
    property string selected: ""
    readonly property var output: {
        for (const o of page.outputs) if (o.name === page.selected) return o
        for (const o of page.outputs) if (o.main) return o
        return page.outputs.length ? page.outputs[0] : null
    }
    readonly property bool several: outputs.length > 1
    readonly property real curScale: output ? output.scale : 1
    // The screen's pixels as they stand (a screen on its side swaps them)
    readonly property int pxW: output ? (output.sideways ? output.current.height : output.current.width) || 0 : 0
    readonly property int pxH: output ? (output.sideways ? output.current.width : output.current.height) || 0 : 0
    property bool allSizes: false
    property bool showMore: false

    function looks(s, w, h) { return Math.round((w || page.pxW) / s) + " × " + Math.round((h || page.pxH) / s) }
    function pct(s) { return Math.round(s * 100) + "%" }
    function hz(r) { return (Math.round(r * 100) / 100) + " Hz" }
    // How bright a screen is drawn: the built-in one as its lamp is, the others full
    function lightOf(o) { return o && o.builtIn === true && Displays.brightness >= 0 ? Displays.brightness / 100 : 1 }
    function report(why) { if (why && host) host.toast(why) }
    function setScale(s) { report(Displays.setScale(page.output.name, s)) }
    // Quarter steps that leave at least 800 points across
    function stepsFor(o) {
        const w = o ? (o.sideways ? o.current.height : o.current.width) : 0
        const list = []
        for (let s = 3; s >= 0.999; s -= 0.25) if (w / s >= 800 || s === 1) list.push(Math.round(s * 100) / 100)
        return list
    }
    // Five pictures around the Default, always including the size in use
    function tileScales(o) {
        const all = stepsFor(o)
        if (all.length <= 5) return all
        let i = Math.max(0, all.findIndex((s) => Math.abs(s - o.defaultScale) < 0.01))
        let start = Math.max(0, Math.min(all.length - 5, i - 2))
        const cur = all.findIndex((s) => Math.abs(s - o.scale) < 0.01)
        if (cur >= 0 && cur < start) start = cur
        if (cur >= 0 && cur >= start + 5) start = cur - 4
        return all.slice(start, start + 5)
    }

    // Colours for the little desktops, per theme
    readonly property color bezel: c.mono ? c.text : style === "unix" ? "#2A2D38" : style === "gray" ? "#3A3A3A" : dark ? "#0A0A0C" : "#1E293B"
    readonly property color deck: c.mono ? c.text : style === "unix" ? "#5E6373" : style === "gray" ? "#777777" : dark ? "#3F3F46" : "#A3B1C6"
    readonly property color miniBar: c.mono ? c.bg : style === "unix" ? "#B4B8C5" : style === "gray" ? "#E4E4E4" : dark ? Qt.rgba(0.1, 0.1, 0.11, 0.8) : Qt.rgba(1, 1, 1, 0.82)
    readonly property color miniWin: c.mono ? c.bg : style === "unix" ? "#D3D6DE" : dark ? "#2C2C30" : "#FFFFFF"
    readonly property color miniWin2: c.mono ? c.bg : style === "unix" ? "#C3C7D2" : style === "gray" ? "#EEEEEE" : dark ? "#232326" : "#F1F5F9"
    readonly property color miniTitle: c.mono ? c.text : style === "unix" ? "#5D6F99" : style === "gray" ? "#E4E4E4" : dark ? "#3F3F46" : style === "gel" ? "#BFDBFE" : "#E2E8F0"
    readonly property color miniInk: c.mono ? c.text : dark ? "#F4F4F5" : "#0F172A"
    readonly property color miniLine: c.mono ? c.text : dark ? Qt.rgba(1, 1, 1, 0.32) : Qt.rgba(0.06, 0.09, 0.16, 0.22)
    readonly property color miniDock: c.mono ? c.bg : style === "unix" ? "#B4B8C5" : style === "gray" ? "#DDDDDD" : dark ? Qt.rgba(0.15, 0.15, 0.16, 0.85) : Qt.rgba(1, 1, 1, 0.75)
    readonly property var tileWall: c.mono ? [c.bg, c.bg] : style === "unix" ? ["#5A8290", "#4A6F7B"] : style === "gray" ? ["#8A8FD6", "#7277C0"]
                                   : dark ? ["#3F3F46", "#1F1F23"] : style === "gel" ? ["#60A5FA", "#1D4ED8"] : ["#C7D7F2", "#93B4EA"]

    // A whole screen drawn small at size s: the top bar, two windows and the
    // dock in proportion. `boost` makes the window's "Aa" readable when tiny.
    component MiniDesk: Item {
        id: md
        property real s: 1
        property int pw: 1920
        property int ph: 1080
        property bool boost: false
        property bool photo: false
        property bool bar: true
        property bool dock: true
        property real light: 1             // the lamp behind it (Brightness)
        readonly property real f: width / Math.max(1, pw)
        clip: true
        // Darker, never black: the real one stays readable at 1% too. (Mono has no half tones.)
        Rectangle { z: 9; anchors.fill: parent; visible: md.light < 1 && !page.c.mono; color: "#000000"; opacity: (1 - md.light) * 0.62 }
        Rectangle {
            anchors.fill: parent
            visible: !md.photo
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0; color: page.tileWall[0] }
                GradientStop { position: 1; color: page.tileWall[1] }
            }
        }
        Wallpaper { anchors.fill: parent; visible: md.photo }
        Rectangle { visible: md.bar; width: parent.width; height: Math.max(2, 34 * md.s * md.f); color: page.miniBar }
        // A second window, behind
        Rectangle {
            x: (56 + 700) * md.s * md.f; y: Math.max(2, 34 * md.s * md.f) + 140 * md.s * md.f
            width: 560 * md.s * md.f; height: 380 * md.s * md.f
            radius: page.c.square ? 0 : 3; color: page.miniWin2
            border.width: page.c.mono || page.classic ? 1 : 0; border.color: page.c.mono ? page.c.text : "#2A2D38"
            Rectangle { width: parent.width; height: Math.max(1.5, 26 * md.s * md.f); color: page.miniTitle; radius: parent.radius }
        }
        // Notes, in front
        Rectangle {
            id: win
            x: 56 * md.s * md.f + 3; y: Math.max(2, 34 * md.s * md.f) + 30 * md.s * md.f
            width: 640 * md.s * md.f; height: 420 * md.s * md.f
            radius: page.c.square ? 0 : 3; color: page.miniWin; clip: true
            border.width: page.c.mono || page.classic ? 1 : 0; border.color: page.c.mono ? page.c.text : "#2A2D38"
            Rectangle { width: parent.width; height: Math.max(1.5, 26 * md.s * md.f); color: page.miniTitle; radius: parent.radius }
            Text {
                x: Math.max(2, 10 * md.s * md.f); y: Math.max(1.5, 26 * md.s * md.f) + Math.max(2, 8 * md.s * md.f)
                text: md.boost ? "Aa" : "Notes"
                color: page.miniInk; font.family: page.t.font; font.weight: Font.Bold
                font.pixelSize: Math.max(4, md.boost ? 3.6 * md.s + 2.4 : 15 * md.s * md.f * 1.4)
            }
            Column {
                x: Math.max(2, 10 * md.s * md.f); y: Math.max(1.5, 26 * md.s * md.f) + (md.boost ? 3.6 * md.s + 2.4 : 15 * md.s * md.f * 1.4) + 6 * md.s * md.f + 3
                spacing: Math.max(1, 9 * md.s * md.f)
                Repeater {
                    model: md.boost ? [0.78, 0.56, 0.66] : [0.82, 0.64, 0.74, 0.5, 0.7]
                    delegate: Rectangle { required property real modelData; width: win.width * modelData; height: Math.max(1, 6 * md.s * md.f); color: page.miniLine; radius: 1 }
                }
            }
        }
        // The dock
        Rectangle {
            visible: md.dock
            width: 330 * md.s * md.f; height: Math.max(4, 62 * md.s * md.f)
            x: (parent.width - width) / 2; y: parent.height - height - 8 * md.s * md.f
            radius: page.c.square ? 0 : Math.min(4, height / 3); color: page.miniDock
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            Row {
                anchors.centerIn: parent
                spacing: Math.max(1, 12 * md.s * md.f)
                visible: !md.boost
                Repeater {
                    model: page.c.mono ? [page.c.text, page.c.bg, page.c.text, page.c.bg, page.c.text] : ["#3B82F6", "#F59E0B", "#334155", "#8B5CF6", "#10B981"]
                    delegate: Rectangle { required property color modelData; width: 42 * md.s * md.f; height: width; radius: page.c.square ? 0 : width * 0.28; color: modelData
                                          border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                }
            }
        }
    }

    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "ok"       // ok, info, warn, none
        property string icon: ""
        readonly property color ink: page.c.mono ? page.c.text : kind === "ok" ? (page.dark ? "#4ADE80" : "#15803D") : kind === "warn" ? (page.dark ? "#FBBF24" : "#B45309")
                                         : kind === "info" ? (page.dark ? "#93C5FD" : page.hue.ink) : page.c.muted
        height: 24; width: pillRow.implicitWidth + 18
        radius: page.c.square ? 0 : 12
        color: page.c.mono ? page.c.bg : Paint.alpha(kind === "ok" ? "#16A34A" : kind === "warn" ? "#F59E0B" : kind === "info" ? page.hueColor : page.c.text, page.dark ? 0.18 : 0.11)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 5
            PathIcon { visible: pill.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; color: pill.ink; path: pill.icon }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: pill.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    component Tick: Rectangle {
        property bool on
        width: 16; height: 16; radius: page.c.square ? 0 : 8
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Rectangle { visible: parent.on; anchors.centerIn: parent; width: 6; height: 6; radius: page.c.square ? 0 : 3; color: page.c.mono ? page.c.bg : "#FFFFFF" }
    }
    // A card that is a choice: a ring when chosen
    component ChoiceCard: Rectangle {
        property bool on
        property bool hovered: false
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.dark ? 0.16 : 0.07))
                  : hovered ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
    }

    // ---- No screens to read --------------------------------------------------------
    PageHero {
        visible: !page.ready
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 16
            Rectangle {
                width: 52; height: 52; radius: page.c.square ? 0 : 12
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 28; lineWidth: 1.8; color: page.hue.ink; path: "M3 4h18v12H3z M8 20h8 M12 16v4" }
            }
            Text { width: parent.width - 68; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; text: Displays.error; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
        }
    }

    // ---- One screen: drawn, with the desktop on it at the size chosen ---------------
    PageHero {
        visible: page.ready && !page.several && page.output !== null
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 24
            // The screen: a laptop, a monitor, or a virtual machine's window
            Item {
                id: device
                width: 324; height: 214
                readonly property bool vm: page.output !== null && page.output.virtual === true
                readonly property bool laptop: page.output !== null && page.output.builtIn === true
                readonly property real aspect: page.pxH > 0 ? page.pxW / page.pxH : 1.6
                readonly property real sw: Math.min(300, 186 * aspect)
                readonly property real sh: sw / aspect
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Your screen at %1, looking like %2").arg(page.pct(page.curScale)).arg(page.looks(page.curScale))
                // The virtual machine's window around the screen
                Rectangle {
                    visible: device.vm
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: (parent.height - height) / 2
                    width: device.sw + 2; height: device.sh + 24
                    radius: page.c.square ? 0 : 8
                    color: page.c.mono ? page.c.bg : page.dark ? "#2A2A2E" : page.classic ? (page.style === "unix" ? "#B4B8C5" : "#DDDDDD") : "#E5E7EB"
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0.06, 0.09, 0.16, 0.16)
                    Row {
                        x: 8; y: 4; spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2; color: page.c.text; path: "M3 5h18v12H3z M8 21h8 M12 17v4" }
                        Text { text: qsTr("Virtual machine"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                    }
                    MiniDesk { x: 1; y: 23; width: device.sw; height: device.sh; s: page.curScale; pw: page.pxW; ph: page.pxH; photo: true }
                }
                // A laptop's or a monitor's bezel
                Rectangle {
                    id: bezelRect
                    visible: !device.vm
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: device.laptop ? (parent.height - height - 9) / 2 : 2
                    width: device.sw + 12; height: device.sh + 12
                    radius: page.c.square ? 0 : 10
                    color: page.bezel
                    MiniDesk { x: 6; y: 6; width: device.sw; height: device.sh; s: page.curScale; pw: page.pxW; ph: page.pxH; photo: true; light: page.lightOf(page.output) }
                }
                Rectangle {   // the laptop's base
                    visible: device.laptop && !device.vm
                    anchors.horizontalCenter: parent.horizontalCenter; anchors.top: bezelRect.bottom
                    width: bezelRect.width + 28; height: 9
                    radius: page.c.square ? 0 : 5
                    color: page.deck
                }
                Column {   // a monitor's stand
                    visible: !device.laptop && !device.vm
                    anchors.horizontalCenter: parent.horizontalCenter; anchors.top: bezelRect.bottom
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 22; height: 12; color: page.deck }
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 90; height: 5; radius: page.c.square ? 0 : 2; color: page.deck }
                }
            }
            Column {
                width: parent.width - device.width - 24
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                Text {
                    text: (page.output ? (page.output.builtIn ? qsTr("BUILT-IN SCREEN") : page.output.virtual ? qsTr("VIRTUAL SCREEN") : page.output.title.toUpperCase()) : "")
                          + (page.output && page.output.inches && !page.output.virtual ? " · " + page.output.inches + "″" : "")
                    color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("Looks like %1").arg(page.looks(page.curScale))
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
                }
                Small {
                    width: parent.width
                    text: {
                        const px = page.pxW + " × " + page.pxH
                        if (page.output && page.output.virtual)
                            return qsTr("This screen belongs to a virtual machine. The window it's shown in can stretch the picture, so it may look soft even when Zirah draws it sharp.")
                        if (Math.abs(page.curScale - 1) < 0.01) return qsTr("%1 pixels, one per point: the most room and the smallest text.").arg(px)
                        if (Math.abs(page.curScale - Math.round(page.curScale)) < 0.01)
                            return qsTr("%1 pixels at %2: every point is %3 × %3 pixels, so text and icons are as sharp as this screen can show.").arg(px).arg(page.pct(page.curScale)).arg(Math.round(page.curScale))
                        return qsTr("%1 pixels at %2: Zirah's apps draw at %2 themselves, so text stays sharp.").arg(px).arg(page.pct(page.curScale))
                    }
                }
                Item { width: 1; height: 4 }
                Flow {
                    width: parent.width
                    spacing: 6
                    Pill { kind: "ok"; icon: "M5 12.5l4.5 4.5L19 7.5"; text: page.output && page.output.virtual ? qsTr("Keeps the size you pick") : qsTr("Sharp at this size") }
                    Pill { kind: "info"; icon: "M3 12h3l3-7 4 14 3-7h5"; text: page.output ? page.hz(page.output.current.refresh || 0) : "" }
                    Pill {
                        kind: Appearance.nightLight && page.nightStatus === "unsupported" ? "warn" : "none"
                        icon: "M20 14.5A8 8 0 0 1 9.5 4 8 8 0 1 0 20 14.5z"
                        text: !Appearance.nightLight ? qsTr("Night light off")
                              : page.nightStatus === "unsupported" ? qsTr("Night light can't change this screen")
                              : Displays.night.mode === "sun" && Displays.night.known ? qsTr("Night light at sunset") : qsTr("Night light from %1").arg(Displays.night.from || "19:30")
                    }
                }
            }
        }
    }

    // ---- Several screens: where they sit, dragged to place them -----------------------
    PageHero {
        visible: page.ready && page.several
        width: parent.width
        hue: page.hueColor
        padding: 18
        Item {
            width: parent.width
            height: 290
            Text { id: yours; text: qsTr("YOUR SCREENS"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
            Small {
                y: yours.height + 4; width: Math.min(parent.width - mirrorSeg.width - 24, 460)
                text: Displays.mirror ? qsTr("Every screen shows the main screen's picture.")
                                      : qsTr("Drag a screen to place it. Drag the white bar to choose where the top bar and dock go.")
            }
            Segmented {
                id: mirrorSeg
                anchors.right: parent.right
                options: [{ label: qsTr("Side by side"), value: false }, { label: qsTr("Same picture on both"), value: true }]
                current: Displays.mirror
                onPicked: (v) => Displays.setMirror(v)
            }
            Item {
                id: stage
                property bool upright: true      // (the left screen on the left, in every language)
                y: 54
                width: parent.width; height: parent.height - 54
                readonly property var box: {
                    let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9
                    for (const o of page.outputs) {
                        x0 = Math.min(x0, o.x); y0 = Math.min(y0, o.y); x1 = Math.max(x1, o.x + o.w); y1 = Math.max(y1, o.y + o.h)
                    }
                    return { x: x0, y: y0, w: Math.max(1, x1 - x0), h: Math.max(1, y1 - y0) }
                }
                readonly property real k: Math.min((width - 80) / box.w, (height - 60) / box.h)
                readonly property real ox: (width - box.w * k) / 2
                readonly property real oy: 6 + (height - 60 - box.h * k) / 2
                // The line their bottoms and tops share
                Rectangle {
                    x: stage.ox - 20; width: stage.box.w * stage.k + 40; height: 1
                    y: stage.oy + stage.box.h * stage.k
                    color: page.c.mono ? page.c.text : Paint.alpha(page.hueColor, 0.45)
                    visible: !Displays.mirror
                }
                Repeater {
                    model: page.outputs
                    delegate: Item {
                        id: scr
                        required property var modelData
                        readonly property bool on: page.output !== null && modelData.name === page.output.name
                        x: stage.ox + (modelData.x - stage.box.x) * stage.k
                        y: stage.oy + (modelData.y - stage.box.y) * stage.k
                        width: modelData.w * stage.k
                        height: modelData.h * stage.k
                        z: dragArea.drag.active ? 10 : 1
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title + (modelData.main ? qsTr(", main screen") : "")
                        Rectangle {   // the glow round the chosen one
                            visible: scr.on && !page.c.mono
                            anchors.fill: bez; anchors.margins: -6
                            radius: page.c.square ? 0 : 14
                            color: Paint.alpha(page.c.accent, 0.18)
                        }
                        Rectangle {
                            id: bez
                            anchors.fill: parent
                            radius: page.c.square ? 0 : 7
                            color: page.bezel
                            border.width: scr.on ? 2 : 0
                            border.color: page.c.mono ? page.c.text : page.c.accent
                            MiniDesk {
                                anchors.fill: parent; anchors.margins: 4
                                s: scr.modelData.scale; pw: scr.modelData.current.width || 1920; ph: scr.modelData.current.height || 1080
                                photo: true; bar: false; dock: false; light: page.lightOf(scr.modelData)
                            }
                            // The main screen's dock (its top bar is the white bar below, which can be dragged)
                            Rectangle {
                                visible: scr.modelData.main && !Displays.mirror
                                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 7
                                width: Math.min(parent.width * 0.4, 90); height: 10; radius: page.c.square ? 0 : 3
                                color: page.miniDock; border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            }
                            Rectangle {
                                anchors.centerIn: parent
                                width: Math.min(parent.height * 0.42, 38); height: width; radius: page.c.square ? 0 : width / 2
                                color: page.c.mono ? page.c.bg : Paint.alpha("#0F172A", 0.55)
                                border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : Paint.alpha("#FFFFFF", 0.75)
                                Text { anchors.centerIn: parent; text: String(scr.modelData.number); color: page.c.mono ? page.c.text : "#FFFFFF"
                                       font.family: page.t.font; font.pixelSize: Math.round(parent.width * 0.5); font.weight: Font.DemiBold }
                            }
                        }
                        // A laptop's base, or a stand
                        Rectangle {
                            visible: scr.modelData.builtIn === true
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom
                            width: parent.width * 1.08; height: 6; radius: page.c.square ? 0 : 3
                            color: page.deck
                        }
                        Rectangle {
                            visible: scr.modelData.builtIn !== true
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom
                            width: 16; height: 8; color: page.deck
                        }
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.top: parent.bottom; anchors.topMargin: 14
                            width: Math.max(parent.width, 120)
                            z: 5
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                   text: scr.modelData.title + (scr.modelData.inches && !scr.modelData.virtual ? " · " + scr.modelData.inches + "″" : "") + (scr.modelData.main ? qsTr(" · main") : "")
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: scr.on ? Font.DemiBold : Font.Normal }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                   text: page.pct(scr.modelData.scale) + " · " + qsTr("looks like %1").arg(scr.modelData.w + " × " + scr.modelData.h)
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea {
                            id: dragArea
                            anchors.fill: parent
                            cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                            drag.target: Displays.mirror ? null : scr
                            onPressed: page.selected = scr.modelData.name
                            onReleased: {
                                if (!drag.active && Math.abs(scr.x - (stage.ox + (scr.modelData.x - stage.box.x) * stage.k)) < 2) return
                                const x = Math.round((scr.x - stage.ox) / stage.k + stage.box.x)
                                const y = Math.round((scr.y - stage.oy) / stage.k + stage.box.y)
                                const why = Displays.place(scr.modelData.name, x, y)
                                if (why) { page.report(why); Displays.refresh() }
                            }
                        }
                    }
                }
                // The white bar: dragged onto another screen, the top bar and the dock go there
                Rectangle {
                    id: barHandle
                    readonly property var mainOut: { for (const o of page.outputs) if (o.main) return o; return null }
                    readonly property real homeX: mainOut ? stage.ox + (mainOut.x - stage.box.x) * stage.k + 4 : 0
                    readonly property real homeY: mainOut ? stage.oy + (mainOut.y - stage.box.y) * stage.k + 4 : 0
                    visible: mainOut !== null && !Displays.mirror
                    x: homeX; y: homeY
                    width: mainOut ? mainOut.w * stage.k - 8 : 0; height: 10
                    z: 20
                    color: page.c.mono ? page.c.bg : "#FFFFFF"
                    border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(0.06, 0.09, 0.16, 0.35)
                    opacity: barDrag.drag.active ? 0.85 : 1
                    // A grip: it can be picked up
                    Row {
                        anchors.centerIn: parent
                        spacing: 3
                        Repeater { model: 3; delegate: Rectangle { width: 4; height: 4; radius: page.c.square ? 0 : 2; color: page.c.mono ? page.c.text : Qt.rgba(0.06, 0.09, 0.16, 0.45) } }
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Top bar and dock: drag to another screen")
                    MouseArea {
                        id: barDrag
                        anchors.fill: parent; anchors.margins: -6
                        hoverEnabled: true
                        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        drag.target: barHandle
                        onReleased: {
                            const cx = barHandle.x + barHandle.width / 2, cy = barHandle.y + 5
                            barHandle.x = Qt.binding(() => barHandle.homeX)
                            barHandle.y = Qt.binding(() => barHandle.homeY)
                            for (const o of page.outputs) {
                                const x0 = stage.ox + (o.x - stage.box.x) * stage.k, y0 = stage.oy + (o.y - stage.box.y) * stage.k
                                if (cx >= x0 && cx <= x0 + o.w * stage.k && cy >= y0 - 20 && cy <= y0 + o.h * stage.k) {
                                    if (!o.main) Displays.setMain(o.name)
                                    break
                                }
                            }
                        }
                    }
                    HoverTip { target: barHandle; hovered: barDrag.containsMouse && !barDrag.drag.active; text: qsTr("Top bar and dock: drag to another screen") }
                }
            }
        }
    }

    // ---- Brightness: the lamp of the built-in screen; a monitor has its own buttons ------
    Card {
        id: lampCard
        readonly property bool builtIn: page.output !== null && page.output.builtIn === true
        readonly property bool lamp: builtIn && Displays.brightness >= 0
        readonly property string sun: "M12 8a4 4 0 1 0 0 8 4 4 0 1 0 0-8 M12 2v2 M12 20v2 M4.9 4.9l1.4 1.4 M17.7 17.7l1.4 1.4 M2 12h2 M20 12h2 M4.9 19.1l1.4-1.4 M17.7 6.3l1.4-1.4"
        visible: page.ready && page.output !== null && (lamp || page.output.virtual !== true)
        width: parent.width
        padding: 16
        spacing: 10
        Item {
            width: parent.width; height: lampTitle.height
            Text { id: lampTitle; text: qsTr("Brightness"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { anchors.right: parent.right; anchors.baseline: lampTitle.baseline; visible: lampCard.lamp
                   text: Displays.brightness + "%"; color: page.c.mono ? page.c.text : page.c.accent
                   font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
        }
        Row {
            visible: lampCard.lamp
            width: parent.width
            spacing: 12
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; color: page.c.muted; path: lampCard.sun }
            ValueSlider {
                width: parent.width - 14 - 20 - 24
                anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Brightness")
                from: 1; to: 100; step: 5
                value: Displays.brightness
                onMoved: (v) => Displays.setBrightness(Math.round(v))
            }
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 20; color: page.c.text; path: lampCard.sun }
        }
        Small {
            visible: !lampCard.lamp
            width: parent.width
            text: lampCard.builtIn ? qsTr("This computer doesn’t let Zirah change its screen’s brightness.")
                                   : qsTr("This screen’s brightness is set on the screen itself.")
        }
    }

    // ---- How big things look: pictures of the whole screen at each size ------------------
    Card {
        visible: page.ready && page.output !== null
        width: parent.width
        padding: 16
        spacing: 12
        Item {
            width: parent.width; height: Math.max(sizeTitle.height, allBtn.height)
            Row {
                id: sizeTitle
                spacing: 10
                anchors.verticalCenter: parent.verticalCenter
                Text { text: page.several && page.output ? qsTr("How big things look on screen %1").arg(page.output.number) : qsTr("How big things look")
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Small { anchors.baseline: parent.children[0].baseline; text: qsTr("Each picture is the whole screen at that size.") }
            }
            PushButton { id: allBtn; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                         text: page.allSizes ? qsTr("Fewer sizes") : qsTr("All sizes…"); onClicked: page.allSizes = !page.allSizes }
        }
        Row {
            width: parent.width
            spacing: 10
            Accessible.role: Accessible.PageTabList
            Accessible.name: qsTr("How big things look")
            Repeater {
                id: tiles
                model: page.output ? page.tileScales(page.output) : []
                delegate: ChoiceCard {
                    id: tile
                    required property real modelData
                    required property int index
                    readonly property bool isDefault: page.output && Math.abs(modelData - page.output.defaultScale) < 0.01
                    on: Math.abs(page.curScale - modelData) < 0.01
                    hovered: tileMouse.containsMouse
                    width: (parent.width - 10 * (Math.max(tiles.count, 4) - 1)) / Math.max(tiles.count, 4)
                    height: pic.height + 54
                    MiniDesk {
                        id: pic
                        x: 6; y: 6; width: parent.width - 12; height: Math.round(width * page.pxH / Math.max(1, page.pxW))
                        s: tile.modelData; pw: page.pxW; ph: page.pxH; boost: true
                    }
                    Column {
                        x: 9; y: pic.y + pic.height + 8
                        width: parent.width - 18 - 22
                        Text { text: page.looks(tile.modelData); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                               font.weight: tile.on ? Font.DemiBold : Font.Medium; font.features: { "tnum": 1 } }
                        Text { text: page.pct(tile.modelData) + (tile.isDefault ? qsTr(" · Default") : ""); color: tile.isDefault ? page.hue.ink : page.c.muted
                               font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: tile.isDefault ? Font.DemiBold : Font.Normal }
                    }
                    Tick { on: tile.on; anchors.right: parent.right; anchors.rightMargin: 9; y: pic.y + pic.height + 12 }
                    MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (!tile.on) page.setScale(tile.modelData) }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: qsTr("Looks like %1, %2").arg(page.looks(modelData)).arg(page.pct(modelData))
                    Accessible.checked: on
                }
            }
        }
        Row {
            width: parent.width
            spacing: 8
            readonly property real lineW: (width - leftLbl.width - midLbl.width - rightLbl.width - 4 * 8) / 2
            Text { id: leftLbl; text: "‹  " + qsTr("Larger text"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Rectangle { width: parent.lineW; height: 1; anchors.verticalCenter: parent.verticalCenter; color: page.c.divider }
            Text { id: midLbl; text: page.output ? qsTr("Default for this screen: %1").arg(page.pct(page.output.defaultScale)) : ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Rectangle { width: parent.lineW; height: 1; anchors.verticalCenter: parent.verticalCenter; color: page.c.divider }
            Text { id: rightLbl; text: qsTr("More space") + "  ›"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
        }
    }

    // ---- A virtual machine: the sizes it offers, and how big things look -----------------
    Card {
        visible: page.ready && page.output !== null && page.output.virtual === true
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            id: vmHead
            width: parent.width
            spacing: 10
            Text { id: vmTitle; text: qsTr("Sizes this virtual machine offers"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            // Wraps beside the title on a narrow window (it ran past the card)
            Small { anchors.baseline: vmTitle.baseline; width: Math.max(0, Math.min(implicitWidth, vmHead.width - vmTitle.width - vmHead.spacing)); text: qsTr("Drawn to scale. The one you pick stays, even if the machine's window offers another.") }
        }
        Row {
            id: vmSizes
            width: parent.width
            spacing: 10
            // Common shapes only, up to 2560 across
            readonly property var list: {
                if (!page.output) return []
                const want = ["1280x800", "1440x900", "1680x1050", "1920x1080", "1920x1200", "2560x1440", "2560x1600"]
                const out = []
                for (const sz of page.output.sizes) if (want.indexOf(sz.key) >= 0 || sz.current || sz.preferred) out.push(sz)
                out.sort((a, b) => a.width * a.height - b.width * b.height)
                return out.slice(Math.max(0, out.length - 6))
            }
            readonly property real k: Math.min(0.06, (width / Math.max(1, list.length) - 24) / 2560)
            Repeater {
                model: vmSizes.list
                delegate: ChoiceCard {
                    id: vs
                    required property var modelData
                    on: modelData.current
                    hovered: vsMouse.containsMouse
                    width: (vmSizes.width - (vmSizes.list.length - 1) * 10) / Math.max(1, vmSizes.list.length)
                    height: 2560 * 0.625 * vmSizes.k + 58
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 10 + (2560 * 0.625 * vmSizes.k - height)
                        width: vs.modelData.width * vmSizes.k; height: vs.modelData.height * vmSizes.k
                        radius: page.c.square ? 0 : 3
                        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                        gradient: Gradient { GradientStop { position: 0; color: page.tileWall[0] } GradientStop { position: 1; color: page.tileWall[1] } }
                        Rectangle { width: parent.width; height: 5; color: page.miniBar }
                    }
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height - 40
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: vs.modelData.width + " × " + vs.modelData.height
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: vs.on ? Font.DemiBold : Font.Medium }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: vs.on ? qsTr("In use") : vs.modelData.preferred ? qsTr("The window's size") : ""
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    MouseArea { id: vsMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: if (!vs.on) page.report(Displays.tryMode(page.output.name, vs.modelData.id)) }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.width + " × " + modelData.height
                    Accessible.checked: on
                }
            }
        }
    }

    // ---- All sizes, and what stays sharp ---------------------------------------------------
    Card {
        visible: page.ready && page.allSizes && page.output !== null
        width: parent.width
        padding: 16
        spacing: 10
        Item {
            width: parent.width; height: allTitle.height
            Row {
                id: allTitle
                spacing: 10
                Text { text: qsTr("All sizes"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Small { anchors.baseline: parent.children[0].baseline; text: qsTr("In quarter steps. The picture above follows as you choose.") }
            }
            Text { anchors.right: parent.right; text: page.pct(page.curScale) + " · " + qsTr("looks like %1").arg(page.looks(page.curScale))
                   color: page.c.mono ? page.c.text : page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
        Item {
            id: ladder
            width: parent.width; height: 66
            readonly property var steps: page.output ? page.stepsFor(page.output).slice().reverse() : []
            readonly property int sel: Math.max(0, steps.findIndex((s) => Math.abs(s - page.curScale) < 0.01))
            readonly property real span: width - 48
            readonly property real gap: span / Math.max(1, steps.length - 1)
            Rectangle { x: 24; y: 15; width: ladder.span; height: 6; radius: 3; color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
            Rectangle { x: 24; y: 15; width: ladder.gap * ladder.sel; height: 6; radius: 3; color: page.c.mono ? page.c.text : page.c.accent }
            Repeater {
                model: ladder.steps
                delegate: Item {
                    id: step
                    required property real modelData
                    required property int index
                    readonly property bool on: index === ladder.sel
                    readonly property bool isDefault: page.output && Math.abs(modelData - page.output.defaultScale) < 0.01
                    x: 24 + ladder.gap * index - width / 2; y: 0
                    width: Math.max(56, ladder.gap); height: 66
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: step.on ? 9 : 14
                        width: step.on ? 18 : 8; height: width; radius: page.c.square ? 0 : width / 2
                        color: step.on ? "#FFFFFF" : step.index < ladder.sel ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.3))
                        border.width: step.on ? (page.c.mono ? 2 : 4) : (page.c.mono ? 1 : 0)
                        border.color: page.c.mono ? page.c.text : page.c.accent
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 32; text: page.pct(step.modelData) + (step.isDefault ? "·D" : "")
                           color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: step.on || step.isDefault ? Font.DemiBold : Font.Normal
                           visible: !step.isDefault }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 32; visible: step.isDefault; text: page.pct(step.modelData) + " · " + qsTr("Default")
                           color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 49; text: page.looks(step.modelData); color: page.c.muted
                           font.family: page.t.font; font.pixelSize: Theme.fs(10); font.features: { "tnum": 1 } }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (!step.on) page.setScale(step.modelData) }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: qsTr("%1, looks like %2").arg(page.pct(modelData)).arg(page.looks(modelData))
                    Accessible.checked: on
                }
            }
        }
    }
    Row {
        visible: page.ready && page.allSizes && page.output !== null
        width: parent.width
        spacing: 12
        Repeater {
            model: {
                const s = page.curScale, whole = Math.abs(s - Math.round(s)) < 0.01
                return [
                    { title: qsTr("Zirah apps and Firefox"), pill: qsTr("Sharp"), kind: "ok", soft: false,
                      text: qsTr("They draw at exactly %1 themselves: text, icons and pictures use every pixel.").arg(page.pct(s)) },
                    whole ? { title: qsTr("Older apps"), pill: qsTr("Sharp"), kind: "ok", soft: false,
                              text: Math.abs(s - 1) < 0.01 ? qsTr("At 100% every app draws pixel for pixel.") : qsTr("At %1 they draw at %1 too, so everything is sharp.").arg(page.pct(s)) }
                          : { title: qsTr("Older apps"), pill: qsTr("A little soft"), kind: "warn", soft: true,
                              text: qsTr("Apps that know only whole sizes draw at %1 and are shrunk to fit. Zirah's own apps never are; some you add may be.").arg(page.pct(Math.ceil(s))) }
                ]
            }
            delegate: Card {
                id: sharpCard
                required property var modelData
                width: (parent.width - 12) / 2
                padding: 12
                Row {
                    width: parent.width
                    spacing: 14
                    // A magnifier on one letter
                    Rectangle {
                        width: 80; height: 80; radius: page.c.square ? 0 : 40
                        color: page.c.mono ? page.c.bg : page.dark ? "#18181B" : "#FFFFFF"
                        border.width: page.c.mono || page.classic ? 2 : 3
                        border.color: page.c.mono ? page.c.text : page.classic ? (page.style === "unix" ? "#2A2D38" : "#000000") : Paint.alpha(page.hueColor, 0.35)
                        clip: true
                        Repeater {
                            // Softness drawn as a few offset copies (no blur effect: the software renderer has none)
                            model: sharpCard.modelData.soft ? [[-1, 0, 0.35], [1, 0, 0.35], [0, -1, 0.35], [0, 1, 0.35], [0, 0, 0.55]] : [[0, 0, 1]]
                            delegate: Text {
                                required property var modelData
                                anchors.centerIn: parent; anchors.horizontalCenterOffset: modelData[0]; anchors.verticalCenterOffset: modelData[1] - 5
                                opacity: modelData[2]
                                text: "a"; color: page.c.mono ? page.c.text : page.dark ? "#F4F4F5" : "#0F172A"
                                font.family: "Inter"; font.pixelSize: 56; font.weight: Font.DemiBold
                            }
                        }
                    }
                    Column {
                        width: parent.width - 94
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Row {
                            spacing: 8
                            Text { anchors.verticalCenter: parent.verticalCenter; text: sharpCard.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Pill { anchors.verticalCenter: parent.verticalCenter; height: 20; kind: sharpCard.modelData.kind; text: sharpCard.modelData.pill }
                        }
                        Small { width: parent.width; text: sharpCard.modelData.text }
                    }
                }
            }
        }
    }
    Rectangle {
        visible: page.ready && page.allSizes
        width: parent.width; height: tipRow.height + 24
        radius: page.c.itemRadius
        color: page.c.mono ? page.c.bg : Paint.alpha("#0891B2", page.dark ? 0.12 : 0.06)
        border.width: 1; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.2)
        Row {
            id: tipRow
            x: 16; y: 12
            width: parent.width - 32
            spacing: 14
            Rectangle {
                width: 40; height: 40; radius: page.c.square ? 0 : 8
                color: page.c.mono ? page.c.bg : page.c.card; border.width: 1; border.color: page.c.cardBorder
                Row { anchors.centerIn: parent; spacing: 1
                      Text { anchors.baseline: big.baseline; text: "A"; color: page.c.text; font.family: page.t.font; font.pixelSize: 12; font.weight: Font.Bold }
                      Text { id: big; text: "A"; color: page.c.text; font.family: page.t.font; font.pixelSize: 19; font.weight: Font.Bold } }
            }
            Column {
                width: parent.width - 54 - fontsBtn.width - 14
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Only the text bigger?"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Small { width: parent.width; text: qsTr("Fonts › Text size makes the letters larger and leaves everything else as it is.") }
            }
            PushButton { id: fontsBtn; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Open Fonts"); onClicked: if (page.host) page.host.open("fonts") }
        }
    }

    // ---- The rest of the screen, in one strip; a click opens them -------------------------
    Card {
        visible: page.ready && page.output !== null
        width: parent.width
        Row {
            width: parent.width
            height: 62
            Repeater {
                model: {
                    const o = page.output
                    if (!o) return []
                    const rot = { "normal": qsTr("Normal"), "90": qsTr("Turned right"), "180": qsTr("Upside down"), "270": qsTr("Turned left") }
                    return [
                        { label: qsTr("Resolution"), value: o.current.width + " × " + o.current.height, sub: o.preferred && o.current.width === o.preferred.width && o.current.height === o.preferred.height ? qsTr("the screen's own") : qsTr("not its own"),
                          d: "M3 5h18v12H3z M8 21h8 M12 17v4", h: "#2563EB" },
                        { label: qsTr("Refresh rate"), value: page.hz(o.current.refresh || 0), sub: o.rates.length > 1 ? qsTr("%1 choices").arg(o.rates.length) : qsTr("the only one"),
                          d: "M3 12h3l3-7 4 14 3-7h5", h: "#7C3AED" },
                        { label: qsTr("Rotation"), value: rot[o.transform] || o.transform, sub: qsTr("for a screen on its side"),
                          d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5", h: "#0891B2" },
                        { label: qsTr("Login screen"), value: qsTr("Default sizes"), sub: qsTr("for every screen"),
                          d: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z", h: "#059669" }
                    ]
                }
                delegate: Item {
                    id: fact
                    required property var modelData
                    required property int index
                    width: parent.width / 4; height: 62
                    readonly property var hu: Paint.hue(modelData.h, page.t, page.c)
                    Rectangle {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        width: 32; height: 32; radius: page.c.square ? 0 : 8
                        color: page.c.mono ? page.c.bg : fact.hu.soft
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: fact.hu.ink; path: fact.modelData.d }
                    }
                    Column {
                        x: 56; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 62
                        Text { text: fact.modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: parent.width; elide: Text.ElideRight; text: fact.modelData.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                        Text { width: parent.width; elide: Text.ElideRight; text: fact.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    Rectangle { visible: fact.index < 3; anchors.right: parent.right; y: 12; width: 1; height: parent.height - 24; color: page.c.divider }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; enabled: fact.index < 3; onClicked: page.showMore = !page.showMore }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.label + ": " + modelData.value
                }
            }
        }
    }

    // ---- Resolution, refresh rate, rotation -------------------------------------------------
    Row {
        visible: page.ready && page.showMore && page.output !== null
        width: parent.width
        spacing: 12
        Card {
            width: (parent.width - 12) * 0.53
            padding: 16
            spacing: 9
            Text { text: qsTr("Resolution"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Small { width: parent.width; text: qsTr("How many pixels the screen draws. Its own is the sharpest; to make things bigger, use How big things look.") }
            Dropdown {
                width: parent.width
                menu: page.host ? page.host.menu : null
                options: page.output ? page.output.sizes.map((m) => ({ value: m.id, label: m.width + " × " + m.height + (m.preferred ? qsTr("  (the screen's own)") : "") })) : []
                current: { if (!page.output) return ""; for (const m of page.output.sizes) if (m.current) return m.id; return "" }
                onPicked: (v) => page.report(Displays.tryMode(page.output.name, v))
            }
        }
        Card {
            width: (parent.width - 12) * 0.47
            padding: 16
            spacing: 9
            Text { text: qsTr("Refresh rate"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Row {
                id: rates
                width: parent.width
                spacing: 8
                // The distinct rates at this size, highest first, up to three
                readonly property var list: {
                    if (!page.output) return []
                    const out = [], seen = {}
                    for (const r of page.output.rates) { const k = Math.round(r.refresh); if (!seen[k]) { seen[k] = true; out.push(r) } }
                    return out.slice(0, 3)
                }
                Repeater {
                    model: rates.list
                    delegate: ChoiceCard {
                        id: rate
                        required property var modelData
                        required property int index
                        on: page.output && Math.abs(modelData.refresh - page.output.current.refresh) < 0.01
                        hovered: rateMouse.containsMouse
                        width: (rates.width - (rates.list.length - 1) * 8) / Math.max(1, rates.list.length); height: 64
                        // Motion: more frames a second, closer steps
                        Item {
                            id: motion
                            x: 10; y: 10; width: parent.width - 20; height: 14
                            readonly property int n: Math.max(3, Math.min(9, Math.round(rate.modelData.refresh / 15)))
                            Repeater {
                                model: motion.n
                                delegate: Rectangle {
                                    required property int index
                                    width: 12; height: 12; radius: page.c.square ? 0 : 6
                                    x: index * (motion.width - 12) / Math.max(1, motion.n - 1)
                                    color: page.c.mono ? page.c.text : page.c.accent
                                    opacity: 0.12 + 0.88 * (index + 1) / motion.n
                                }
                            }
                        }
                        Row {
                            x: 10; y: 34; spacing: 6
                            Text { text: page.hz(rate.modelData.refresh); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { anchors.baseline: parent.children[0].baseline; text: rate.index === 0 && rates.list.length > 1 ? qsTr("Smoother") : rate.index === rates.list.length - 1 && rates.list.length > 1 ? qsTr("Uses less power") : ""
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        MouseArea { id: rateMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (!rate.on) page.report(Displays.tryMode(page.output.name, rate.modelData.id)) }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: page.hz(modelData.refresh)
                        Accessible.checked: on
                    }
                }
            }
            Text {
                visible: page.output !== null && (page.output.fasterPlugged || 0) > 0
                width: parent.width; wrapMode: Text.Wrap
                text: visible ? qsTr("Slower while on battery. Plugged in it’s %1 again; Power & Battery decides.").arg(page.hz(page.output.fasterPlugged)) : ""
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    Card {
        visible: page.ready && page.showMore && page.output !== null
        width: parent.width
        padding: 14
        Row {
            width: parent.width
            spacing: 16
            Column {
                width: 130
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Rotation"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Small { width: parent.width; text: qsTr("For a screen on its side.") }
            }
            Row {
                width: parent.width - 146
                spacing: 8
                Repeater {
                    model: [{ t: "normal", label: qsTr("Normal"), deg: 0 }, { t: "270", label: qsTr("Turned left"), deg: -90 },
                            { t: "180", label: qsTr("Upside down"), deg: 180 }, { t: "90", label: qsTr("Turned right"), deg: 90 }]
                    delegate: ChoiceCard {
                        id: rot
                        required property var modelData
                        on: page.output && page.output.transform === modelData.t
                        hovered: rotMouse.containsMouse
                        width: (parent.width - 24) / 4; height: 78
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 10 + (44 - height) / 2
                            width: 52; height: 32; radius: page.c.square ? 0 : 3
                            rotation: rot.modelData.deg
                            property bool upright: true      // (left is left, in every language)
                            border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                            gradient: Gradient { GradientStop { position: 0; color: page.tileWall[0] } GradientStop { position: 1; color: page.tileWall[1] } }
                            Rectangle { width: parent.width; height: 5; color: page.c.mono ? page.c.text : "#FFFFFF" }
                            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 3; width: 16; height: 4; radius: 2; color: page.miniDock }
                        }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height - 22; text: rot.modelData.label; color: page.c.text
                               font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: rot.on ? Font.DemiBold : Font.Normal }
                        MouseArea { id: rotMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (!rot.on) page.report(Displays.tryTransform(page.output.name, rot.modelData.t)) }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                    }
                }
            }
        }
    }

    // ---- Night light: the warm hours on a day's arc ---------------------------------------------
    property string nightStatus: ControlPanel.nightLightStatus()
    Timer { id: nightCheck; interval: 2500; onTriggered: { page.nightStatus = ControlPanel.nightLightStatus(); Displays.reloadNight() } }
    Connections { target: Appearance; function onChanged() { nightCheck.restart() } }
    property real nowFrac: 0
    Timer { interval: 30000; repeat: true; running: true; triggeredOnStart: true
            onTriggered: { const d = new Date(); page.nowFrac = (d.getHours() * 60 + d.getMinutes()) / 1440 } }
    readonly property var night: Displays.night
    readonly property bool bySun: night.mode === "sun" && night.known === true
    function hoursOf(s) { const p = String(s || "0:0").split(":"); return Number(p[0]) + Number(p[1]) / 60 }
    // The warm hours: from (sunset or the hour set) to (sunrise or the hour set)
    readonly property real warmFrom: bySun ? night.set : hoursOf(night.from || "19:30")
    readonly property real warmTo: bySun ? night.rise : hoursOf(night.to || "07:00")
    function clock(h) { const m = Math.round(h * 60) % 1440; return String(Math.floor(m / 60)).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0") }
    readonly property var nd: Paint.deep(page.classic ? (page.style === "unix" ? "#3B3F8C" : "#3A3A8C") : "#3730A3", t, c)
    readonly property var halfHours: { const l = []; for (let m = 0; m < 1440; m += 30) { const s = page.clock(m / 60); l.push({ value: s, label: s }) } return l }

    Rectangle {
        id: nightCard
        width: parent.width
        height: Math.max(nightArc.height, nightCol.implicitHeight) + 28
        radius: page.c.square ? 0 : 12
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: page.nd.a }
            GradientStop { position: 1; color: page.nd.b }
        }
        readonly property color ink: page.nd.text
        Item {
            id: nightArc
            x: 16; y: 14
            width: 330; height: 132
            opacity: Appearance.nightLight ? 1 : 0.6
            readonly property real x0: 10
            readonly property real span: 310
            function xh(h) { return x0 + span * h / 24 }
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("Warmer colours from %1 to %2").arg(page.clock(page.warmFrom)).arg(page.clock(page.warmTo))
            Rectangle { x: nightArc.x0; y: 104; width: nightArc.span; height: 1; color: Paint.alpha(nightCard.ink, 0.35) }
            // The warm hours, either side of midnight
            Rectangle { x: nightArc.x0; y: 28; width: Math.max(0, nightArc.xh(page.warmTo) - nightArc.x0); height: 76
                        color: page.c.mono ? Paint.alpha(nightCard.ink, 0.25) : Qt.rgba(0.98, 0.57, 0.24, 0.32); visible: page.warmTo < page.warmFrom }
            Rectangle { x: nightArc.xh(page.warmFrom); y: 28; width: Math.max(0, nightArc.x0 + nightArc.span - nightArc.xh(page.warmFrom)); height: 76
                        color: page.c.mono ? Paint.alpha(nightCard.ink, 0.25) : Qt.rgba(0.98, 0.57, 0.24, 0.32); visible: page.warmTo < page.warmFrom }
            Rectangle { x: nightArc.xh(page.warmFrom); y: 28; width: Math.max(0, nightArc.xh(page.warmTo) - nightArc.xh(page.warmFrom)); height: 76
                        color: page.c.mono ? Paint.alpha(nightCard.ink, 0.25) : Qt.rgba(0.98, 0.57, 0.24, 0.32); visible: page.warmTo > page.warmFrom }
            // The sun's arc across the day
            Shape {
                preferredRendererType: Shape.CurveRenderer
                anchors.fill: parent
                ShapePath {
                    strokeColor: page.c.mono ? nightCard.ink : "#FDE68A"; strokeWidth: 2; fillColor: "transparent"
                    startX: nightArc.xh(page.warmTo); startY: 104
                    PathQuad { x: nightArc.xh(page.warmFrom); y: 104; controlX: (nightArc.xh(page.warmTo) + nightArc.xh(page.warmFrom)) / 2; controlY: -36 }
                }
            }
            Rectangle {
                x: (nightArc.xh(page.warmTo) + nightArc.xh(page.warmFrom)) / 2 - 9; y: 25
                width: 18; height: 18; radius: page.c.square ? 0 : 9
                color: page.c.mono ? nightCard.ink : "#FCD34D"; border.width: 1.5; border.color: page.c.mono ? page.c.bg : Qt.rgba(1, 1, 1, 0.6)
            }
            PathIcon { x: nightArc.xh(page.warmTo > 3 ? page.warmTo / 2 : 1.5) - 9; y: 50; size: 18; lineWidth: 1.6; color: page.c.mono ? nightCard.ink : "#E0E7FF"
                       path: "M20 14.5A8 8 0 0 1 9.5 4 8 8 0 1 0 20 14.5z" }
            Rectangle { x: nightArc.xh(page.nowFrac * 24) - 1; y: 22; width: 2; height: 82; color: nightCard.ink }
            Text { x: Math.max(0, Math.min(nightArc.width - width, nightArc.xh(page.nowFrac * 24) - width / 2)); y: 6; text: qsTr("now")
                   color: nightCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
            Repeater {
                model: [[0, "00:00"], [page.warmTo, page.clock(page.warmTo)], [page.warmFrom, page.clock(page.warmFrom)], [24, "24:00"]]
                delegate: Text {
                    required property var modelData
                    y: 112
                    x: modelData[0] === 0 ? nightArc.x0 : modelData[0] === 24 ? nightArc.x0 + nightArc.span - width : nightArc.xh(modelData[0]) - width / 2
                    text: modelData[1]; color: Paint.alpha(nightCard.ink, 0.8); font.family: page.t.font; font.pixelSize: Theme.fs(10)
                }
            }
        }
        Column {
            id: nightCol
            x: nightArc.x + nightArc.width + 18; y: 14
            width: parent.width - x - 16
            spacing: 9
            Item {
                width: parent.width; height: Math.max(nightTitle.height, nightToggle.height)
                Row {
                    id: nightTitle
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Night light"); color: nightCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Rectangle {
                        visible: Appearance.nightLight && page.nightStatus === "unsupported"
                        anchors.verticalCenter: parent.verticalCenter
                        width: warnText.implicitWidth + 16; height: 20; radius: page.c.square ? 0 : 10
                        color: page.c.mono ? page.c.bg : Qt.rgba(0.99, 0.75, 0.14, 0.25)
                        Text { id: warnText; anchors.centerIn: parent; text: qsTr("This screen can't"); color: page.c.mono ? page.c.text : "#FDE68A"; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                    }
                }
                // On a plate, so the switch's track shows on the night sky
                Rectangle {
                    id: nightToggle
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: toggleInner.width + 8; height: toggleInner.height + 8
                    radius: page.c.square ? 0 : height / 2
                    color: page.c.mono ? page.c.bg : Qt.rgba(1, 1, 1, 0.9)
                    Toggle {
                        id: toggleInner
                        anchors.centerIn: parent
                        name: qsTr("Night light")
                        enabled: ControlPanel.nightLightAvailable
                        checked: Appearance.nightLight
                        onToggled: (on) => ControlPanel.setNightLight(on)
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                color: page.nd.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                text: !ControlPanel.nightLightAvailable ? qsTr("wlsunset isn't installed.")
                      : page.nightStatus === "unsupported" ? qsTr("On, but this screen doesn't let Zirah change its colours. Virtual machines often can't.")
                      : page.bySun ? qsTr("Warmer colours from sunset to sunrise in %1: %2 to %3 today.").arg(page.night.city).arg(page.clock(page.night.set)).arg(page.clock(page.night.rise))
                      : page.night.mode === "sun" ? qsTr("Zirah doesn't know where this computer is: choose your time zone in Language & Region. Until then, the hours below.")
                      : qsTr("Warmer colours between the hours you set.")
            }
            Column {
                width: parent.width
                spacing: 4
                Text { text: qsTr("Warmth"); color: page.nd.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                ValueSlider {
                    width: parent.width
                    name: qsTr("Warmth")
                    from: 0; to: 100; step: 10
                    value: Math.round((5500 - (page.night.temperature || 4000)) / 25)
                    onMoved: (v) => Displays.setNight(page.night.mode, page.night.from, page.night.to, Math.round(5500 - v * 25))
                }
                // (the two ends at the slider's ends, however long their words: Finnish's "Lisää")
                Item {
                    width: parent.width; height: warmLess.implicitHeight
                    Text { id: warmLess; text: qsTr("Less"); color: page.nd.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    Text { anchors.right: parent.right; text: qsTr("More"); color: page.nd.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
            // Sunset to sunrise, or set hours: a switch drawn for the night sky
            // (each half at most half the card's side: Finnish's "Auringonlaskusta auringonnousuun"
            // gets smaller letters, then "…", with its name whole in the tip)
            Rectangle {
                id: nightSwitch
                readonly property real most: parent.width
                width: nightModes.implicitWidth + 4; height: 28
                radius: page.c.square ? 0 : 7
                color: page.nd.chip
                border.width: 1; border.color: page.nd.chipBorder
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("When")
                Row {
                    id: nightModes
                    x: 2; y: 2
                    spacing: 2
                    Repeater {
                        model: [{ label: qsTr("Sunset to sunrise"), value: "sun" }, { label: qsTr("Set hours"), value: "hours" }]
                        delegate: Rectangle {
                            id: modeBtn
                            required property var modelData
                            readonly property bool on: (page.night.mode || "sun") === modelData.value
                            width: Math.min(modeLabel.implicitWidth + 22, Math.floor((nightSwitch.most - 6) / 2)); height: 24
                            radius: page.c.square ? 0 : 6
                            color: on ? (page.c.mono ? page.c.bg : "#FFFFFF") : "transparent"
                            Text { id: modeLabel; anchors.centerIn: parent; text: modeBtn.modelData.label
                                   width: Math.min(implicitWidth, modeBtn.width - 10); horizontalAlignment: Text.AlignHCenter
                                   fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(9)); elide: Text.ElideRight
                                   color: modeBtn.on ? (page.c.mono ? page.c.text : "#312E81") : page.nd.text
                                   font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: modeBtn.on ? Font.DemiBold : Font.Normal }
                            MouseArea { id: modeMouse; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; hoverEnabled: true
                                        onClicked: if (!modeBtn.on) Displays.setNight(modeBtn.modelData.value, page.night.from, page.night.to, page.night.temperature) }
                            HoverTip { target: modeBtn; hovered: modeMouse.containsMouse && modeLabel.truncated; text: modeBtn.modelData.label }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.label
                            Accessible.checked: on
                        }
                    }
                }
            }
            Row {
                visible: !page.bySun
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("From"); color: nightCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Dropdown { width: 96; menu: page.host ? page.host.menu : null; options: page.halfHours; current: page.night.from || "19:30"
                           onPicked: (v) => Displays.setNight(page.night.mode, v, page.night.to, page.night.temperature) }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("to"); color: nightCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Dropdown { width: 96; menu: page.host ? page.host.menu : null; options: page.halfHours; current: page.night.to || "07:00"
                           onPicked: (v) => Displays.setNight(page.night.mode, page.night.from, v, page.night.temperature) }
            }
        }
    }

    // ---- Casting ------------------------------------------------------------------------
    Card {
        width: parent.width
        Item {
            width: parent.width; height: castCol.implicitHeight + 28
            Rectangle {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 40; height: 40; radius: page.c.square ? 0 : 10
                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.06)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 1.8; color: page.c.text
                           path: "M3 18a3 3 0 0 1 3 3 M3 14a7 7 0 0 1 7 7 M3 10a11 11 0 0 1 11 11 M3 7V5a1 1 0 0 1 1-1h16a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1h-5" }
            }
            Column {
                id: castCol
                x: 70; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 70 - castRow.width - 32
                spacing: 2
                Text { text: qsTr("Cast to a screen"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Small { width: parent.width; text: qsTr("Show this screen on a TV with Google Cast, or on a screen with Miracast.") }
            }
            Row {
                id: castRow
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PushButton { text: qsTr("Casting…"); onClicked: if (page.host) page.host.open("casting") }
            }
        }
    }

    // ---- Keep it?: a new resolution, refresh rate or rotation asks once ------------------------
    // Shown over the whole window (where Control Panel's other questions go);
    // nothing answered in 15 seconds puts the screen back.
    Item {
        id: keepDialog
        parent: page.host && page.host.confirm ? page.host.confirm.parent : page
        anchors.fill: parent
        z: 60
        readonly property var p: Displays.pending
        visible: p && p.name !== undefined
        property int secondsLeft: 15
        onVisibleChanged: if (visible) { secondsLeft = 15; countdown.restart(); keepCard.forceActiveFocus() } else countdown.stop()
        Timer {
            id: countdown
            interval: 1000; repeat: true
            onTriggered: { keepDialog.secondsLeft -= 1; if (keepDialog.secondsLeft <= 0) { stop(); Displays.revert() } }
        }
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, page.dark ? 0.45 : 0.28) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal
        Glass {
            id: keepCard
            kind: "menu"
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(40, parent.height * 0.2)
            width: 440
            height: keepCol.implicitHeight + 44
            focus: true
            Keys.onEscapePressed: Displays.revert()
            Keys.onReturnPressed: Displays.keep()
            Accessible.role: Accessible.Dialog
            Accessible.name: keepTitle.text
            Column {
                id: keepCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 12
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 84; height: 84
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        anchors.fill: parent
                        ShapePath { strokeColor: page.c.mono ? Paint.alpha(page.c.text, 0.25) : Paint.alpha(page.c.text, 0.12); strokeWidth: 7; fillColor: "transparent"
                                    PathAngleArc { centerX: 42; centerY: 42; radiusX: 36; radiusY: 36; startAngle: 0; sweepAngle: 360 } }
                        ShapePath { strokeColor: page.c.mono ? page.c.text : page.c.accent; strokeWidth: 7; fillColor: "transparent"; capStyle: page.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                                    PathAngleArc { centerX: 42; centerY: 42; radiusX: 36; radiusY: 36; startAngle: -90; sweepAngle: 360 * keepDialog.secondsLeft / 15 } }
                    }
                    Text { anchors.centerIn: parent; text: keepDialog.secondsLeft; color: page.t.text; font.family: page.t.font; font.pixelSize: 28; font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                }
                Text {
                    id: keepTitle
                    width: parent.width; horizontalAlignment: Text.AlignHCenter
                    text: !keepDialog.p ? "" : keepDialog.p.what === "rotation" ? qsTr("Keep this rotation?") : keepDialog.p.what === "refresh" ? qsTr("Keep this refresh rate?") : qsTr("Keep this resolution?")
                    color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: !keepDialog.p || !keepDialog.p.toLabel ? ""
                          : keepDialog.secondsLeft === 1
                            ? qsTr("The screen is now %1 instead of %2. If the picture is dark or garbled, do nothing: it goes back by itself in 1 second.").arg(keepDialog.p.toLabel).arg(keepDialog.p.fromLabel)
                            : qsTr("The screen is now %1 instead of %2. If the picture is dark or garbled, do nothing: it goes back by itself in %3 seconds.").arg(keepDialog.p.toLabel).arg(keepDialog.p.fromLabel).arg(keepDialog.secondsLeft)
                    color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    FButton { text: qsTr("Go back now"); onClicked: Displays.revert() }
                    FButton { text: qsTr("Keep"); primary: true; onClicked: Displays.keep() }
                }
            }
        }
    }
}
