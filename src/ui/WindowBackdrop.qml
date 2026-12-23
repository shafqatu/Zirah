import QtQuick
import Zirah.Ui

// The backdrop of a Zirah app window, as USB Maker draws its window: the
// panels (sidebar, content) float on it. Frosted and Glass: glass, see
// below. Gel: its blue gradient. Unix Classic and Gray Classic: the theme's
// stripes. Mono: its checkerboard. Rounded like the window.
Item {
    id: backdrop
    property real radius: 0
    readonly property var t: Theme.t
    readonly property bool glass: t.winKind === "glass"
    // Frosted's and Glass's glass (0.9.7): the wallpaper, softened, under the
    // glass's tint, as USB Maker does, and through it as much of the desktop
    // behind (which the compositor blurs) as Theme.winBlend says: 0 on Basic,
    // Balanced and on battery, where nothing blurs, so other windows never
    // show sharp through a window; up to 1, the glass as it was until 0.9.6.
    readonly property real blend: Theme.winBlend

    // One band of the picture: the whole picture (whole: its size), clipped to the band
    component Band: Item {
        property alias source: band.source
        property alias status: band.status
        property size whole
        clip: true
        Image {
            id: band
            x: -parent.x; y: -parent.y
            width: parent.whole.width; height: parent.whole.height
            sourceSize: Qt.size(144, 90)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            smooth: true
        }
    }

    // Without a picture (the theme's drawn pattern, or not read yet): the
    // glass's solid colour in its place
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.glass && backdrop.blend < 1 && !picture.visible
        color: backdrop.t.winSolid
        opacity: 1 - backdrop.blend
    }
    // The softened wallpaper: decoded tiny and drawn large, which softens it
    // for free. No shaders (they aren't there without a GPU), so the rounded
    // corners are three bands of the picture that don't overlap (each one is
    // see-through on its own as blend grows) plus four small solid
    // quarter-circles.
    Item {
        id: picture
        anchors.fill: parent
        readonly property url source: backdrop.glass && backdrop.blend < 1 ? Theme.wallpaperSource : ""
        readonly property real r: Math.min(backdrop.radius, width / 2, height / 2)
        readonly property size whole: Qt.size(width, height)
        visible: source != "" && middle.status === Image.Ready
        opacity: 1 - backdrop.blend

        // The middle, the whole width; the top and the bottom between the corners
        Band { id: middle; source: picture.source; whole: picture.whole; y: picture.r; width: picture.width; height: picture.height - 2 * picture.r }
        Band { visible: picture.r > 0; source: picture.source; whole: picture.whole; x: picture.r; width: picture.width - 2 * picture.r; height: picture.r }
        Band { visible: picture.r > 0; source: picture.source; whole: picture.whole; x: picture.r; y: picture.height - picture.r; width: picture.width - 2 * picture.r; height: picture.r }
        Repeater {
            model: picture.r > 0 && picture.source != "" ? 4 : 0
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
    }
    // The glass's tint, over the picture and the desktop alike
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.glass
        color: backdrop.t.winTint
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
