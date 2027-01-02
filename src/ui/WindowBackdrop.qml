import QtQuick
import QtQuick.Window
import Zirah.Ui

// The backdrop of a Zirah app window, as USB Maker draws its window: the
// panels (sidebar, content) float on it. Frosted and Glass: glass, see
// below. Gel: its blue gradient. Unix Classic and Gray Classic: the theme's
// stripes. Mono: its checkerboard. Rounded like the window.
//
// See-through windows (Theme.winOpen, every look since 0.9.14): Frosted's and
// Glass's glass lets the desktop through; Gel's gradient thins into tinted
// gel; the classic looks' stripes open like slats; Mono's checker opens in a
// 4×4 ordered dither onto its own 1-bit wallpaper. What is open shows the
// desktop behind, which the compositor blurs, as far as Theme.winClear says,
// and the wallpaper, softened, for the rest: so without blur (Basic,
// Balanced, on battery) other windows never show through.
Item {
    id: backdrop
    property real radius: 0
    readonly property var t: Theme.t
    readonly property bool glass: t.winKind === "glass"
    readonly property bool gel: t.winKind === "gradient"
    readonly property bool slats: t.winKind === "stripes"
    readonly property bool mono: t.winKind === "checker"
    // How open, and how much of the desktop shows: the windows' own unless a
    // picture of another level is drawn (Appearance › See-through windows)
    property real open: Theme.winOpen
    property real clear: Theme.winClear
    // The share of what's open that is the desktop: 0 on Basic, Balanced and
    // on battery, where nothing blurs; up to 1
    readonly property real blend: glass ? Math.min(1, clear / Math.max(0.01, 1 - Qt.color(t.winTint).a))
                                        : (open > 0 ? Math.min(1, clear / open) : 0)
    // Glass's tint solid (Reduce transparency, Theme.solid): nothing shows under it
    readonly property bool solidPane: glass && Qt.color(t.winTint).a >= 1
    // The softened wallpaper shows under glass, and under Gel and the stripes once they open
    readonly property bool softWall: blend < 1 && !solidPane && (glass || ((gel || slats) && open > 0))
    // How wide the softened wallpaper is decoded: 144 for a window; a small
    // picture of one (Appearance › See-through windows) decodes it smaller,
    // to look as soft as a window does
    property int soft: 144
    // Glass's rim (paneEdge below): how wide it is, 0 in the other looks
    readonly property real rim: glass && (t.paneEdge || []).length === 4 ? (t.paneEdgeWidth || 0) : 0

    // One band of the picture: the whole picture (whole: its size), clipped to the band
    component Band: Item {
        property alias source: band.source
        property alias status: band.status
        property size whole
        property int soft: 144
        clip: true
        Image {
            id: band
            x: -parent.x; y: -parent.y
            width: parent.whole.width; height: parent.whole.height
            sourceSize: Qt.size(soft, Math.max(1, Math.round(soft * 90 / 144)))
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            smooth: true
        }
    }

    // Without a picture (the theme's drawn pattern, or not read yet): a
    // colour in its place, the glass's own, or the desktop's
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.softWall && !picture.visible
        color: backdrop.glass ? backdrop.t.winSolid : backdrop.t.wall
        opacity: 1 - backdrop.blend
    }
    // The softened wallpaper: decoded tiny and drawn large, which softens it
    // for free. No shaders (they aren't there without a GPU), so the rounded
    // corners are three bands of the picture that don't overlap (each one is
    // see-through on its own as blend grows) plus four small solid
    // quarter-circles; in Glass, four squares of the picture under its rim.
    Item {
        id: picture
        anchors.fill: parent
        readonly property url source: backdrop.softWall ? Theme.wallpaperSource : ""
        readonly property real r: Math.min(backdrop.radius, width / 2, height / 2)
        readonly property size whole: Qt.size(width, height)
        // the rim covers the curve when it's at least 1 − 1/√2 of the radius
        readonly property bool underRim: backdrop.rim > 0 && backdrop.rim >= 0.3 * r
        visible: source != "" && middle.status === Image.Ready
        opacity: 1 - backdrop.blend

        // The middle, the whole width; the top and the bottom between the corners
        Band { id: middle; source: picture.source; soft: backdrop.soft; whole: picture.whole; y: picture.r; width: picture.width; height: picture.height - 2 * picture.r }
        Band { visible: picture.r > 0; source: picture.source; soft: backdrop.soft; whole: picture.whole; x: picture.r; width: picture.width - 2 * picture.r; height: picture.r }
        Band { visible: picture.r > 0; source: picture.source; soft: backdrop.soft; whole: picture.whole; x: picture.r; y: picture.height - picture.r; width: picture.width - 2 * picture.r; height: picture.r }
        Repeater {
            model: picture.r > 0 && picture.source != "" && !picture.underRim ? 4 : 0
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
                    color: backdrop.glass ? backdrop.t.winSolid : backdrop.t.wall
                }
            }
        }
        // Glass: its rim covers the corners' curve, so the picture goes on
        // square inside it (solid quarter-circles showed as light notches in
        // the light pane's corners)
        Repeater {
            model: picture.underRim && picture.r > backdrop.rim && picture.source != "" ? 4 : 0
            delegate: Band {
                required property int index
                source: picture.source; whole: picture.whole; soft: backdrop.soft
                width: picture.r - backdrop.rim; height: width
                x: index % 2 ? picture.width - picture.r : backdrop.rim
                y: index < 2 ? backdrop.rim : picture.height - picture.r
            }
        }
    }
    // Mono: its 1-bit wallpaper behind the dither's holes, never softened (that
    // would be grey): the middle of the picture, one of its pixels to one of
    // the screen's, undrawn until the window opens. Only Mono's own pictures
    // ("mono-…", Zirah's or fetched from More pictures), which are black and
    // white: the drawn pattern and any other picture (a colour one, the
    // person's own) show the look's plain black there instead (white at night), so
    // the holes are black and white whatever the wallpaper, at no cost.
    Rectangle {
        anchors.fill: parent
        visible: backdrop.mono && backdrop.open > 0
        color: backdrop.t.wall
        clip: true
        Image {
            id: oneBit
            readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
            readonly property int pw: Math.min(3840, Math.ceil(backdrop.width * dpr))
            readonly property int ph: Math.min(2400, Math.ceil(backdrop.height * dpr))
            readonly property string wall: Theme.wallpaperSource.toString()
            readonly property bool monos: wall.startsWith("file:///usr/share/zirah/wallpapers/mono-")
                                          || /\/zirah\/wallpapers\/more\/mono-[^\/]+\.webp$/.test(wall)
            source: backdrop.mono && backdrop.open > 0 && monos ? Theme.wallpaperSource : ""
            sourceClipRect: Qt.rect(Math.floor((3840 - pw) / 2), Math.floor((2400 - ph) / 2), pw, ph)
            anchors.centerIn: parent
            width: pw / dpr; height: ph / dpr
            fillMode: Image.Stretch
            smooth: false
            cache: false
            asynchronous: true
        }
    }
    // The glass's tint, over the picture and the desktop alike: as drawn over
    // a light wallpaper, stronger over a dark one, so the words on it read
    // (Theme.build, panetint.js); solid enamel with Reduce transparency
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.glass
        color: backdrop.t.winTint
    }
    // Glass's sky on the pane, under the words (Sheen)
    Sheen {
        visible: backdrop.glass && (Theme.t.sheen || []).length === 3
        anchors.margins: Math.ceil(backdrop.radius * 0.3)
    }
    // Gel: its blue gradient, thinning into tinted gel as the window opens
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        visible: backdrop.gel
        opacity: 1 - 0.62 * Math.min(1, backdrop.open / Math.max(0.05, Theme.winMost))
        gradient: Gradient {
            GradientStop { position: 0; color: backdrop.t.night ? backdrop.t.winSolid : (backdrop.t.winGrad[0] || backdrop.t.wall) }
            GradientStop { position: 1; color: backdrop.t.night ? backdrop.t.winSolid : (backdrop.t.winGrad[1] || backdrop.t.wall2) }
        }
    }
    // ... and the gel's shine along the top, brighter the clearer it is
    Rectangle {
        visible: backdrop.gel && backdrop.open > 0 && !backdrop.t.night
        width: parent.width; height: parent.height * 0.46
        radius: backdrop.radius
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.1 + 0.12 * backdrop.open) }
            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) }
        }
    }
    // The classic themes' patterns, as on their desktops: the stripes open
    // like slats, Mono's checker in an ordered dither
    Canvas {
        id: pattern
        anchors.fill: parent
        visible: backdrop.slats || backdrop.mono
        // One small tile, repeated: the checker and the stripes are drawn
        // into a pattern once, not square by square (a 2-pixel checker was
        // about 100,000 squares for each resize)
        readonly property real open: backdrop.open
        onOpenChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const a = Qt.color(backdrop.t.night ? backdrop.t.wall : (backdrop.t.winGrad[0] || backdrop.t.wall))
            const b = Qt.color(backdrop.t.night ? backdrop.t.wall2 : (backdrop.t.winGrad[1] || backdrop.t.wall2))
            const checker = backdrop.mono
            const band = checker ? 2 : (backdrop.t.style === "gray" ? 4 : 3)
            const size = 2 * band                       // the tile repeats every two bands
            // Stripes: of each run of two bands, the last part is open (a slat's gap).
            // Checker: a 4×4 ordered (Bayer) dither of one-pixel holes
            const solidTo = checker ? size : Math.round(size * (1 - open))
            const level = checker ? Math.round(open * 16) : 0
            const bayer = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
            const tile = ctx.createImageData(size, size)
            for (let y = 0; y < size; ++y) {
                for (let x = 0; x < size; ++x) {
                    const i = 4 * (y * size + x)
                    const k = (x + y) % size
                    const hole = checker ? bayer[4 * (y % 4) + (x % 4)] < level : k >= solidTo
                    if (hole) { tile.data[i + 3] = 0; continue }
                    // Checker: squares of band × band. Stripes: diagonal, rising to the right
                    const second = checker ? ((Math.floor(x / band) + Math.floor(y / band)) % 2 === 1)
                                           : (open > 0 ? k < solidTo / 2 : k < band)
                    const col = second ? b : a
                    tile.data[i] = Math.round(col.r * 255); tile.data[i + 1] = Math.round(col.g * 255)
                    tile.data[i + 2] = Math.round(col.b * 255); tile.data[i + 3] = Math.round(col.a * 255)
                }
            }
            if (open <= 0) {
                ctx.fillStyle = a                       // under the pattern, in case it can't be made
                ctx.fillRect(0, 0, width, height)
            }
            const repeated = ctx.createPattern(tile, "repeat")
            if (repeated) { ctx.fillStyle = repeated; ctx.fillRect(0, 0, width, height) }
        }
        Connections { target: backdrop; function onTChanged() { pattern.requestPaint() } }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
    }
    // Glass's edge: green where the pane's thickness shows, lit from above
    // (the top light, the sides going down into the dark foot), with a
    // polished line just inside it
    Item {
        id: paneEdge
        anchors.fill: parent
        visible: backdrop.glass && (backdrop.t.paneEdge || []).length === 4
        readonly property var e: backdrop.t.paneEdge || []
        readonly property real ew: backdrop.t.paneEdgeWidth || 0
        readonly property real r: Math.min(backdrop.radius, width / 2, height / 2)
        Rectangle { anchors.fill: parent; radius: paneEdge.r; color: "transparent"; border.width: paneEdge.ew; border.color: paneEdge.e[1] || "transparent" }
        Rectangle { x: paneEdge.r; width: parent.width - 2 * paneEdge.r; height: paneEdge.ew; color: paneEdge.e[0] || "transparent" }
        Rectangle { x: paneEdge.r; y: parent.height - paneEdge.ew; width: parent.width - 2 * paneEdge.r; height: paneEdge.ew; color: paneEdge.e[3] || "transparent" }
        Repeater {
            model: paneEdge.visible ? 2 : 0
            delegate: Rectangle {
                required property int index
                x: index ? paneEdge.width - paneEdge.ew : 0; y: paneEdge.r
                width: paneEdge.ew; height: paneEdge.height - 2 * paneEdge.r
                gradient: Gradient {
                    GradientStop { position: 0; color: paneEdge.e[0] || "transparent" }
                    GradientStop { position: 0.28; color: paneEdge.e[1] || "transparent" }
                    GradientStop { position: 0.64; color: paneEdge.e[2] || "transparent" }
                    GradientStop { position: 1; color: paneEdge.e[3] || "transparent" }
                }
            }
        }
        // The corners: light above, dark below
        Repeater {
            model: paneEdge.visible && paneEdge.r > 0 ? 4 : 0
            delegate: Item {
                required property int index
                clip: true
                width: paneEdge.r; height: paneEdge.r
                x: index % 2 ? paneEdge.width - paneEdge.r : 0
                y: index < 2 ? 0 : paneEdge.height - paneEdge.r
                Rectangle {
                    width: 2 * paneEdge.r; height: width; radius: paneEdge.r
                    x: index % 2 ? -paneEdge.r : 0
                    y: index < 2 ? 0 : -paneEdge.r
                    color: "transparent"
                    border.width: paneEdge.ew
                    border.color: (index < 2 ? paneEdge.e[0] : paneEdge.e[3]) || "transparent"
                }
            }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: paneEdge.ew
            radius: Math.max(0, paneEdge.r - paneEdge.ew)
            color: "transparent"
            border.width: 1; border.color: backdrop.t.panePolish || "transparent"
        }
    }
}
