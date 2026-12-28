import QtQuick
import QtQuick.Window
import Zirah.Ui

// The desktop background for the current theme, drawn to any size. Positions
// come from the 1440×900 design and scale with the screen.
Item {
    id: wall
    readonly property var t: Theme.t
    property real blurAmount: 0   // the greeter asks for a blurred copy
    // The shell's desktop keeps its picture only on the graphics card, 16 MB less
    // for each 2560×1600 screen (its "wallpaper" image provider, src/shell/wallpaperonce.h)
    property bool keepOnce: false
    readonly property string pictureSource: keepOnce && Theme.wallpaperSource.startsWith("file:///")
        ? "image://wallpaper/" + encodeURIComponent(Theme.wallpaperSource.substring(7)) : Theme.wallpaperSource
    // A picture (Theme.wallpaperSource) covers the drawn pattern once it has loaded
    readonly property bool showsPicture: picture.status === Image.Ready
    // Only the person's own wallpaper shows: while their picture loads, the
    // theme's plain colour is under it, never the drawn pattern, which is for
    // no picture or one that can't be read. After signing in again the circles
    // showed through the picture as it faded in (0.9.8).
    readonly property bool patterned: Theme.wallpaperSource === "" || picture.status === Image.Error

    Rectangle { anchors.fill: parent; color: wall.t.wall; visible: wall.t.wallKind === "blobs" || !wall.patterned }

    Rectangle {
        // Gel: a diagonal gradient. Rotated gradient = rotated, oversized rectangle.
        visible: wall.patterned && wall.t.wallKind === "gradient"
        anchors.centerIn: parent
        width: parent.width * 1.6; height: parent.height * 1.6
        rotation: -20
        gradient: Gradient { GradientStop { position: 0; color: wall.t.wall } GradientStop { position: 1; color: wall.t.wall2 } }
    }

    Canvas {
        id: pattern
        visible: wall.patterned && (wall.t.wallKind === "stripes" || wall.t.wallKind === "checker")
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
        visible: wall.patterned && wall.t.blobs.length === 4
        readonly property real sx: width / 1440
        readonly property real sy: height / 900
        Rectangle { x: -80 * parent.sx; y: 420 * parent.sy; width: 660 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[0] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 1020 * parent.sx; y: -180 * parent.sy; width: 580 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[1] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 1100 * parent.sx; y: 560 * parent.sy; width: 480 * parent.sx; height: width; radius: width / 2; color: "transparent"; border.width: 60 * parent.sx; border.color: wall.t.blobs[2] || "transparent"; opacity: wall.t.blobOp }
        Rectangle { x: 620 * parent.sx; y: 720 * parent.sy; width: 320 * parent.sx; height: width; radius: width / 2; color: wall.t.blobs[3] || "transparent"; opacity: wall.t.blobOp }
    }

    // The size the picture is decoded at: the screen's, not the picture's
    // 3840×2400, and only sizes it really has. The shell's layer windows pass
    // through 0×0 as they go on the screen (Popup.qml): decoded again for that
    // and then for the screen, the picture came back fading in over the circles
    // after signing in (0.9.8). Nothing is decoded before there's a size.
    readonly property size wantedSize: Qt.size(Math.round(picture.width * Screen.devicePixelRatio), Math.round(picture.height * Screen.devicePixelRatio))
    property size decodeSize: Qt.size(0, 0)
    function settle() {
        const w = wantedSize.width, h = wantedSize.height
        if (w > 1 && h > 1 && (w !== decodeSize.width || h !== decodeSize.height)) decodeSize = Qt.size(w, h)
    }
    onWantedSizeChanged: settle()
    Component.onCompleted: settle()

    // On a screen taller than 16:10 (a turned monitor), Zirah's pictures (all
    // 16:10) show the part index.json's "focus" names, not always the middle:
    // the picture as tall as the screen, moved across. Others fill the screen
    // from the middle, as everywhere.
    readonly property real focusX: Theme.wallpaper === "" ? 0.5 : WallpaperIndex.focusOf(Theme.wallpaper)
    readonly property bool across: focusX !== 0.5 && width > 0 && width < height * 1.6
    clip: across
    Image {
        id: picture
        objectName: "wallpaperPhoto"   // the shell's wait screen stays until it's on (src/shell/main.cpp, tellWhenDrawn)
        width: wall.across ? Math.round(wall.height * 1.6) : wall.width
        height: wall.height
        x: wall.across ? Math.round((wall.width - width) * wall.focusX) : 0
        source: wall.decodeSize.width > 0 ? wall.pictureSource : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: false
        smooth: true
        sourceSize: wall.decodeSize
        // A new picture, or the same at a new size, comes in place of the one on
        // the screen once it's ready: nothing shows through while it loads
        retainWhileLoading: true
        // Faded in when it first comes; out only when there's none
        property bool arrived: false
        onStatusChanged: {
            if (status === Image.Ready) arrived = true
            else if (status === Image.Null || status === Image.Error) arrived = false
        }
        opacity: arrived ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlow } }
        // For the shell's wait screen: the person's own picture is on (at its
        // size and faded in), or there's none to wait for
        readonly property bool settled: wall.patterned
            || (status === Image.Ready && opacity >= 0.999 && wall.decodeSize.width > 1 && wall.width > 1 && wall.height > 1)
    }
}
