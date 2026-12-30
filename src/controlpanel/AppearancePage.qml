import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Items.js" as Items
import "Paint.js" as Paint

// Control Panel › Appearance: your desktop drawn in the look you chose (its
// wallpaper, top bar, a window and the dock), with the light and dark
// versions and the accent beside it; then every theme as a picture; the top
// bar; effects, the dock and motion, each shown; how see-through windows are. The shell keeps these;
// every Zirah app follows within a second.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#EC4899"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property string dock: Appearance.dockPosition || "bottom"
    readonly property var apps: ControlPanel.dockApps()
    // The wallpaper of the theme in use (Wallpaper's rules: yours, Zirah's, or the pattern)
    readonly property string liveWall: {
        const v = WallpaperIndex.resolve(Appearance.theme, (Appearance.wallpapers || {})[Appearance.theme] || "")
        if (v === "") return ""
        return v.startsWith("/") ? "file://" + v : "file:///usr/share/zirah/wallpapers/" + v + ".webp"
    }
    readonly property var themeInfo: Theme.themeList.find((x) => x.name === Appearance.theme) || ({ name: Appearance.theme, desc: "" })
    // The accents' names (Theme.accents), for their tips and the screen reader
    readonly property var accentNames: ({ "#2563EB": qsTr("Blue"), "#7C3AED": qsTr("Purple"), "#DB2777": qsTr("Pink"), "#DC2626": qsTr("Red"),
                                          "#EA580C": qsTr("Orange"), "#16A34A": qsTr("Green"), "#0D9488": qsTr("Teal"), "#475569": qsTr("Grey", "colour") })
    // "appearance/topbar" (the top bar's » menu) opens the page at the Top bar card,
    // "appearance/windows" at See-through windows
    onHostChanged: if (host && (host.subPage === "topbar" || host.subPage === "windows")) scrollLater.start()
    Timer { id: scrollLater; interval: 150; onTriggered: page.host.scrollToItem(page.host.subPage === "windows" ? windowGlassCard : topBarCard) }   // once the page is laid out

    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    // The round tick on a chosen picture
    component Tick: Rectangle {
        property bool on
        width: 18; height: 18; radius: page.c.square ? 0 : 9
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.pixelSize: 11; font.bold: true }
    }
    // A picture to choose, with a ring when chosen
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        signal picked()
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                  : choiceMouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
        activeFocusOnTab: true
        Keys.onReturnPressed: picked()
        Keys.onSpacePressed: picked()
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
    }

    // A desktop drawn in a theme's colours: its wallpaper (or, for the look
    // in use, the real one), the top bar, a window and the dock
    component ThemeShot: Item {
        id: shot
        property var th
        property bool live: false          // the look in use: the real wallpaper, the dock where it is, your apps
        readonly property string dockAt: live ? page.dock : "bottom"
        readonly property bool mono: th.style === "mono"
        readonly property color winFill: Qt.color(th.cBg).a > 0.99 ? th.cBg : th.cSolid
        clip: true

        Rectangle { anchors.fill: parent; color: shot.th.wall }
        Rectangle {
            visible: shot.th.wallKind === "gradient"
            anchors.fill: parent
            gradient: Gradient { GradientStop { position: 0; color: shot.th.wall } GradientStop { position: 1; color: shot.th.wall2 } }
        }
        Canvas {
            visible: !shot.live && (shot.th.wallKind === "stripes" || shot.th.wallKind === "checker")
            anchors.fill: parent
            readonly property string key: shot.th.wallKind + shot.th.wall + shot.th.wall2 + width + "x" + height
            onKeyChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = String(shot.th.wall); ctx.fillRect(0, 0, width, height)
                ctx.fillStyle = String(shot.th.wall2)
                if (shot.th.wallKind === "checker") {
                    const s = 3
                    for (let y = 0; y < height; y += s)
                        for (let x = ((y / s) % 2) * s; x < width; x += 2 * s) ctx.fillRect(x, y, s, s)
                } else {
                    ctx.save(); ctx.translate(width / 2, height / 2); ctx.rotate(-Math.PI / 4)
                    const span = Math.max(width, height) * 1.5
                    for (let x = -span; x < span; x += 6) ctx.fillRect(x, -span, 3, 2 * span)
                    ctx.restore()
                }
            }
        }
        Item {
            anchors.fill: parent
            visible: !shot.live && shot.th.blobs.length >= 3
            Rectangle { x: -parent.width * 0.08; y: parent.height * 0.46; width: parent.width * 0.5; height: width; radius: width / 2; color: shot.th.blobs[0] || "transparent"; opacity: shot.th.blobOp }
            Rectangle { x: parent.width * 0.66; y: -parent.height * 0.34; width: parent.width * 0.46; height: width; radius: width / 2; color: shot.th.blobs[1] || "transparent"; opacity: shot.th.blobOp }
            Rectangle { x: parent.width * 0.72; y: parent.height * 0.58; width: parent.width * 0.34; height: width; radius: width / 2; color: "transparent"
                        border.width: width * 0.13; border.color: shot.th.blobs[2] || "transparent"; opacity: shot.th.blobOp }
        }
        Wallpaper { anchors.fill: parent; visible: shot.live }
        // The picture the theme in use shows, over its pattern
        Image {
            anchors.fill: parent
            visible: shot.live && status === Image.Ready
            source: shot.live ? page.liveWall : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: 720; sourceSize.height: 450
        }

        // The top bar
        Rectangle {
            id: bar
            width: parent.width; height: Math.max(7, Math.round(parent.height * 0.075))
            color: shot.th.barSolid
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: shot.th.barBorder }
            Rectangle { x: 4; anchors.verticalCenter: parent.verticalCenter; width: bar.height * 0.5; height: width; radius: width / 2; color: shot.th.barText; opacity: 0.7 }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                spacing: Math.max(2, bar.height * 0.3)
                Repeater { model: 3; delegate: Rectangle { width: bar.height * 0.42; height: width; radius: width / 2; color: shot.th.barText; opacity: 0.55 } }
                Rectangle { width: bar.height * 1.6; height: bar.height * 0.36; radius: height / 2; color: shot.th.barText; opacity: 0.55; anchors.verticalCenter: parent.verticalCenter }
            }
        }
        // A window: hard-edged shadow in the classic themes, soft elsewhere
        Rectangle {
            visible: shot.th.hardShadow === true
            x: win.x + 3; y: win.y + 3; width: win.width; height: win.height
            color: shot.mono ? "#000000" : Paint.alpha("#000000", 0.4)
        }
        Rectangle {
            visible: shot.th.hardShadow !== true
            x: win.x - 1; y: win.y + 2; width: win.width + 2; height: win.height + 2
            radius: win.radius + 1
            color: Paint.alpha("#000000", shot.th.dark ? 0.35 : 0.14)
        }
        Rectangle {
            id: win
            x: shot.dockAt === (Say.rightToLeft ? "right" : "left") ? Math.round(parent.width * 0.16) : Math.round(parent.width * 0.09)
            y: Math.round(parent.height * 0.18)
            width: Math.round(parent.width * 0.6); height: Math.round(parent.height * 0.56)
            radius: shot.th.winRadius ? Math.max(2, Math.round(shot.th.winRadius * 0.6)) : 0
            color: shot.winFill
            border.width: 1; border.color: shot.th.winOutline
            clip: true
            Rectangle {
                id: tb
                width: parent.width; height: Math.max(6, Math.round(parent.height * 0.15))
                color: shot.th.toolGrad.length ? shot.th.toolGrad[0] : shot.th.toolBg
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: shot.th.toolBorder }
                Row {
                    x: 4; anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Repeater { model: 3; delegate: Rectangle { width: Math.max(3, tb.height * 0.42); height: width; radius: shot.th.wbShape === "square" ? 0 : width / 2
                                                               color: shot.th.wbFill[0] || "#CBD5E1"; border.width: shot.th.wbBorder ? 1 : 0; border.color: shot.th.wbBorder || "transparent" } }
                }
            }
            Rectangle {
                id: side
                y: tb.height; width: Math.round(parent.width * 0.3); height: parent.height - tb.height
                color: shot.th.sideSolid
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: shot.th.sideBorder }
                Column {
                    x: 4; y: 5; width: parent.width - 8
                    spacing: Math.max(2, Math.round(side.height * 0.07))
                    Repeater {
                        model: 4
                        delegate: Rectangle {
                            required property int index
                            width: parent.width; height: Math.max(4, Math.round(side.height * 0.12))
                            radius: shot.th.winRadius ? 2 : 0
                            color: index === 1 ? (shot.th.selGrad.length ? shot.th.selGrad[1] : shot.th.selBg) : "transparent"
                            Rectangle { x: 3; anchors.verticalCenter: parent.verticalCenter; width: parent.width * (0.5 + 0.1 * (index % 3)); height: 2; radius: 1
                                        color: index === 1 ? shot.th.selText : shot.th.sideText; opacity: index === 1 ? 0.9 : 0.4 }
                        }
                    }
                }
            }
            Column {
                x: side.width + 6; y: tb.height + 6
                width: parent.width - side.width - 12
                spacing: Math.max(3, Math.round(win.height * 0.07))
                Rectangle { width: parent.width * 0.6; height: 3; radius: 1.5; color: shot.th.cText; opacity: 0.75 }
                Rectangle { width: parent.width * 0.9; height: 2; radius: 1; color: shot.th.cText; opacity: 0.3 }
                Rectangle { width: parent.width * 0.75; height: 2; radius: 1; color: shot.th.cText; opacity: 0.3 }
                Row {
                    spacing: 4
                    // A button in the accent, and a switch that's on
                    Rectangle {
                        width: Math.max(14, win.width * 0.22); height: Math.max(6, win.height * 0.13)
                        radius: shot.th.pRadius ? Math.min(height / 2, shot.th.pRadius / 2) : 0
                        gradient: Gradient {
                            GradientStop { position: 0; color: shot.th.pBg }
                            GradientStop { position: 1; color: shot.th.pBg2 || shot.th.pBg }
                        }
                        border.width: shot.th.pBorder === "transparent" ? 0 : 1; border.color: shot.th.pBorder
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(10, win.width * 0.12); height: Math.max(5, win.height * 0.09); radius: shot.th.winRadius ? height / 2 : 0
                        color: shot.th.accent
                        Rectangle { anchors.right: parent.right; anchors.rightMargin: 1; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.height - 2; height: width; radius: parent.radius; color: shot.mono ? "#FFFFFF" : "#FFFFFF" }
                    }
                }
            }
        }
        // The dock
        Rectangle {
            id: dockPlate
            readonly property bool vertical: shot.dockAt !== "bottom"
            readonly property int tile: Math.max(5, Math.round(shot.height * 0.075))
            width: vertical ? tile + 6 : strip.width + 8
            height: vertical ? strip.height + 8 : tile + 6
            // (the dock keeps its side when the desktop is turned round)
            x: !vertical ? (parent.width - width) / 2 : (shot.dockAt === "left") !== Say.rightToLeft ? 3 : parent.width - width - 3
            y: vertical ? (parent.height - height) / 2 + bar.height / 2 : parent.height - height - 3
            radius: shot.th.dockRadius ? Math.max(2, Math.round(shot.th.dockRadius * 0.35)) : 0
            color: shot.th.dockSolid
            border.width: 1; border.color: shot.mono ? "#000000" : shot.th.dockBorder
            Grid {
                id: strip
                anchors.centerIn: parent
                columns: dockPlate.vertical ? 1 : 32
                spacing: 2
                Repeater {
                    model: shot.live && page.apps.length ? page.apps : ["#3B82F6", "#F59E0B", "#10B981", "#EC4899", "#64748B"]
                    delegate: Item {
                        required property var modelData
                        width: dockPlate.tile; height: dockPlate.tile
                        AppIcon {
                            visible: shot.live && typeof parent.modelData === "object"
                            appId: visible ? parent.modelData.id : ""; icon: visible ? parent.modelData.icon : ""
                            size: dockPlate.tile; radius: Math.max(1, Math.round(size * 0.22))
                        }
                        Rectangle {
                            visible: typeof parent.modelData === "string"
                            anchors.fill: parent
                            radius: shot.th.tileRadius ? Math.max(1, Math.round(width * 0.25)) : 0
                            color: shot.mono ? "#FFFFFF" : (typeof parent.modelData === "string" ? parent.modelData : "transparent")
                            border.width: shot.mono || shot.th.style === "unix" || shot.th.style === "gray" ? 1 : 0; border.color: "#000000"
                        }
                    }
                }
            }
        }
    }

    // ---- Your look, drawn -----------------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            // The desktop now, on a monitor
            Column {
                id: monitor
                width: Math.round(parent.width * 0.47)
                spacing: 0
                Rectangle {
                    width: parent.width; height: Math.round(width * 0.62)
                    radius: page.c.square ? 0 : 10
                    color: page.c.mono ? page.c.text : page.t.bevel ? "#2A2D38" : "#1E293B"
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Your desktop in %1").arg(Theme.displayName(Appearance.theme, Appearance.dark))
                    ThemeShot {
                        anchors.fill: parent
                        anchors.margins: page.c.mono ? 2 : page.c.square ? 3 : 5
                        th: page.t
                        live: true
                    }
                }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 34; height: 10; color: page.c.mono ? page.c.text : page.t.bevel ? "#3A3E4A" : "#334155" }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 110; height: 5; radius: page.c.square ? 0 : 2.5; color: page.c.mono ? page.c.text : page.t.bevel ? "#3A3E4A" : "#334155" }
            }
            Column {
                width: parent.width - monitor.width - 22
                spacing: 10
                Column {
                    width: parent.width
                    spacing: 2
                    Text { text: qsTr("YOUR LOOK"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; elide: Text.ElideRight; text: Theme.displayName(Appearance.theme, Appearance.dark); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: page.themeInfo.desc || "" }
                }
                // Light or dark: the same theme, drawn both ways
                Row {
                    width: parent.width
                    spacing: 10
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Light or dark")
                    Repeater {
                        model: [{ dark: false, label: qsTr("Light", "colour schemes: light, not dark") }, { dark: true, label: qsTr("Dark") }]
                        delegate: Choice {
                            id: shade
                            required property var modelData
                            readonly property var th: Theme.build(Appearance.theme, Theme.level, Appearance.accent || "", "", "", modelData.dark)
                            width: (parent.width - 10) / 2; height: shadePic.height + 34
                            on: Appearance.dark === modelData.dark
                            name: modelData.label
                            onPicked: ControlPanel.setDark(modelData.dark)
                            ThemeShot {
                                id: shadePic
                                x: 6; y: 6
                                width: parent.width - 12; height: Math.round(width * 0.5)
                                th: shade.th
                            }
                            Row {
                                x: 9; y: shadePic.y + shadePic.height + 6
                                spacing: 6
                                Text { anchors.verticalCenter: parent.verticalCenter; text: shade.modelData.dark ? "☾" : "☀"; color: shade.on && !page.c.mono ? page.c.accent : page.c.muted; font.pixelSize: Theme.fs(13) }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: shade.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: shade.on ? Font.DemiBold : Font.Medium }
                            }
                            Tick { on: shade.on; anchors.right: parent.right; anchors.rightMargin: 8; y: shadePic.y + shadePic.height + 5; width: 16; height: 16 }
                        }
                    }
                }
                Small { width: parent.width; text: qsTr("Each theme has a dark version with the same shapes and character: %1.").arg(Theme.displayName(Appearance.theme, true)) }
                // The accent (Frosted's own)
                Column {
                    width: parent.width
                    spacing: 7
                    Column {
                        width: parent.width
                        spacing: 1
                        Text { text: qsTr("Accent colour"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Small { width: parent.width; text: Appearance.theme === "Frosted" ? qsTr("Buttons, switches and selections.") : qsTr("Only Frosted takes an accent; this theme has its own colours.") }
                    }
                    Row {
                        spacing: 8
                        opacity: Appearance.theme === "Frosted" ? 1 : 0.45
                        Repeater {
                            model: Theme.accents
                            delegate: Rectangle {
                                id: swatch
                                required property string modelData
                                readonly property bool on: (Appearance.accent || "#2563EB").toUpperCase() === modelData.toUpperCase()
                                width: 26; height: 26; radius: page.c.square ? 0 : 13
                                color: page.c.mono ? page.c.bg : modelData
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Rectangle {
                                    visible: swatch.on
                                    anchors.fill: parent; anchors.margins: -4; radius: page.c.square ? 0 : width / 2
                                    color: "transparent"; border.width: 2; border.color: page.c.mono ? page.c.text : swatch.modelData
                                }
                                Text { anchors.centerIn: parent; visible: swatch.on; text: "✓"; color: page.c.mono ? page.c.text : "#FFFFFF"; font.pixelSize: 12; font.bold: true }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: page.accentNames[modelData.toUpperCase()] || modelData
                                Accessible.checked: on
                                MouseArea {
                                    id: swatchMouse
                                    anchors.fill: parent
                                    enabled: Appearance.theme === "Frosted"
                                    hoverEnabled: true
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: ControlPanel.setAccent(swatch.modelData === "#2563EB" ? "" : swatch.modelData)
                                }
                                HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: page.accentNames[swatch.modelData.toUpperCase()] || swatch.modelData }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Every theme ------------------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 10
            Text {
                id: themeTitle
                text: qsTr("Theme")
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text { anchors.baseline: themeTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - themeTitle.width - 10)); elide: Text.ElideRight; text: qsTr("Shapes, colours, type and the wallpaper, all at once."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Grid {
            id: themes
            width: parent.width
            columns: width > 560 ? 3 : 2
            spacing: 10
            Repeater {
                model: Theme.themeList
                delegate: Choice {
                    id: card
                    required property var modelData
                    readonly property var th: Theme.build(modelData.name, Theme.level, modelData.name === "Frosted" ? (Appearance.accent || "") : "", "", "", Appearance.dark)
                    width: (themes.width - (themes.columns - 1) * themes.spacing) / themes.columns
                    height: preview.height + names.implicitHeight + 24
                    on: modelData.name === Appearance.theme
                    name: modelData.name
                    onPicked: ControlPanel.setTheme(modelData.name)
                    ThemeShot {
                        id: preview
                        x: 7; y: 7
                        width: parent.width - 14; height: Math.round(width * 0.5)
                        th: card.th
                    }
                    Column {
                        id: names
                        x: 10; anchors.top: preview.bottom; anchors.topMargin: 8
                        width: parent.width - 20 - 22
                        spacing: 1
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: Theme.displayName(card.modelData.name, Appearance.dark)
                            color: page.c.text
                            font.family: card.th.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: card.modelData.desc
                            color: page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Tick { on: card.on; anchors.right: parent.right; anchors.rightMargin: 9; y: preview.y + preview.height + 8 }
                }
            }
        }
    }

    TopBarCard {
        id: topBarCard
        width: parent.width
    }

    // ---- Effects, the dock, motion -----------------------------------------------
    Card {
        width: parent.width
        spacing: 0
        Item {
            x: 16; width: parent.width - 32
            height: effectsCol.implicitHeight + 28
            Column {
                id: effectsCol
                y: 14
                width: parent.width
                spacing: 10
                Row {
                    width: parent.width
                    spacing: 10
                    Text { id: fxTitle; text: qsTr("Effects"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        anchors.baseline: fxTitle.baseline
                        width: Math.max(0, Math.min(implicitWidth, parent.width - fxTitle.width - 10)); elide: Text.ElideRight
                        text: Appearance.level === "Basic" ? qsTr("Solid panels now") : Appearance.level === "Balanced" ? qsTr("See-through panels now, without blur") : qsTr("Glass now")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Row {
                    width: parent.width
                    spacing: 10
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Effects")
                    Repeater {
                        model: [{ value: "Auto", label: qsTr("Auto"), sub: qsTr("As the hardware allows") },
                                { value: "Full", label: qsTr("Full"), sub: qsTr("Blurred glass") },
                                { value: "Balanced", label: qsTr("Balanced"), sub: qsTr("See-through, no blur") },
                                { value: "Basic", label: qsTr("Basic", "effects"), sub: qsTr("Solid and lightest") }]
                        delegate: Choice {
                            id: fx
                            required property var modelData
                            // What the picture shows: Auto shows what it chose
                            readonly property string look: modelData.value === "Auto" ? (Appearance.level || "Full") : modelData.value
                            width: (parent.width - 30) / 4; height: fxPic.height + 50
                            on: Appearance.effects === modelData.value
                            name: modelData.label
                            onPicked: ControlPanel.setEffects(modelData.value)
                            Rectangle {
                                id: fxPic
                                x: 6; y: 6; width: parent.width - 12; height: 62
                                radius: page.c.square ? 0 : 5
                                clip: true
                                color: page.c.mono ? page.c.bg : page.hue.wash
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                // Colours behind the panel
                                Rectangle { x: 8; y: 6; width: 40; height: 40; radius: 20; color: page.c.mono ? page.c.text : page.hue.mid }
                                Rectangle { x: parent.width - 44; y: 24; width: 50; height: 50; radius: 25; color: page.c.mono ? page.c.text : "#8B5CF6" }
                                // The panel: glass (blurred: soft shapes), see-through, or solid
                                Rectangle {
                                    id: pane
                                    x: 16; y: 14; width: parent.width - 32; height: 36
                                    radius: page.c.square ? 0 : 4
                                    clip: true
                                    color: fx.look === "Basic" ? (page.c.mono ? page.c.bg : page.t.dark ? "#26262A" : "#F8FAFC")
                                         : Paint.alpha(page.t.dark ? "#26262A" : "#FFFFFF", fx.look === "Full" ? 0.55 : 0.4)
                                    border.width: 1; border.color: page.c.mono ? page.c.text : Paint.alpha(page.t.dark ? "#FFFFFF" : "#0F172A", 0.15)
                                    // Blur, drawn: the shapes behind, bigger and softer
                                    Repeater {
                                        model: fx.look === "Full" && !page.c.mono ? [[-16, -14, 52, page.hue.mid], [pane.width - 34, 6, 60, "#8B5CF6"]] : []
                                        delegate: Rectangle {
                                            required property var modelData
                                            x: modelData[0]; y: modelData[1]; width: modelData[2]; height: width; radius: width / 2
                                            color: modelData[3]; opacity: 0.22
                                        }
                                    }
                                    Column {
                                        x: 7; anchors.verticalCenter: parent.verticalCenter
                                        spacing: 4
                                        Rectangle { width: pane.width * 0.5; height: 3; radius: 1.5; color: page.c.mono ? page.c.text : page.t.dark ? "#FFFFFF" : "#0F172A"; opacity: 0.7 }
                                        Rectangle { width: pane.width * 0.7; height: 2; radius: 1; color: page.c.mono ? page.c.text : page.t.dark ? "#FFFFFF" : "#0F172A"; opacity: 0.35 }
                                    }
                                }
                                Rectangle {
                                    visible: fx.modelData.value === "Auto"
                                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 4
                                    width: autoText.implicitWidth + 10; height: 15; radius: page.c.square ? 0 : 7.5
                                    color: page.c.mono ? page.c.bg : page.c.card
                                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                                    Text { id: autoText; anchors.centerIn: parent; text: Appearance.level || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold }
                                }
                            }
                            Column {
                                x: 10; y: fxPic.y + fxPic.height + 7
                                width: parent.width - 20 - 20
                                Text { text: fx.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: fx.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            Tick { on: fx.on; anchors.right: parent.right; anchors.rightMargin: 8; y: fxPic.y + fxPic.height + 9; width: 16; height: 16 }
                        }
                    }
                }
                Small {
                    width: parent.width
                    text: Appearance.effects === "Auto"
                          ? (Appearance.level === "Full" ? qsTr("Auto follows the graphics hardware: this computer has a GPU, so glass is on.")
                                                         : qsTr("Auto follows the graphics hardware: without a GPU, panels are solid."))
                          : qsTr("Full is translucent glass; Basic is solid and the lightest on the processor.")
                }
            }
        }
        Line {}
        // The dock's place, drawn
        Item {
            x: 16; width: parent.width - 32; height: places.height + 26
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - places.width - 16
                spacing: 2
                Text { text: qsTr("Dock position"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Small { width: parent.width; text: qsTr("The desktop's icons move aside when the dock is on the right.") }
            }
            Row {
                id: places
                property bool upright: true      // (the dock keeps its side in every language)
                anchors.right: parent.right; y: 13
                spacing: 10
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Dock position")
                Repeater {
                    model: [{ value: "left", label: qsTr("Left") }, { value: "bottom", label: qsTr("Bottom") }, { value: "right", label: qsTr("Right") }]
                    delegate: Column {
                        id: place
                        required property var modelData
                        readonly property bool on: page.dock === modelData.value
                        spacing: 5
                        Choice {
                            width: 78; height: 50
                            on: place.on
                            name: place.modelData.label
                            onPicked: ControlPanel.setDockPosition(place.modelData.value)
                            Rectangle { x: 3; y: 3; width: parent.width - 6; height: 5; color: page.c.mono ? page.c.text : page.t.barSolid; opacity: page.c.mono ? 1 : 0.9
                                        border.width: page.c.mono ? 0 : 1; border.color: page.c.divider }
                            Rectangle {
                                color: page.c.mono ? page.c.text : page.hue.mid
                                radius: page.c.square ? 0 : 2
                                width: place.modelData.value === "bottom" ? 34 : 5
                                height: place.modelData.value === "bottom" ? 5 : 24
                                x: place.modelData.value === "left" ? 5 : place.modelData.value === "right" ? parent.width - 10 : (parent.width - width) / 2
                                y: place.modelData.value === "bottom" ? parent.height - 10 : (parent.height - height) / 2 + 3
                            }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: place.modelData.label
                            color: place.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: place.on ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Reduce motion")
            subtitle: qsTr("Windows and panels appear without animating.")
            divider: false
            Toggle {
                name: qsTr("Reduce motion")
                checked: Appearance.reduceMotion
                onToggled: (on) => ControlPanel.setReduceMotion(on)
            }
        }
    }

    // ---- See-through windows (0.9.7) ------------------------------------------------
    WindowGlassCard {
        id: windowGlassCard
        width: parent.width
        host: page.host
    }

    // ---- Icons --------------------------------------------------------------------
    Card {
        width: parent.width
        SettingRow {
            title: qsTr("Icons")
            subtitle: qsTr("The Control Panel's icons are drawn for each theme. App icons drawn for each theme come next.")
            divider: false
            Row {
                spacing: 8
                Repeater {
                    model: ["appearance", "fonts", "displays", "security", "tasks", "console"]
                    delegate: Tile { required property string modelData; item: Items.byId(modelData); size: 36 }
                }
            }
        }
    }
}
