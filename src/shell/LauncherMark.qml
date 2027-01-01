import QtQuick
import Zirah.Ui

// The start button's icon: E, Zirah's round steel shield (0.9.7, the user's
// "E with F"; before it the steel badge, a plain shield, and the door tile of
// 8 Dec), made for small sizes as branding/mark.py's zirah-mark-small.svg.
// Redrawn for 0.9.14 (the user, 1 Jan 2027: "3 Bigger bold E"): the 0.9.7
// one had lost E's gold and sank into dark bars. Fewer, thicker parts: a dark
// keyline outside a light steel rim, so one edge holds on a light bar and the
// other on a dark one; a dark line round a bright blue field; four wide white
// rays; E's four gilt bosses back as studs round a big gilt boss. Always
// Zirah's colours, in every look, on a light bar or a dark one. It never
// shines (the user, 22 Dec: "Never shine there").
// Its BarButton draws the hover and pressed looks, so the shield stays as it
// is. The rays turn a quarter of a turn round the boss as the launcher opens,
// with a little overshoot; the four come round every quarter, so they end
// where they started. While a package is dragged over the button the side
// rays swing down into a down arrow's head, the top one becomes its shaft and
// the boss goes in; the studs stay: the drop installs it.
// Mono draws it pixel by pixel from maps laid out for each size the bar uses
// (20 for pictures, 24, 26, 30): an ink keyline, a paper rim, the ink field,
// paper rays, studs and boss; hovered or held the other way round; over a
// package the arrow alone. Mono doesn't turn or fold.
Item {
    id: mark
    property int size: 26
    property bool hovered: false
    property bool held: false          // pressed look: the launcher is open, or a package is over it
    property bool open: false          // turns the rays when it becomes true
    property bool dropping: false
    property var tOverride: null       // previews: draw with these theme tokens instead of the current theme's
    readonly property var t: tOverride || Theme.t
    readonly property bool mono: t.style === "mono"
    width: size; height: size

    // ---- the shield (branding/mark.py's e_small) in 100-unit space ----
    readonly property real keyR: 50
    readonly property real rimR: 46
    readonly property real lineR: 38.5
    readonly property real fieldR: 36.5
    readonly property real rayR: 33
    readonly property real rayHalf: 8
    readonly property real studAt: 15.5     // the studs, 21.9 from the middle on the diagonals
    readonly property real studR: 7.2
    readonly property real bossR: 12.5

    // 0: the four rays; 1: the down arrow
    property real fold: dropping ? 1 : 0
    Behavior on fold { enabled: !Theme.reduceMotion && !mark.mono; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

    function disc(ctx, r) { ctx.beginPath(); ctx.arc(50, 50, r, 0, 2 * Math.PI) }
    // gilt, lit from the top left (mark.py's sgold)
    function gilt(ctx, x, y, r) {
        const g = ctx.createRadialGradient(x - 0.3 * r, y - 0.38 * r, 0, x - 0.3 * r, y - 0.38 * r, 1.5 * r)
        g.addColorStop(0, "#FFF9DC"); g.addColorStop(0.3, "#FFD766"); g.addColorStop(0.75, "#D9A030"); g.addColorStop(1, "#94621A")
        ctx.beginPath(); ctx.arc(x, y, r, 0, 2 * Math.PI)
        ctx.fillStyle = g; ctx.fill()
        ctx.strokeStyle = Qt.rgba(40 / 255, 26 / 255, 6 / 255, 0.75); ctx.stroke()
    }
    // A ray from its base (base from the middle, on the far side) to its tip,
    // turned deg from straight up: two facets along its spine, the lit one white
    function ray(ctx, deg, tip, half, base) {
        if (tip <= 0.5) return
        const a = deg * Math.PI / 180, c = Math.cos(a), s = Math.sin(a)
        const tx = 50 + tip * s, ty = 50 - tip * c, bx = 50 - base * s, by = 50 + base * c
        ctx.beginPath(); ctx.moveTo(tx, ty); ctx.lineTo(bx - half * c, by - half * s); ctx.lineTo(bx, by); ctx.closePath()
        ctx.fillStyle = "#FFFFFF"; ctx.fill()
        ctx.beginPath(); ctx.moveTo(tx, ty); ctx.lineTo(bx, by); ctx.lineTo(bx + half * c, by + half * s); ctx.closePath()
        ctx.fillStyle = "#D9E2EE"; ctx.fill()
    }

    // ---- Mono's pixels: '#' ink, 'o' paper, '.' nothing ----
    readonly property var maps: ({
        "20": [
            ".......######.......",
            ".....##oooooo##.....",
            "...##oooooooooo##...",
            "..##ooo######ooo##..",
            "..#ooo########ooo#..",
            ".#ooo####oo####ooo#.",
            ".#oo##oo#oo#oo##oo#.",
            "#oo###oo#oo#oo###oo#",
            "#oo#####oooo#####oo#",
            "#oo##oooooooooo##oo#",
            "#oo##oooooooooo##oo#",
            "#oo#####oooo#####oo#",
            "#oo###oo#oo#oo###oo#",
            ".#oo##oo#oo#oo##oo#.",
            ".#ooo####oo####ooo#.",
            "..#ooo########ooo#..",
            "..##ooo######ooo##..",
            "...##oooooooooo##...",
            ".....##oooooo##.....",
            ".......######......."
        ],
        "20-arrow": [
            ".......######.......",
            ".....##oooooo##.....",
            "...##oooooooooo##...",
            "..##ooo######ooo##..",
            "..#ooo###oo###ooo#..",
            ".#ooo####oo####ooo#.",
            ".#oo#####oo#####oo#.",
            "#oo######oo######oo#",
            "#oo######oo######oo#",
            "#oo######oo######oo#",
            "#oo######oo######oo#",
            "#oo######oo######oo#",
            "#oo###oooooooo###oo#",
            ".#oo###oooooo###oo#.",
            ".#ooo###oooo###ooo#.",
            "..#ooo###oo###ooo#..",
            "..##ooo######ooo##..",
            "...##oooooooooo##...",
            ".....##oooooo##.....",
            ".......######......."
        ],
        "24": [
            ".........######.........",
            "......###oooooo###......",
            ".....#oooooooooooo#.....",
            "....#oooo######oooo#....",
            "...#ooo##########ooo#...",
            "..#ooo############ooo#..",
            ".#ooo##oo##oo##oo##ooo#.",
            ".#oo##oooo#oo#oooo##oo#.",
            ".#oo##oooo#oo#oooo##oo#.",
            "#oo####oo##oo##oo####oo#",
            "#oo#######oooo#######oo#",
            "#oo###oooooooooooo###oo#",
            "#oo###oooooooooooo###oo#",
            "#oo#######oooo#######oo#",
            "#oo####oo##oo##oo####oo#",
            ".#oo##oooo#oo#oooo##oo#.",
            ".#oo##oooo#oo#oooo##oo#.",
            ".#ooo##oo##oo##oo##ooo#.",
            "..#ooo############ooo#..",
            "...#ooo##########ooo#...",
            "....#oooo######oooo#....",
            ".....#oooooooooooo#.....",
            "......###oooooo###......",
            ".........######........."
        ],
        "24-arrow": [
            ".........######.........",
            "......###oooooo###......",
            ".....#oooooooooooo#.....",
            "....#oooo######oooo#....",
            "...#ooo####oo####ooo#...",
            "..#ooo#####oo#####ooo#..",
            ".#ooo######oo######ooo#.",
            ".#oo#######oo#######oo#.",
            ".#oo#######oo#######oo#.",
            "#oo########oo########oo#",
            "#oo########oo########oo#",
            "#oo########oo########oo#",
            "#oo########oo########oo#",
            "#oo########oo########oo#",
            "#oo########oo########oo#",
            ".#oo#######oo#######oo#.",
            ".#oo####oooooooo####oo#.",
            ".#ooo####oooooo####ooo#.",
            "..#ooo####oooo####ooo#..",
            "...#ooo####oo####ooo#...",
            "....#oooo######oooo#....",
            ".....#oooooooooooo#.....",
            "......###oooooo###......",
            ".........######........."
        ],
        "26": [
            ".........########.........",
            ".......###oooooo###.......",
            ".....##oooooooooooo##.....",
            "....##oooo######oooo##....",
            "...##ooo##########ooo##...",
            "..##oo##############oo##..",
            "..#oo################oo#..",
            ".#ooo###oo##oo##oo###ooo#.",
            ".#oo###oooo#oo#oooo###oo#.",
            "##oo###oooo#oo#oooo###oo##",
            "#oo#####oo##oo##oo#####oo#",
            "#oo########oooo########oo#",
            "#oo####oooooooooooo####oo#",
            "#oo####oooooooooooo####oo#",
            "#oo########oooo########oo#",
            "#oo#####oo##oo##oo#####oo#",
            "##oo###oooo#oo#oooo###oo##",
            ".#oo###oooo#oo#oooo###oo#.",
            ".#ooo###oo##oo##oo###ooo#.",
            "..#oo################oo#..",
            "..##oo##############oo##..",
            "...##ooo##########ooo##...",
            "....##oooo######oooo##....",
            ".....##oooooooooooo##.....",
            ".......###oooooo###.......",
            ".........########........."
        ],
        "26-arrow": [
            ".........########.........",
            ".......###oooooo###.......",
            ".....##oooooooooooo##.....",
            "....##oooo######oooo##....",
            "...##ooo####oo####ooo##...",
            "..##oo######oo######oo##..",
            "..#oo#######oo#######oo#..",
            ".#ooo#######oo#######ooo#.",
            ".#oo########oo########oo#.",
            "##oo########oo########oo##",
            "#oo#########oo#########oo#",
            "#oo#########oo#########oo#",
            "#oo#########oo#########oo#",
            "#oo#########oo#########oo#",
            "#oo#########oo#########oo#",
            "#oo#########oo#########oo#",
            "##oo########oo########oo##",
            ".#oo####oooooooooo####oo#.",
            ".#ooo####oooooooo####ooo#.",
            "..#oo#####oooooo#####oo#..",
            "..##oo#####oooo#####oo##..",
            "...##ooo####oo####ooo##...",
            "....##oooo######oooo##....",
            ".....##oooooooooooo##.....",
            ".......###oooooo###.......",
            ".........########........."
        ],
        "30": [
            "...........########...........",
            "........###oooooooo###........",
            ".......##oooooooooooo##.......",
            ".....##ooooo######ooooo##.....",
            "....##ooo############ooo##....",
            "...##ooo##############ooo##...",
            "...#ooo################ooo#...",
            "..#ooo##################ooo#..",
            ".##oo#####o###oo###o#####oo##.",
            ".#oo#####ooo##oo##ooo#####oo#.",
            ".#oo####ooooo#oo#ooooo####oo#.",
            "#ooo#####ooo##oo##ooo#####ooo#",
            "#oo#######o##oooo##o#######oo#",
            "#oo#########oooooo#########oo#",
            "#oo#####oooooooooooooo#####oo#",
            "#oo#####oooooooooooooo#####oo#",
            "#oo#########oooooo#########oo#",
            "#oo#######o##oooo##o#######oo#",
            "#ooo#####ooo##oo##ooo#####ooo#",
            ".#oo####ooooo#oo#ooooo####oo#.",
            ".#oo#####ooo##oo##ooo#####oo#.",
            ".##oo#####o###oo###o#####oo##.",
            "..#ooo##################ooo#..",
            "...#ooo################ooo#...",
            "...##ooo##############ooo##...",
            "....##ooo############ooo##....",
            ".....##ooooo######ooooo##.....",
            ".......##oooooooooooo##.......",
            "........###oooooooo###........",
            "...........########..........."
        ],
        "30-arrow": [
            "...........########...........",
            "........###oooooooo###........",
            ".......##oooooooooooo##.......",
            ".....##ooooo######ooooo##.....",
            "....##ooo#####oo#####ooo##....",
            "...##ooo######oo######ooo##...",
            "...#ooo#######oo#######ooo#...",
            "..#ooo########oo########ooo#..",
            ".##oo#########oo#########oo##.",
            ".#oo##########oo##########oo#.",
            ".#oo##########oo##########oo#.",
            "#ooo##########oo##########ooo#",
            "#oo###########oo###########oo#",
            "#oo###########oo###########oo#",
            "#oo###########oo###########oo#",
            "#oo###########oo###########oo#",
            "#oo###########oo###########oo#",
            "#oo###########oo###########oo#",
            "#ooo##########oo##########ooo#",
            ".#oo##########oo##########oo#.",
            ".#oo##########oo##########oo#.",
            ".##oo#####oooooooooo#####oo##.",
            "..#ooo#####oooooooo#####ooo#..",
            "...#ooo#####oooooo#####ooo#...",
            "...##ooo#####oooo#####ooo##...",
            "....##ooo#####oo#####ooo##....",
            ".....##ooooo######ooooo##.....",
            ".......##oooooooooooo##.......",
            "........###oooooooo###........",
            "...........########..........."
        ]
    })

    // The keyline, the rim, the dark line and the blue field (and, in Mono, the whole icon)
    Canvas {
        id: base
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (mark.mono) {
                // the biggest map that fits, one cell a pixel, in the middle
                const n = mark.size >= 30 ? 30 : mark.size >= 26 ? 26 : mark.size >= 24 ? 24 : 20
                const rows = mark.maps[n + (mark.dropping ? "-arrow" : "")]
                const k = Math.max(1, Math.floor(width / n)), o = Math.round((width - n * k) / 2)
                const inv = mark.hovered || mark.held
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
                        ctx.fillRect(o + x * k, o + y * k, k, k)
                    }
                }
                return
            }
            ctx.scale(width / 100, height / 100)
            mark.disc(ctx, mark.keyR); ctx.fillStyle = Qt.rgba(16 / 255, 20 / 255, 28 / 255, 0.92); ctx.fill()
            const rim = ctx.createLinearGradient(12, 6, 80, 96)
            rim.addColorStop(0, "#F8FAFC"); rim.addColorStop(0.5, "#D2D9E2"); rim.addColorStop(1, "#A7B2C0")
            mark.disc(ctx, mark.rimR); ctx.fillStyle = rim; ctx.fill()
            mark.disc(ctx, mark.lineR); ctx.fillStyle = "#0C1E52"; ctx.fill()
            // the field glows from a little above the middle (mark.py's sblu)
            const blue = ctx.createRadialGradient(45, 42, 0, 45, 42, 40)
            blue.addColorStop(0, "#9CCBFF"); blue.addColorStop(0.3, "#4F93FB"); blue.addColorStop(0.7, "#2563EB"); blue.addColorStop(1, "#1C4AC0")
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
            const f = mark.fold, R = mark.rayR, h = mark.rayHalf
            if (f >= 1) {
                // the arrow: a shaft and a head, the right half in the shade
                ctx.beginPath()
                ctx.moveTo(44.5, 17); ctx.lineTo(55.5, 17); ctx.lineTo(55.5, 47); ctx.lineTo(66.5, 47)
                ctx.lineTo(50, 70); ctx.lineTo(33.5, 47); ctx.lineTo(44.5, 47)
                ctx.closePath()
                ctx.fillStyle = "#FFFFFF"; ctx.fill()
                ctx.beginPath()
                ctx.moveTo(50, 17); ctx.lineTo(55.5, 17); ctx.lineTo(55.5, 47); ctx.lineTo(66.5, 47); ctx.lineTo(50, 70)
                ctx.closePath()
                ctx.fillStyle = "#D9E2EE"; ctx.fill()
                return
            }
            if (f <= 0) {
                for (const d of [0, 90, 180, 270]) mark.ray(ctx, d, R, h, 0)
                return
            }
            // on the way: the top ray narrows into the shaft, the side ones swing
            // down into the head, the bottom one goes in
            mark.ray(ctx, 0, R, h - 3 * f, 0)
            mark.ray(ctx, 90 + 45 * f, R - 7 * f, h, 0)
            mark.ray(ctx, 270 - 45 * f, R - 7 * f, h, 0)
            mark.ray(ctx, 180, R * (1 - f), h * (1 - f), 0)
        }
    }

    // The four studs and the centre boss (it goes in as the rays fold)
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
            ctx.lineWidth = 1.8
            for (const [dx, dy] of [[-1, -1], [1, -1], [-1, 1], [1, 1]])
                mark.gilt(ctx, 50 + dx * mark.studAt, 50 + dy * mark.studAt, mark.studR)
            const b = mark.bossR * (1 - mark.fold)
            if (b > 0.5) { ctx.lineWidth = 2; mark.gilt(ctx, 50, 50, b) }
        }
    }

    // A quarter of a turn with a little overshoot, then back to 0 (the same
    // picture, drawn without resampling)
    SequentialAnimation {
        id: spin
        NumberAnimation { target: turn; property: "angle"; from: 0; to: 90; duration: 420; easing.type: Easing.OutBack; easing.overshoot: 1.3 }
        ScriptAction { script: turn.angle = 0 }
    }
    onOpenChanged: if (open && !mono && !Theme.reduceMotion && !dropping) spin.restart()

    function repaint() { base.requestPaint(); rays.requestPaint(); top.requestPaint() }
    onTChanged: repaint()
    onHoveredChanged: if (mono) base.requestPaint()
    onHeldChanged: if (mono) base.requestPaint()
    onDroppingChanged: { spin.stop(); turn.angle = 0; if (mono) base.requestPaint() }
    onFoldChanged: { rays.requestPaint(); top.requestPaint() }
    onSizeChanged: repaint()
}
