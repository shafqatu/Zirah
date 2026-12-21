import QtQuick
import Zirah.Ui

// The backdrop of a Zirah app window, as USB Maker draws its window: the
// panels (sidebar, content) float on it. Frosted and Glass: translucent glass,
// which the compositor blurs (Full effects; solid on Basic). Gel: its blue
// gradient. Unix Classic and Gray Classic: the theme's stripes. Mono: its
// checkerboard. Rounded like the window.
Item {
    id: backdrop
    property real radius: 0
    readonly property var t: Theme.t

    readonly property bool still: Theme.level === "Basic"

    // Frosted and Glass with effects: see-through, and the compositor blurs
    // what's behind
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.t.winKind === "glass" && !picture.visible
        color: backdrop.t.winBg
    }
    // On the Basic level nothing blurs, so the window shows a softened copy
    // of the theme's wallpaper itself, under the glass's tint, as USB Maker
    // does: decoded tiny and drawn large, which softens it for free. No
    // shaders (they aren't there without a GPU), so the rounded corners are
    // two clipped bands of the picture plus four small solid quarter-circles.
    Item {
        id: picture
        anchors.fill: parent
        readonly property url source: backdrop.t.winKind === "glass" && backdrop.still ? Theme.wallpaperSource : ""
        readonly property real r: Math.min(backdrop.radius, width / 2, height / 2)
        visible: source != "" && across.status === Image.Ready

        Item {
            clip: true
            y: picture.r; width: picture.width; height: picture.height - 2 * picture.r
            Image {
                id: across; y: -picture.r
                width: picture.width; height: picture.height
                source: picture.source
                sourceSize: Qt.size(144, 90)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }
        }
        Item {
            clip: true
            x: picture.r; width: picture.width - 2 * picture.r; height: picture.height
            Image {
                x: -picture.r
                width: picture.width; height: picture.height
                source: picture.source
                sourceSize: Qt.size(144, 90)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }
        }
        Repeater {
            model: picture.r > 0 ? 4 : 0
            delegate: Item {
                required property int index
                clip: true
                width: picture.r; height: picture.r
                x: index % 2 ? picture.width - picture.r : 0
                y: index < 2 ? 0 : picture.height - picture.r
                Rectangle {
                    width: 2 * picture.r; height: width; radius: picture.r
                    x: index % 2 ? -picture.r : 0
                    y: index < 2 ? 0 : -picture.r
                    color: backdrop.t.winSolid
                }
            }
        }
        // The glass's tint
        Rectangle { anchors.fill: parent; radius: picture.r; color: backdrop.t.winTint }
    }
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.t.winKind === "gradient"
        gradient: Gradient {
            GradientStop { position: 0; color: backdrop.t.night ? backdrop.t.winSolid : (backdrop.t.winGrad[0] || backdrop.t.wall) }
            GradientStop { position: 1; color: backdrop.t.night ? backdrop.t.winSolid : (backdrop.t.winGrad[1] || backdrop.t.wall2) }
        }
    }
    // The classic themes' patterns, as on their desktops
    Canvas {
        id: pattern
        anchors.fill: parent
        visible: backdrop.t.winKind === "stripes" || backdrop.t.winKind === "checker"
        // One small tile, repeated: the checker and the stripes are drawn
        // into a pattern once, not square by square (a 2-pixel checker was
        // about 100,000 squares for each resize)
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const a = Qt.color(backdrop.t.night ? backdrop.t.wall : (backdrop.t.winGrad[0] || backdrop.t.wall))
            const b = Qt.color(backdrop.t.night ? backdrop.t.wall2 : (backdrop.t.winGrad[1] || backdrop.t.wall2))
            const checker = backdrop.t.winKind === "checker"
            const band = checker ? 2 : (backdrop.t.style === "gray" ? 4 : 3)
            const size = 2 * band                       // the tile repeats every two bands
            const tile = ctx.createImageData(size, size)
            for (let y = 0; y < size; ++y) {
                for (let x = 0; x < size; ++x) {
                    // Checker: squares of band × band. Stripes: diagonal, rising to the right
                    const second = checker ? ((Math.floor(x / band) + Math.floor(y / band)) % 2 === 1)
                                           : (((x + y) % size) < band)
                    const col = second ? b : a
                    const i = 4 * (y * size + x)
                    tile.data[i] = Math.round(col.r * 255); tile.data[i + 1] = Math.round(col.g * 255)
                    tile.data[i + 2] = Math.round(col.b * 255); tile.data[i + 3] = Math.round(col.a * 255)
                }
            }
            ctx.fillStyle = a                           // under the pattern, in case it can't be made
            ctx.fillRect(0, 0, width, height)
            const repeated = ctx.createPattern(tile, "repeat")
            if (repeated) { ctx.fillStyle = repeated; ctx.fillRect(0, 0, width, height) }
        }
        Connections { target: backdrop; function onTChanged() { pattern.requestPaint() } }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
    }
}
