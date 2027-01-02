import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Control Panel › Casting (the canvas board "Casting"; in Sharing & Casting
// until 0.9.14): the switch for casting, what is cast now, the screens
// nearby (and one added by its address), what each cast starts with, and
// how screens are found. Off: the Cast tile leaves Quick settings, no app
// can cast (Zirah Audio's speakers go too) and the Cast service looks for
// nothing (src/cast/service.h, SetOn). The choices are cast.json's, the
// service's file, which the shell reads too (castsettings.h).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#DB2777"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var deepInk: Paint.deep(hueColor, t, c)
    readonly property bool on: CastSettings.on
    readonly property var live: CastSettings.sessions.filter(x => x.phase !== "ended" && x.phase !== "not-proven")
    readonly property var s: on && live.length > 0 ? live[0] : null
    readonly property bool picture: s !== null && (s.what === "screen" || s.what === "window")
    readonly property var screens: on ? CastSettings.screens : []
    property bool adding: false

    Component.onCompleted: CastSettings.watch(true)
    Component.onDestruction: CastSettings.watch(false)
    Connections {
        target: CastSettings
        function onAdded(id) { page.adding = false; address.text = "" }
    }

    function kindWords(x) {
        if (x.kind === "googlecast") return x.group ? qsTr("Speaker group · Google Cast") : qsTr("Google Cast")
        if (x.kind === "mice") return qsTr("Miracast over the network")
        return qsTr("Miracast · by Wi-Fi Direct")
    }
    // A cast's screen and a screen's name as the service said them, or plain
    // words where it left one out: never "undefined"
    readonly property string sName: !s ? "" : s.screenName || nameOf(screens.find(x => x.id === s.screen)) || qsTr("the TV")
    function nameOf(x) { return !x ? "" : x.name || x.address || qsTr("Screen") }
    readonly property string headline: !on ? qsTr("Casting is off")
        : !s ? qsTr("Nothing is cast now")
        : s.phase === "pin" ? qsTr("Type the number %1 shows").arg(sName)
        : s.phase === "connecting" || s.phase === "launching" || s.phase === "negotiating" || s.phase === "wants-picture" ? qsTr("Connecting to %1…").arg(sName)
        : s.what === "screen" ? qsTr("Your whole screen is on %1").arg(sName)
        : s.what === "window" ? qsTr("%1 is on %2").arg(s.title || qsTr("A window")).arg(sName)
        : s.what === "photo" ? qsTr("On %1").arg(sName)
        : qsTr("Playing on %1").arg(sName)
    readonly property string found: screens.length === 0 ? qsTr("Looking for screens nearby…")
        : screens.length === 1 ? qsTr("1 screen nearby") : qsTr("%1 screens nearby").arg(screens.length)

    component HeroChip: Rectangle {
        id: chip
        property string text
        width: chipWords.implicitWidth + 20; height: 24
        radius: page.c.square ? 0 : 12
        color: page.deepInk.chip
        border.width: 1; border.color: page.deepInk.chipBorder
        Text { id: chipWords; anchors.centerIn: parent; text: chip.text; color: page.deepInk.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
    }
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "none"        // ok | warn | rose | info | none
        readonly property color tone: kind === "ok" ? page.c.ok : kind === "warn" ? page.c.warn : kind === "rose" ? page.hueColor : kind === "info" ? page.c.accent : page.c.muted
        width: pillRow.implicitWidth + 18; height: 22
        radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : Paint.alpha(tone, kind === "none" ? 0.1 : 0.14)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: page.c.mono ? page.c.text : pill.tone }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
        }
    }
    component Caps: Text {
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5
    }
    // A row of the While casting card: its name, what it does, and a switch or words at the end
    component Line: Item {
        id: line
        property string label
        property string value
        property string hint
        property bool first: false
        default property alias end: endSlot.data
        width: parent ? parent.width : 0
        height: Math.max(words.implicitHeight, endSlot.childrenRect.height) + 20
        Rectangle { visible: !line.first; width: parent.width; height: 1; color: page.c.divider }
        Text { y: 11; width: 140; wrapMode: Text.Wrap; text: line.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        Column {
            id: words
            x: 156; y: 10
            width: parent.width - 156 - endSlot.width - 12
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: line.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: line.hint !== ""; width: parent.width; wrapMode: Text.Wrap; text: line.hint; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item { id: endSlot; anchors.right: parent.right; y: 10; width: childrenRect.width; height: childrenRect.height }
    }

    SplitNote { width: parent.width; host: page.host; here: "casting" }

    // ---- What is cast now, the switch, and the room it goes to -----------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        deep: true
        padding: 20
        Column {
            width: parent.width
            spacing: 12
            Item {
                width: parent.width
                height: Math.max(heads.implicitHeight, switchPill.height)
                Column {
                    id: heads
                    width: parent.width - switchPill.width - 16
                    spacing: 3
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.headline; color: page.deepInk.text
                           font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: !page.on ? qsTr("Zirah isn’t looking for screens, and no app can cast.")
                              : page.s && page.s.since ? qsTr("Since %1").arg(F.clock(page.s.since)) + " · " + page.found
                              : page.found
                        color: page.deepInk.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                // The switch
                Rectangle {
                    id: switchPill
                    anchors.right: parent.right
                    width: switchRow.implicitWidth + 24; height: 40
                    radius: page.c.square ? 0 : 20
                    color: page.deepInk.chip
                    border.width: 1; border.color: page.deepInk.chipBorder
                    Row {
                        id: switchRow
                        anchors.centerIn: parent
                        spacing: 10
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Casting"); color: page.deepInk.text
                               font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Casting"); checked: page.on; onToggled: (on) => CastSettings.setOn(on) }
                    }
                }
            }

            // The room: this computer on a table, the TV it casts to
            Item {
                id: room
                width: parent.width
                height: 176
                Accessible.role: Accessible.Graphic
                Accessible.name: !page.on ? qsTr("This computer and a TV, not linked: casting is off")
                                          : page.s ? qsTr("This computer’s picture on %1").arg(page.sName) : qsTr("This computer and a TV nearby")
                readonly property bool mono: page.c.mono
                readonly property color line: page.deepInk.text
                readonly property color frame: mono ? "transparent" : "#0F172A"
                readonly property color lit: mono ? "transparent" : page.on && page.s ? "#BFDBFE" : "#1E293B"
                readonly property real tvW: Math.min(300, width * 0.34)
                readonly property real tvH: tvW * 0.58
                readonly property real tvX: width * 0.56
                readonly property real deskX: width * 0.13
                readonly property real deskW: Math.min(240, width * 0.27)

                // The floor
                Rectangle { y: parent.height - 2; width: parent.width; height: 1; color: page.deepInk.chipBorder }
                // The lamp, and its light
                Rectangle {
                    visible: !room.mono && room.width > 520
                    x: room.width * 0.02 - 40; y: 2
                    width: 150; height: 150; radius: 75
                    opacity: page.on ? 0.22 : 0.08
                    gradient: Gradient { GradientStop { position: 0; color: "#FDE68A" } GradientStop { position: 1; color: "transparent" } }
                }
                Shape {
                    visible: room.width > 520
                    x: room.width * 0.02; y: 20
                    width: 70; height: room.height - 20
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath { strokeColor: room.mono ? room.line : "transparent"; strokeWidth: 1.5; fillColor: room.mono ? "transparent" : "#FDE68A"
                                PathSvg { path: "M22 4h26l10 30H12z" } }
                    ShapePath { strokeColor: room.mono ? room.line : Paint.alpha("#FFFFFF", 0.55); strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                PathSvg { path: "M35 34V" + (room.height - 26) + " M22 " + (room.height - 24) + "h26" } }
                }
                // The table, this computer on it
                Rectangle { x: room.deskX; y: room.height - 64; width: room.deskW; height: 7; radius: 3; color: room.mono ? "transparent"  : "#92400E"
                            border.width: room.mono ? 1.5 : 0; border.color: room.line }
                Rectangle { x: room.deskX + 14; y: room.height - 57; width: 5; height: 55; color: room.mono ? room.line : "#78350F" }
                Rectangle { x: room.deskX + room.deskW - 19; y: room.height - 57; width: 5; height: 55; color: room.mono ? room.line : "#78350F" }
                Item {
                    id: laptop
                    x: room.deskX + (room.deskW - width) / 2; y: room.height - 64 - height
                    width: Math.min(150, room.deskW * 0.72); height: width * 0.62
                    Rectangle {
                        width: parent.width; height: parent.height - 6
                        radius: page.c.square ? 0 : 5
                        color: room.frame
                        border.width: room.mono ? 1.5 : 0; border.color: room.line
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 6
                            radius: page.c.square ? 0 : 2
                            color: room.mono ? "transparent" : "#BFDBFE"
                            border.width: room.mono ? 1 : 0; border.color: room.line
                            Rectangle { x: parent.width * 0.1; y: parent.height * 0.18; width: parent.width * 0.5; height: parent.height * 0.5; color: room.mono ? "transparent" : "#FFFFFF"; border.width: room.mono ? 1 : 0; border.color: room.line }
                            Rectangle { x: parent.width * 0.45; y: parent.height * 0.35; width: parent.width * 0.42; height: parent.height * 0.42; color: room.mono ? "transparent" : "#FBCFE8"; border.width: room.mono ? 1 : 0; border.color: room.line }
                            Rectangle { visible: !room.mono; x: parent.width - 30; y: 4; width: 24; height: 4; radius: 2; color: page.hueColor }
                        }
                    }
                    Rectangle { x: -8; y: parent.height - 6; width: parent.width + 16; height: 6; radius: 3; color: room.mono ? "transparent" : "#334155"; border.width: room.mono ? 1.5 : 0; border.color: room.line }
                }
                // From the computer to the TV, with Zirah's cast sign on the way
                Shape {
                    visible: page.on
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: room.line; strokeWidth: 2; fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine; dashPattern: [2.5, 2.5]
                        PathSvg { path: "M" + (laptop.x + laptop.width + 6) + " " + (laptop.y + 14) + " Q " + ((laptop.x + laptop.width + room.tvX) / 2) + " " + (laptop.y - 36) + " " + (room.tvX - 10) + " " + (laptop.y - 4) }
                    }
                }
                Rectangle {
                    visible: page.on
                    x: (laptop.x + laptop.width + room.tvX) / 2 - 20; y: laptop.y - 38
                    width: 40; height: 40; radius: page.c.square ? 0 : 20
                    color: room.mono ? page.deepInk.text : "#FFFFFF"
                    PathIcon { anchors.centerIn: parent; size: 22; color: room.mono ? page.c.text : page.hueColor; path: "M11 6.5l8 5.5-8 5.5z M2 8h6 M1 12h7 M2 16h6" }
                }
                // Off: the link isn't there
                Rectangle {
                    visible: !page.on
                    x: (laptop.x + laptop.width + room.tvX) / 2 - 16; y: laptop.y + laptop.height / 2 - 16
                    width: 32; height: 32; radius: page.c.square ? 0 : 16
                    color: page.deepInk.chip
                    border.width: 1; border.color: page.deepInk.chipBorder
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.5; color: page.deepInk.text; path: "M6 6l12 12 M18 6L6 18" }
                }
                // The TV, on its stand
                Item {
                    x: room.tvX; y: room.height - 14 - height
                    width: room.tvW; height: room.tvH + 14
                    Rectangle {
                        width: parent.width; height: room.tvH
                        radius: page.c.square ? 0 : 5
                        color: room.frame
                        border.width: room.mono ? 1.5 : 0; border.color: room.line
                        Rectangle {
                            id: tvScreen
                            anchors.fill: parent; anchors.margins: 7
                            radius: page.c.square ? 0 : 2
                            color: room.lit
                            border.width: room.mono ? 1 : 0; border.color: room.line
                            // What this computer shows, on the TV
                            Item {
                                visible: page.s !== null
                                anchors.fill: parent
                                Rectangle { x: parent.width * 0.1; y: parent.height * 0.16; width: parent.width * 0.5; height: parent.height * 0.5; color: room.mono ? "transparent" : "#FFFFFF"; border.width: room.mono ? 1 : 0; border.color: room.line }
                                Rectangle { x: parent.width * 0.16; y: parent.height * 0.3; width: parent.width * 0.3; height: 3; color: room.mono ? room.line : "#94A3B8" }
                                Rectangle { x: parent.width * 0.16; y: parent.height * 0.42; width: parent.width * 0.22; height: 3; color: room.mono ? room.line : "#94A3B8" }
                                Rectangle { x: parent.width * 0.45; y: parent.height * 0.34; width: parent.width * 0.42; height: parent.height * 0.42; color: room.mono ? "transparent" : "#FBCFE8"; border.width: room.mono ? 1 : 0; border.color: room.line }
                                Rectangle { visible: !room.mono; x: parent.width - 52; y: 6; width: 44; height: 6; radius: 3; color: page.hueColor }
                                PathIcon { visible: CastSettings.pointer; x: parent.width * 0.62; y: parent.height * 0.5; size: 22; color: room.mono ? room.line : "#0F172A"; path: "M5 3l14 8-6 2-3 6z" }
                            }
                            // Nothing cast: the TV waits, dark, with the cast sign
                            PathIcon { visible: page.s === null && page.on; anchors.centerIn: parent; size: 30; color: room.mono ? room.line : page.hueColor
                                       path: "M11 6.5l8 5.5-8 5.5z M2 8h6 M1 12h7 M2 16h6" }
                        }
                    }
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: room.tvH; width: parent.width * 0.86; height: 8; radius: 3
                                color: room.mono ? "transparent" : "#3F1D2B"; border.width: room.mono ? 1.5 : 0; border.color: room.line }
                }
                // A plant by the TV
                Shape {
                    visible: room.width > 600
                    x: room.tvX + room.tvW + Math.min(40, room.width * 0.04); y: room.height - 84
                    width: 50; height: 84
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath { strokeColor: room.mono ? room.line : "#22C55E"; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                PathSvg { path: "M25 56C23 38 16 26 6 18 M25 56C26 36 30 22 38 8 M25 56C30 44 38 38 46 34" } }
                    ShapePath { strokeColor: room.mono ? room.line : "transparent"; strokeWidth: 1.5; fillColor: room.mono ? "transparent" : "#C2410C"
                                PathSvg { path: "M12 56h26l-4 26H16z" } }
                }
            }

            // What it is, and Stop
            Item {
                width: parent.width
                height: Math.max(chips.height, stopButton.height)
                visible: page.s !== null
                Flow {
                    id: chips
                    width: parent.width - stopButton.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    HeroChip { text: !page.s ? "" : page.s.what === "screen" ? qsTr("Whole screen") : page.s.what === "window" ? qsTr("One window")
                                 : page.s.what === "video" ? qsTr("A video") : page.s.what === "photo" ? qsTr("Photos") : qsTr("Music") }
                    HeroChip { visible: !!page.s && !!page.s.kind; text: page.s ? (page.s.kind === "googlecast" ? qsTr("Google Cast") : page.s.kind === "mice" ? qsTr("Miracast over the network") : qsTr("Miracast")) : "" }
                    HeroChip { visible: !!page.s && page.s.genuine === "yes"; text: qsTr("Genuine Google Cast") }
                }
                PushButton {
                    id: stopButton
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12.5; padding: 14
                    text: qsTr("Stop casting")
                    onClicked: CastSettings.stopAll()
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Off: the Cast tile leaves Quick settings, no app can cast, and Zirah stops looking for screens.")
                color: page.deepInk.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    Text {
        visible: !CastSettings.service
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Zirah’s Cast service isn’t installed, so nothing can be cast.")
        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }
    Text {
        visible: CastSettings.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: CastSettings.error
        color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- The screens nearby, and one by its address ----------------------------------
    Caps { visible: page.on; text: qsTr("SCREENS NEARBY") }
    Grid {
        id: grid
        visible: page.on
        width: parent.width
        columns: width > 700 ? 3 : width > 440 ? 2 : 1
        spacing: 12
        readonly property real cell: (width - (columns - 1) * spacing) / columns
        Repeater {
            model: page.screens
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property var x_: modelData
                readonly property string label: page.nameOf(x_)
                width: grid.cell; height: 196
                radius: page.c.itemRadius
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: x_.casting ? 2 : 1
                border.color: page.c.mono ? page.c.text : x_.casting ? page.hueColor : page.c.cardBorder
                Accessible.role: Accessible.StaticText
                Accessible.name: label + ", " + page.kindWords(x_)
                Rectangle {
                    id: pic
                    x: 10; y: 10
                    width: parent.width - 20; height: 90
                    radius: page.c.square ? 0 : 6
                    color: page.c.mono ? page.c.bg : page.hue.wash
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    readonly property color ink: page.c.mono ? page.c.text : page.t.dark ? Paint.mix(page.c.text, page.hueColor, 0.2) : "#1E1B2E"
                    // A TV
                    Item {
                        visible: tile.x_.video && tile.x_.kind === "googlecast"
                        anchors.centerIn: parent
                        width: 118; height: 76
                        Rectangle {
                            width: parent.width; height: 66
                            radius: page.c.square ? 0 : 4
                            color: page.c.mono ? page.c.bg : pic.ink
                            border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                            Rectangle {
                                anchors.fill: parent; anchors.margins: 5
                                color: page.c.mono ? page.c.bg : tile.x_.casting ? "#BFDBFE" : Paint.mix(pic.ink, "#FFFFFF", 0.12)
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                PathIcon { visible: !tile.x_.casting; anchors.centerIn: parent; size: 24; color: page.c.mono ? page.c.text : page.hueColor; path: "M11 6.5l8 5.5-8 5.5z M2 8h6 M1 12h7 M2 16h6" }
                                Rectangle { visible: tile.x_.casting; x: 10; y: 8; width: 48; height: 30; color: page.c.mono ? "transparent" : "#FFFFFF"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                Rectangle { visible: tile.x_.casting; x: 44; y: 20; width: 44; height: 24; color: page.c.mono ? page.c.bg : "#FBCFE8"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                            }
                        }
                        Rectangle { x: 20; y: 66; width: 3; height: 10; rotation: 20; color: pic.ink }
                        Rectangle { x: parent.width - 23; y: 66; width: 3; height: 10; rotation: -20; color: pic.ink }
                    }
                    // Speakers: one, or a group
                    Row {
                        visible: !tile.x_.video
                        anchors.centerIn: parent
                        spacing: 10
                        Repeater {
                            model: tile.x_.group ? 2 : 1
                            delegate: Rectangle {
                                width: 30; height: 56
                                radius: page.c.square ? 0 : 6
                                color: page.c.mono ? page.c.bg : pic.ink
                                border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 8; width: 10; height: 10; radius: 5; color: "transparent"; border.width: 2; border.color: page.c.mono ? page.c.text : "#FFFFFF" }
                                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 26; width: 20; height: 20; radius: 10; color: "transparent"; border.width: 2; border.color: page.c.mono ? page.c.text : "#FFFFFF" }
                            }
                        }
                        Shape {
                            width: 14; height: 56
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath { strokeColor: page.c.mono ? page.c.text : page.hueColor; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                        PathSvg { path: "M2 20c4 4 4 12 0 16 M7 14c7 7 7 21 0 28" } }
                        }
                    }
                    // A display (Miracast)
                    Item {
                        visible: tile.x_.video && tile.x_.kind !== "googlecast"
                        anchors.centerIn: parent
                        width: 104; height: 76
                        Rectangle {
                            width: parent.width; height: 60
                            radius: page.c.square ? 0 : 3
                            color: page.c.mono ? page.c.bg : pic.ink
                            border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                            Rectangle { x: 14; y: 14; width: 40; height: 24; color: page.c.mono ? page.c.bg : "#E2E8F0"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                        }
                        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 60; width: 4; height: 12; color: pic.ink }
                        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 72; width: 40; height: 3; radius: 1.5; color: pic.ink }
                    }
                }
                Column {
                    x: 14; y: pic.y + pic.height + 10
                    width: parent.width - 28
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: tile.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight
                           text: (tile.x_.model && tile.x_.model !== page.kindWords(tile.x_) ? tile.x_.model + " · " : "") + page.kindWords(tile.x_)
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Flow {
                    x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    width: parent.width - 28
                    spacing: 6
                    Pill { visible: tile.x_.genuine === "yes"; text: qsTr("Genuine"); kind: "ok" }
                    Pill { visible: tile.x_.genuine === "no"; text: qsTr("Not proven"); kind: "warn" }
                    Pill { visible: tile.x_.genuine === "unknown"; text: qsTr("Checking…") }
                    Pill { visible: tile.x_.casting; text: qsTr("Casting now"); kind: "rose" }
                    Pill { visible: tile.x_.video === false || tile.x_.group === true; text: qsTr("Sound only") }
                    Pill { visible: tile.x_.kind === "miracast"; text: qsTr("Direct link"); kind: "info" }
                    Pill { visible: tile.x_.kind === "mice"; text: qsTr("Network"); kind: "info" }
                    Text {
                        visible: tile.x_.manual === true
                        height: 22; verticalAlignment: Text.AlignVCenter
                        text: qsTr("Forget"); color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                        font.underline: forgetMouse.containsMouse || page.c.mono
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Forget %1").arg(tile.label)
                        MouseArea { id: forgetMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: CastSettings.forgetScreen(tile.x_.id) }
                    }
                }
            }
        }
        // One by its address, for networks that hide their TVs
        Rectangle {
            id: addTile
            width: grid.cell; height: 196
            radius: page.c.itemRadius
            color: page.c.mono ? page.c.bg : page.c.card
            border.width: 1
            border.color: page.c.mono ? page.c.text : addMouse.containsMouse && !page.adding ? page.hue.mid : page.c.cardBorder
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Add a screen by its address…")
            MouseArea { id: addMouse; anchors.fill: parent; enabled: !page.adding; hoverEnabled: true; cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: { page.adding = true; address.input.forceActiveFocus() } }
            Rectangle {
                id: addPic
                x: 10; y: 10
                width: parent.width - 20; height: 90
                radius: page.c.square ? 0 : 6
                color: page.c.mono ? page.c.bg : page.hue.wash
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                visible: !page.adding
                Rectangle {
                    anchors.centerIn: parent
                    width: 96; height: 58
                    radius: page.c.square ? 0 : 4
                    color: page.c.mono ? page.c.bg : page.t.dark ? Paint.mix(page.c.text, page.hueColor, 0.2) : "#1E1B2E"
                    border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                    PathIcon { anchors.centerIn: parent; size: 26; lineWidth: 2.5; color: page.c.mono ? page.c.text : "#FFFFFF"; path: "M12 5v14 M5 12h14" }
                }
            }
            Column {
                x: 14; y: page.adding ? 14 : addPic.y + addPic.height + 10
                width: parent.width - 28
                spacing: page.adding ? 8 : 2
                Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Add a screen by its address…"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                       text: qsTr("For networks that hide their TVs. Kept for next time.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Field {
                    id: address
                    visible: page.adding
                    width: parent.width
                    mono: true
                    name: qsTr("Address")
                    placeholder: "192.168.1.40"
                    onAccepted: CastSettings.addScreen(text)
                }
                Row {
                    visible: page.adding
                    spacing: 8
                    PushButton { primary: true; fontSize: 12; padding: 12; text: qsTr("Add"); enabled: address.text.trim() !== ""; onClicked: CastSettings.addScreen(address.text) }
                    PushButton { fontSize: 12; padding: 12; text: qsTr("Cancel"); onClicked: { page.adding = false; address.text = "" } }
                }
            }
        }
    }
    Text {
        visible: page.on && page.screens.length === 0
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("None found yet. Screens on this network show up here while this page is open.")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- What each cast starts with ----------------------------------------------------
    Caps { text: qsTr("WHILE CASTING") }
    Card {
        width: parent.width
        padding: 16
        // Where the sound plays: drawn
        Item {
            width: parent.width
            height: soundRow.height + 20
            Text { y: 10; width: 140; wrapMode: Text.Wrap; text: qsTr("Sound plays"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            Flow {
                id: soundRow
                x: 156; y: 10
                width: parent.width - 156
                spacing: 10
                Repeater {
                    model: [{ id: "tv", name: qsTr("On the TV") }, { id: "both", name: qsTr("Both") }, { id: "here", name: qsTr("Here") }]
                    delegate: Rectangle {
                        id: choice
                        required property var modelData
                        readonly property bool picked: CastSettings.sound === modelData.id
                        width: 132; height: 92
                        radius: page.c.itemRadius
                        color: page.c.mono ? (picked ? page.c.text : page.c.bg) : picked ? page.hue.wash : page.c.card
                        border.width: picked ? 2 : 1
                        border.color: page.c.mono ? page.c.text : picked ? page.hueColor : choiceMouse.containsMouse ? page.hue.mid : page.c.cardBorder
                        readonly property color ink: page.c.mono ? (picked ? page.c.bg : page.c.text) : page.t.dark ? page.c.text : "#1E1B2E"
                        readonly property color wave: page.c.mono ? ink : page.hueColor
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: qsTr("Sound plays") + ": " + modelData.name
                        Accessible.checked: picked
                        activeFocusOnTab: true
                        Keys.onSpacePressed: CastSettings.setSound(modelData.id)
                        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: CastSettings.setSound(choice.modelData.id) }
                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 12; width: 96; height: 44
                            // The TV
                            Rectangle { visible: choice.modelData.id !== "here"; x: choice.modelData.id === "both" ? 52 : 26; y: 2; width: 40; height: 28; radius: page.c.square ? 0 : 3; color: choice.ink }
                            Rectangle { visible: choice.modelData.id !== "here"; x: (choice.modelData.id === "both" ? 52 : 26) + 6; y: 30; width: 2; height: 6; rotation: 20; color: choice.ink }
                            Rectangle { visible: choice.modelData.id !== "here"; x: (choice.modelData.id === "both" ? 52 : 26) + 32; y: 30; width: 2; height: 6; rotation: -20; color: choice.ink }
                            // This laptop
                            Rectangle { visible: choice.modelData.id !== "tv"; x: choice.modelData.id === "both" ? 0 : 28; y: 12; width: 32; height: 20; radius: page.c.square ? 0 : 2; color: choice.ink }
                            Rectangle { visible: choice.modelData.id !== "tv"; x: (choice.modelData.id === "both" ? 0 : 28) - 4; y: 32; width: 40; height: 3; radius: 1.5; color: choice.ink }
                            // …and where the sound comes out
                            Shape {
                                x: choice.modelData.id === "tv" ? 68 : choice.modelData.id === "here" ? 62 : 34
                                y: choice.modelData.id === "tv" ? 4 : 12
                                width: 14; height: 24
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath { strokeColor: choice.wave; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                            PathSvg { path: "M2 7c3 3 3 7 0 10 M7 3c6 5 6 13 0 18" } }
                            }
                            Shape {
                                visible: choice.modelData.id === "both"
                                x: 94; y: 4
                                width: 14; height: 24
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath { strokeColor: choice.wave; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                            PathSvg { path: "M2 7c3 3 3 7 0 10" } }
                            }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 64
                            width: parent.width - 12; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                            text: choice.modelData.name
                            color: page.c.mono && choice.picked ? page.c.bg : page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: choice.picked ? Font.DemiBold : Font.Normal
                        }
                    }
                }
                // beside the three where there's room, else under them
                Text {
                    readonly property real side: soundRow.width - 3 * 142
                    width: side >= 150 ? side : soundRow.width
                    height: side >= 150 ? 92 : implicitHeight
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    text: qsTr("What each cast starts with. The Cast panel can change it for one cast.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        Line {
            label: qsTr("Pointer")
            value: qsTr("Show the pointer on the TV")
            Toggle { name: qsTr("Show the pointer on the TV"); checked: CastSettings.pointer; onToggled: (on) => CastSettings.setPointer(on) }
        }
        Line {
            label: qsTr("Notifications")
            value: qsTr("Hide notifications on the TV")
            hint: qsTr("Do Not Disturb while the screen is cast or shared, as in Notifications.")
            Toggle { name: qsTr("Hide notifications on the TV"); enabled: NotifySettings.available; checked: NotifySettings.settings.whileSharing !== false
                     onToggled: (on) => NotifySettings.set("whileSharing", on) }
        }
        Line {
            label: qsTr("Always hidden")
            value: qsTr("Passwords, admin questions, lock screen: always hidden")
            hint: qsTr("They never reach the TV. This can’t be turned off.")
            Toggle { opacity: 0.6; name: qsTr("Always hidden"); checked: true; enabled: false }
        }
        Line {
            label: qsTr("Not proven")
            value: qsTr("Ask each time")
            hint: qsTr("A real Google TV or Chromecast can always prove it’s genuine. One that can’t gets a question first.")
        }
    }

    // ---- How screens are found ----------------------------------------------------------
    Caps { text: qsTr("FINDING SCREENS") }
    Card {
        width: parent.width
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            Item {
                id: listen
                width: 200; height: 76
                anchors.verticalCenter: parent.verticalCenter
                readonly property color ink: page.c.mono ? page.c.text : page.t.dark ? page.c.text : "#1E1B2E"
                // This computer listens…
                Rectangle { x: 0; y: 18; width: 70; height: 44; radius: page.c.square ? 0 : 4; color: page.c.mono ? page.c.bg : listen.ink; border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                            Rectangle { anchors.fill: parent; anchors.margins: 5; color: page.c.mono ? page.c.bg : "#BFDBFE"; border.width: page.c.mono ? 1 : 0; border.color: page.c.text } }
                Rectangle { x: -6; y: 62; width: 82; height: 4; radius: 2; color: listen.ink }
                // …for what the TV says, and says nothing itself
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath { strokeColor: page.c.mono ? page.c.text : page.c.muted; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                                PathSvg { path: "M132 40H82" } }
                    ShapePath { strokeColor: page.c.mono ? page.c.text : page.c.muted; strokeWidth: 1.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                PathSvg { path: "M88 35l-6 5 6 5" } }
                }
                // between the two, over the arrow (two lines where the words are long)
                Text { x: 74; width: 62; y: 33 - height; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 0.9
                       text: qsTr("listens only"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                Rectangle { x: 140; y: 20; width: 58; height: 38; radius: page.c.square ? 0 : 3; color: page.c.mono ? page.c.bg : listen.ink; border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text
                            PathIcon { anchors.centerIn: parent; size: 18; color: page.c.mono ? page.c.text : page.hueColor; path: "M8 6l11 6-11 6z" } }
                Rectangle { x: 148; y: 58; width: 2; height: 7; rotation: 20; color: listen.ink }
                Rectangle { x: 188; y: 58; width: 2; height: 7; rotation: -20; color: listen.ink }
            }
            Column {
                width: parent.width - listen.width - 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Looks for screens only while you do"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("While the Cast panel, this page or Zirah Audio’s speakers are open, or something is cast. This computer never announces itself, and the firewall lets the one screen in, on one port, only while it plays.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.2 }
            }
        }
    }

    // ---- The way to cast ------------------------------------------------------------------
    Card {
        visible: page.on
        width: parent.width
        padding: 14
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 38; height: 38; radius: page.c.square ? 0 : 10
                anchors.verticalCenter: parent.verticalCenter
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 20; color: page.hue.ink; path: "M3 5h18v12H3z M8 21h8 M12 17v4 M10 8.5l5 2.5-5 2.5z" }
            }
            Column {
                width: parent.width - 52 - castButton.width - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Cast from Quick settings"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Your screen or one window. Music goes to speakers from Zirah Audio.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            PushButton { id: castButton; anchors.verticalCenter: parent.verticalCenter; fontSize: 12.5; text: qsTr("Open Cast…"); onClicked: CastSettings.openCast() }
        }
    }
}
