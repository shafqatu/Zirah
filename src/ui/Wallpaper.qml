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
    readonly property bool showsPicture: face.status === Image.Ready
    // Only the person's own wallpaper shows: while their picture loads, the
    // theme's plain colour is under it, never the drawn pattern, which is for
    // no picture or one that can't be read. After signing in again the circles
    // showed through the picture as it faded in (0.9.8).
    readonly property bool patterned: Theme.wallpaperSource === "" || face.status === Image.Error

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
    readonly property size wantedSize: Qt.size(Math.round(pictureWidth * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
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
    readonly property real pictureWidth: across ? Math.round(height * 1.6) : width
    clip: across

    // A new picture fades in over the one on the screen (Theme.durSlow; at once
    // with Reduce motion), and the old one is let go when it's in: two pictures
    // only for that moment, one otherwise. The same picture at a new size comes
    // in place of itself, without a fade. (One Image kept the old picture while
    // the new one loaded and then swapped them in one frame, 26 Dec to 0.9.11.)
    property var shown: slotA        // the picture on the screen (an Image here); its want is "" when there's none
    property var coming: null        // the next one, loading, or fading in over it
    readonly property var face: coming ? coming : shown     // the person's own picture, as it is now
    readonly property string wanted: decodeSize.width > 0 ? pictureSource : ""
    onWantedChanged: take()
    function take() {
        const src = wanted
        if (coming) {
            if (coming.want === src) return
            if (fade.running) landed()                        // the one fading in is on: the next comes over it
            else { coming.want = ""; coming.opacity = 0; coming = null }   // still loading, and not wanted any more
        }
        if (shown.want === src) return
        if (src === "") { shown.want = ""; return }
        const next = shown === slotA ? slotB : slotA
        next.opacity = 0
        next.z = 1; shown.z = 0
        coming = next
        next.want = src
        if (next.status === Image.Ready || next.status === Image.Error) arrived(next)
    }
    function arrived(slot) {
        if (slot !== coming) return
        if (fade.running && fade.target === slot) return   // the same one again at a new size: its fade goes on
        if (slot.status === Image.Error || Theme.durSlow <= 0) { landed(); return }
        fade.target = slot
        fade.restart()
    }
    function landed() {
        if (!coming) return
        fade.stop()            // (stop() doesn't send finished: no second landed())
        const old = shown
        shown = coming
        coming = null
        shown.opacity = 1
        old.want = ""          // its texture goes with it
        old.opacity = 0
    }
    NumberAnimation { id: fade; property: "opacity"; from: 0; to: 1; duration: Theme.durSlow; onFinished: wall.landed() }

    // The two places for a picture (shown and coming take turns in them)
    Item {
        anchors.fill: parent
        objectName: "wallpaperPhoto"   // the shell's wait screen stays until it's on (src/shell/main.cpp, tellWhenDrawn)
        // For the shell's wait screen: the person's own picture is on (at its
        // size and faded in), or there's none to wait for
        readonly property bool settled: wall.patterned
            || (wall.face.status === Image.Ready && wall.face.opacity >= 0.999 && wall.decodeSize.width > 1 && wall.width > 1 && wall.height > 1)
        Image {
            id: slotA
            property string want: ""
            source: want
            width: wall.pictureWidth
            height: wall.height
            x: wall.across ? Math.round((wall.width - width) * wall.focusX) : 0
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            smooth: true
            sourceSize: wall.decodeSize
            // The same picture at a new size stays on the screen while it loads again
            retainWhileLoading: true
            opacity: 0
            visible: want !== ""
            onStatusChanged: if (status === Image.Ready || status === Image.Error) wall.arrived(slotA)
        }
        Image {
            id: slotB
            property string want: ""
            source: want
            width: wall.pictureWidth
            height: wall.height
            x: wall.across ? Math.round((wall.width - width) * wall.focusX) : 0
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            smooth: true
            sourceSize: wall.decodeSize
            // The same picture at a new size stays on the screen while it loads again
            retainWhileLoading: true
            opacity: 0
            visible: want !== ""
            onStatusChanged: if (status === Image.Ready || status === Image.Error) wall.arrived(slotB)
        }
    }
}
