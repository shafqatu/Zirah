import QtQuick
import Zirah.Ui

// A desktop in a theme, small: its wallpaper (Zirah's own picture for the
// theme, or its drawn pattern), the top bar, a window with its sidebar and a
// button in the accent, and the dock. Drawn from the theme's tokens, as
// Control Panel › Appearance draws its pictures.
Item {
    id: shot
    property string themeName: "Frosted"
    property bool dark: false
    property string accent: ""
    readonly property var th: Theme.build(themeName, "Full", themeName === "Frosted" ? accent : "", "", "", dark)
    readonly property bool mono: th.style === "mono"
    readonly property string wall: { const v = Theme.defaultWallpaper(themeName); return v === "pattern" ? "" : v }
    readonly property color winFill: Qt.color(th.cBg).a > 0.99 ? th.cBg : th.cSolid
    clip: true

    // The wallpaper: the theme's colours, its pattern, then the picture over them
    Rectangle { anchors.fill: parent; color: shot.th.wall }
    Rectangle {
        visible: shot.th.wallKind === "gradient"
        anchors.fill: parent
        gradient: Gradient { GradientStop { position: 0; color: shot.th.wall } GradientStop { position: 1; color: shot.th.wall2 } }
    }
    Canvas {
        visible: shot.th.wallKind === "stripes" || shot.th.wallKind === "checker"
        anchors.fill: parent
        readonly property string key: shot.th.wallKind + shot.th.wall + shot.th.wall2 + width + "x" + height
        onKeyChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = String(shot.th.wall); ctx.fillRect(0, 0, width, height)
            ctx.fillStyle = String(shot.th.wall2)
            if (shot.th.wallKind === "checker") {
                const s = 2
                for (let y = 0; y < height; y += s)
                    for (let x = ((y / s) % 2) * s; x < width; x += 2 * s) ctx.fillRect(x, y, s, s)
            } else {
                ctx.save(); ctx.translate(width / 2, height / 2); ctx.rotate(-Math.PI / 4)
                const span = Math.max(width, height) * 1.5
                for (let x = -span; x < span; x += 5) ctx.fillRect(x, -span, 2, 2 * span)
                ctx.restore()
            }
        }
    }
    Item {
        anchors.fill: parent
        visible: shot.th.blobs.length >= 3 && picture.status !== Image.Ready
        Rectangle { x: -parent.width * 0.08; y: parent.height * 0.46; width: parent.width * 0.5; height: width; radius: width / 2; color: shot.th.blobs[0] || "transparent"; opacity: shot.th.blobOp }
        Rectangle { x: parent.width * 0.66; y: -parent.height * 0.34; width: parent.width * 0.46; height: width; radius: width / 2; color: shot.th.blobs[1] || "transparent"; opacity: shot.th.blobOp }
    }
    Image {
        id: picture
        anchors.fill: parent
        source: shot.wall !== "" ? "file:///usr/share/zirah/wallpapers/" + shot.wall + ".webp" : ""
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(360, 225)
        asynchronous: true
        smooth: true
    }
    // The dark version dims a light picture a little, as the desktop does at night
    Rectangle { anchors.fill: parent; visible: shot.dark && picture.status === Image.Ready && !shot.mono; color: Qt.rgba(0, 0, 0, 0.25) }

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
    // A window: a hard shadow in the classic themes, soft elsewhere
    Rectangle {
        visible: shot.th.hardShadow === true
        x: win.x + 3; y: win.y + 3; width: win.width; height: win.height
        color: shot.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.4)
    }
    Rectangle {
        visible: shot.th.hardShadow !== true
        x: win.x - 1; y: win.y + 2; width: win.width + 2; height: win.height + 2
        radius: win.radius + 1
        color: Qt.rgba(0, 0, 0, shot.th.dark ? 0.35 : 0.16)
    }
    Rectangle {
        id: win
        x: Math.round(parent.width * 0.12); y: Math.round(parent.height * 0.2)
        width: Math.round(parent.width * 0.62); height: Math.round(parent.height * 0.56)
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
            id: sidebar
            y: tb.height; width: Math.round(parent.width * 0.3); height: parent.height - tb.height
            color: shot.th.sideSolid
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: shot.th.sideBorder }
            Column {
                x: 3; y: 4; width: parent.width - 6
                spacing: Math.max(2, Math.round(sidebar.height * 0.07))
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        required property int index
                        width: parent.width; height: Math.max(4, Math.round(sidebar.height * 0.13))
                        radius: shot.th.winRadius ? 2 : 0
                        color: index === 1 ? (shot.th.selGrad.length ? shot.th.selGrad[1] : shot.th.selBg) : "transparent"
                        Rectangle { x: 3; anchors.verticalCenter: parent.verticalCenter; width: parent.width * (0.5 + 0.1 * (index % 3)); height: 2; radius: 1
                                    color: index === 1 ? shot.th.selText : shot.th.sideText; opacity: index === 1 ? 0.9 : 0.4 }
                    }
                }
            }
        }
        Column {
            x: sidebar.width + 6; y: tb.height + 6
            width: parent.width - sidebar.width - 12
            spacing: Math.max(3, Math.round(win.height * 0.08))
            Rectangle { width: parent.width * 0.6; height: 3; radius: 1.5; color: shot.th.cText; opacity: 0.75 }
            Rectangle { width: parent.width * 0.9; height: 2; radius: 1; color: shot.th.cText; opacity: 0.3 }
            Rectangle { width: parent.width * 0.75; height: 2; radius: 1; color: shot.th.cText; opacity: 0.3 }
            Row {
                spacing: 4
                Rectangle {
                    width: Math.max(14, win.width * 0.24); height: Math.max(6, win.height * 0.14)
                    radius: shot.th.pRadius ? Math.min(height / 2, shot.th.pRadius / 2) : 0
                    gradient: Gradient {
                        GradientStop { position: 0; color: shot.th.pBg }
                        GradientStop { position: 1; color: shot.th.pBg2 || shot.th.pBg }
                    }
                    border.width: shot.th.pBorder === "transparent" ? 0 : 1; border.color: shot.th.pBorder
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(10, win.width * 0.13); height: Math.max(5, win.height * 0.1); radius: shot.th.winRadius ? height / 2 : 0
                    color: shot.th.accent
                    border.width: shot.mono ? 1 : 0; border.color: shot.th.text
                    Rectangle { anchors.right: parent.right; anchors.rightMargin: 1; anchors.verticalCenter: parent.verticalCenter
                                width: parent.height - 2; height: width; radius: parent.radius; color: shot.mono ? shot.th.wall : "#FFFFFF" }
                }
            }
        }
    }
    // The dock
    Rectangle {
        id: dock
        readonly property int tile: Math.max(5, Math.round(shot.height * 0.08))
        width: strip.width + 8; height: tile + 6
        x: (parent.width - width) / 2; y: parent.height - height - 3
        radius: shot.th.dockRadius ? Math.max(2, Math.round(shot.th.dockRadius * 0.35)) : 0
        color: shot.th.dockSolid
        border.width: 1; border.color: shot.mono ? shot.th.text : shot.th.dockBorder
        Row {
            id: strip
            anchors.centerIn: parent
            spacing: 2
            Repeater {
                model: ["#3B82F6", "#F59E0B", "#10B981", "#EC4899", "#64748B"]
                delegate: Rectangle {
                    required property string modelData
                    width: dock.tile; height: dock.tile
                    radius: shot.th.tileRadius ? Math.max(1, Math.round(width * 0.25)) : 0
                    color: shot.mono ? shot.th.wall : modelData
                    border.width: shot.mono || shot.th.style === "unix" || shot.th.style === "gray" ? 1 : 0
                    border.color: shot.mono ? shot.th.text : "#000000"
                }
            }
        }
    }
}
