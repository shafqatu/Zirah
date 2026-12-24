import QtQuick
import QtQuick.Window
import Zirah.Ui

// The desktop background for the current theme, drawn to any size. Positions
// come from the 1440×900 design and scale with the screen.
Item {
    id: wall
    readonly property var t: Theme.t
    property real blurAmount: 0   // the greeter asks for a blurred copy
    // A picture (Theme.wallpaperSource) covers the drawn pattern once it has loaded
    readonly property bool showsPicture: picture.status === Image.Ready

    Rectangle { anchors.fill: parent; color: wall.t.wall; visible: wall.t.wallKind === "blobs" }

    Rectangle {
        // Gel: a diagonal gradient. Rotated gradient = rotated, oversized rectangle.
        visible: wall.t.wallKind === "gradient"
        anchors.centerIn: parent
        width: parent.width * 1.6; height: parent.height * 1.6
        rotation: -20
        gradient: Gradient { GradientStop { position: 0; color: wall.t.wall } GradientStop { position: 1; color: wall.t.wall2 } }
    }

    Canvas {
        id: pattern
        visible: wall.t.wallKind === "stripes" || wall.t.wallKind === "checker"
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = wall.t.wall
            ctx.fillRect(0, 0, width, height)
            ctx.fillStyle = wall.t.wall2
            if (wall.t.wallKind === "checker") {
                const s = 4
                for (let y = 0; y < height; y += s)
                    for (let x = ((y / s) % 2) * s; x < width; x += 2 * s) ctx.fillRect(x, y, s, s)
            } else {
                const band = wall.t.style === "gray" ? 4 : 3
                ctx.save(); ctx.translate(width / 2, height / 2); ctx.rotate(-Math.PI / 4)
                const span = Math.max(width, height) * 1.5
                for (let x = -span; x < span; x += 2 * band) ctx.fillRect(x, -span, band, 2 * span)
                ctx.restore()
            }
        }
        Connections { target: wall; function onTChanged() { pattern.requestPaint() } }
        onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
    }

    // Four soft shapes, as in the design.
    Item {
        anchors.fill: parent
        visible: wall.t.blobs.length === 4
        readonly property real sx: width / 1440
        readonly property real sy: height / 900
        Rectangle { x: -80 * parent.sx; y: 420 * parent.sy; width: 660 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[0] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 1020 * parent.sx; y: -180 * parent.sy; width: 580 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[1] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 1100 * parent.sx; y: 560 * parent.sy; width: 480 * parent.sx; height: width; radius: width / 2; color: "transparent"; border.width: 60 * parent.sx; border.color: wall.t.blobs[2] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 620 * parent.sx; y: 720 * parent.sy; width: 320 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[3] || "transparent"; opacity: wall.t.blobOp }
    }

    Image {
        id: picture
        objectName: "wallpaperPhoto"   // the shell's wait screen stays until it's on (src/shell/main.cpp, tellWhenDrawn)
        anchors.fill: parent
        source: Theme.wallpaperSource
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: false
        smooth: true
        // Decode at the screen's size, not the picture's 3840×2400
        sourceSize.width: Math.max(1, Math.round(width * Screen.devicePixelRatio))
        sourceSize.height: Math.max(1, Math.round(height * Screen.devicePixelRatio))
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlow } }
    }
}
