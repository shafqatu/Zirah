import QtQuick
import Zirah.Ui

// The start button's icon: E, Zirah's round steel shield (0.9.7, the user's
// "E with F"; before it the steel badge, a plain shield, and the door tile of
// 8 Dec), made for small sizes as branding/mark.py's zirah-mark-small.svg: a
// light steel rim, a dark ring, the blue field with eight wide steel rays and
// a steel centre boss. Always Zirah's colours, in every look, on a light bar
// or a dark one. It never shines (the user, 22 Dec: "Never shine there").
// It draws its own hover and pressed looks, so its BarButton is quiet: a
// little lighter on hover, darker while held. The rays turn an eighth of a
// turn round the boss as the launcher opens, with a little overshoot; there
// are eight, so they end where they started. While a package is dragged over
// the button the rays fold into a down arrow: the drop installs it.
// Mono draws it pixel by pixel from maps laid by hand (20 and 24 px): a black
// disc, a white ring inside the rim, white rays and boss; hovered or held the
// other way round. Mono doesn't turn.
Item {
    id: mark
    property int size: 20
    property bool hovered: false
    property bool held: false          // pressed look: the launcher is open, or a package is over it
    property bool open: false          // turns the rays when it becomes true
    property bool dropping: false
    property var tOverride: null       // previews: draw with these theme tokens instead of the current theme's
    readonly property var t: tOverride || Theme.t
    readonly property bool mono: t.style === "mono"
    width: size; height: size

    // ---- the shield (branding/mark.py's e_small) in 100-unit space ----
    readonly property real fieldR: 35
    readonly property real ringR: 40.5
    readonly property real tipR: 32
    readonly property real rayHalf: 5.6
    readonly property real bossR: 9.5

    function steel(ctx, x0, y0, x1, y1) {
        const g = ctx.createLinearGradient(x0, y0, x1, y1)
        g.addColorStop(0, "#EEF2F6"); g.addColorStop(0.45, "#A7B3C2"); g.addColorStop(1, "#5B6676")
        return g
    }
    function disc(ctx, r) { ctx.beginPath(); ctx.arc(50, 50, r, 0, 2 * Math.PI) }

    // ---- Mono's pixels: '#' ink, 'o' paper, '.' nothing ----
    readonly property var maps: ({
        "20": [
            ".......######.......",
            ".....##########.....",
            "...####oooooo####...",
            "..###oo######oo###..",
            "..##o####oo####o##..",
            ".##o#####oo#####o##.",
            ".##o##o##oo##o##o##.",
            "##o####o#oo#o####o##",
            "##o#####oooo#####o##",
            "##o#ooooo##ooooo#o##",
            "##o#ooooo##ooooo#o##",
            "##o#####oooo#####o##",
            "##o####o#oo#o####o##",
            ".##o##o##oo##o##o##.",
            ".##o#####oo#####o##.",
            "..##o####oo####o##..",
            "..###oo######oo###..",
            "...####oooooo####...",
            ".....##########.....",
            ".......######......."
        ],
        "20-arrow": [
            ".......######.......",
            ".....##########.....",
            "...####oooooo####...",
            "..###oo######oo###..",
            "..##o####oo####o##..",
            ".##o#####oo#####o##.",
            ".##o#####oo#####o##.",
            "##o######oo######o##",
            "##o######oo######o##",
            "##o######oo######o##",
            "##o######oo######o##",
            "##o###oooooooo###o##",
            "##o####oooooo####o##",
            ".##o####oooo####o##.",
            ".##o#####oo#####o##.",
            "..##o##########o##..",
            "..###oo######oo###..",
            "...####oooooo####...",
            ".....##########.....",
            ".......######......."
        ],
        "24": [
            "........########........",
            "......############......",
            "....#####oooooo#####....",
            "...####oo######oo####...",
            "..###oo####oo####oo###..",
            "..##o######oo######o##..",
            ".###o######oo######o###.",
            ".##o###o###oo###o###o##.",
            "###o####o##oo##o####o###",
            "##o######o#oo#o######o##",
            "##o#######oooo#######o##",
            "##o#ooooooo##ooooooo#o##",
            "##o#ooooooo##ooooooo#o##",
            "##o#######oooo#######o##",
            "##o######o#oo#o######o##",
            "###o####o##oo##o####o###",
            ".##o###o###oo###o###o##.",
            ".###o######oo######o###.",
            "..##o######oo######o##..",
            "..###oo####oo####oo###..",
            "...####oo######oo####...",
            "....#####oooooo#####....",
            "......############......",
            "........########........"
        ],
        "24-arrow": [
            "........########........",
            "......############......",
            "....#####oooooo#####....",
            "...####oo######oo####...",
            "..###oo####oo####oo###..",
            "..##o######oo######o##..",
            ".###o######oo######o###.",
            ".##o#######oo#######o##.",
            "###o#######oo#######o###",
            "##o########oo########o##",
            "##o########oo########o##",
            "##o########oo########o##",
            "##o########oo########o##",
            "##o#####oooooooo#####o##",
            "##o######oooooo######o##",
            "###o######oooo######o###",
            ".##o#######oo#######o##.",
            ".###o##############o###.",
            "..##o##############o##..",
            "..###oo##########oo###..",
            "...####oo######oo####...",
            "....#####oooooo#####....",
            "......############......",
            "........########........"
        ]
    })

    // The rim, the dark ring and the blue field (and, in Mono, the whole icon)
    Canvas {
        id: base
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (mark.mono) {
                const n = mark.size >= 22 ? 24 : 20
                const rows = mark.maps[n + (mark.dropping ? "-arrow" : "")]
                const k = width / n, inv = mark.hovered || mark.held
                const ink = mark.t.barText, paper = mark.t.barSolid
                const at = (x, y) => (y < 0 || y >= n || x < 0 || x >= n) ? "." : rows[y][x]
                for (let y = 0; y < n; y++) {
                    for (let x = 0; x < n; x++) {
                        const c = rows[y][x]
                        if (c === ".") continue
                        if (inv) {
                            // the other way round, with the disc's edge in ink so it holds on white
                            const edge = at(x - 1, y) === "." || at(x + 1, y) === "." || at(x, y - 1) === "." || at(x, y + 1) === "."
                            ctx.fillStyle = (c === "o" || edge) ? ink : paper
                        } else {
                            ctx.fillStyle = c === "o" ? paper : ink
                        }
                        ctx.fillRect(x * k, y * k, k, k)
                    }
                }
                return
            }
            ctx.scale(width / 100, height / 100)
            mark.disc(ctx, 48); ctx.fillStyle = mark.steel(ctx, 2, 2, 98, 98); ctx.fill()
            const gun = ctx.createLinearGradient(9.5, 9.5, 90.5, 90.5)
            gun.addColorStop(0, "#C9D2DE"); gun.addColorStop(0.35, "#7C8899"); gun.addColorStop(0.7, "#4A5361"); gun.addColorStop(1, "#262C36")
            mark.disc(ctx, mark.ringR); ctx.fillStyle = gun; ctx.fill()
            const blue = ctx.createRadialGradient(41.6, 37.4, 0, 41.6, 37.4, 56)
            blue.addColorStop(0, "#7DB4FF"); blue.addColorStop(0.55, "#2F6FE8"); blue.addColorStop(1, "#173A9A")
            mark.disc(ctx, mark.fieldR); ctx.fillStyle = blue; ctx.fill()
        }
    }

    // The rays (or the arrow), on their own so they can turn about the middle
    Canvas {
        id: rays
        anchors.fill: parent
        visible: !mark.mono
        transform: Rotation { id: turn; origin.x: mark.width / 2; origin.y: mark.height / 2 }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (mark.mono) return
            ctx.scale(width / 100, height / 100)
            ctx.fillStyle = "#F4F7FB"
            ctx.beginPath()
            if (mark.dropping) {
                ctx.moveTo(45.3, 25); ctx.lineTo(54.7, 25); ctx.lineTo(54.7, 49); ctx.lineTo(64, 49)
                ctx.lineTo(50, 70); ctx.lineTo(36, 49); ctx.lineTo(45.3, 49)
            } else {
                for (let k = 0; k < 8; k++) {
                    const a = k * Math.PI / 4, c = Math.cos(a), s = Math.sin(a)
                    ctx.moveTo(50 + mark.tipR * s, 50 - mark.tipR * c)
                    ctx.lineTo(50 + mark.rayHalf * c, 50 + mark.rayHalf * s)
                    ctx.lineTo(50 - mark.rayHalf * c, 50 - mark.rayHalf * s)
                    ctx.closePath()
                }
            }
            ctx.closePath()
            ctx.fill()
        }
    }

    // The centre boss, the hover and pressed looks, and the edge
    Canvas {
        id: top
        anchors.fill: parent
        visible: !mark.mono
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (mark.mono) return
            ctx.scale(width / 100, height / 100)
            if (!mark.dropping) {
                const b = mark.bossR
                mark.disc(ctx, b); ctx.fillStyle = mark.steel(ctx, 50 - b, 50 - b, 50 + b, 50 + b); ctx.fill()
                ctx.lineWidth = 1.6; ctx.strokeStyle = Qt.rgba(27 / 255, 32 / 255, 41 / 255, 0.55); ctx.stroke()
            }
            // Hovered a little lighter, held a little darker (the whole shield)
            if (mark.hovered || mark.held) {
                mark.disc(ctx, 48)
                ctx.fillStyle = mark.held ? Qt.rgba(0, 0, 0, 0.2) : Qt.rgba(1, 1, 1, 0.16)
                ctx.fill()
            }
            // Its edge: dark on a light bar, a faint light line on a dark one
            mark.disc(ctx, 46.7)
            ctx.lineWidth = 2.8
            ctx.strokeStyle = mark.t.dark ? Qt.rgba(1, 1, 1, 0.32) : Qt.rgba(27 / 255, 32 / 255, 41 / 255, 0.6)
            ctx.stroke()
        }
    }

    // An eighth of a turn with a little overshoot, then back to 0 (the same
    // picture, drawn without resampling)
    SequentialAnimation {
        id: spin
        NumberAnimation { target: turn; property: "angle"; from: 0; to: 45; duration: 380; easing.type: Easing.OutBack; easing.overshoot: 1.6 }
        ScriptAction { script: turn.angle = 0 }
    }
    onOpenChanged: if (open && !mono && !Theme.reduceMotion && !dropping) spin.restart()

    function repaint() { base.requestPaint(); rays.requestPaint(); top.requestPaint() }
    onTChanged: repaint()
    onHoveredChanged: { base.requestPaint(); top.requestPaint() }
    onHeldChanged: { base.requestPaint(); top.requestPaint() }
    onDroppingChanged: { spin.stop(); turn.angle = 0; repaint() }
    onSizeChanged: repaint()
}
