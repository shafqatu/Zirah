import QtQuick
import Zirah.Ui

// The start button's icon: the Zirah shield (21 Dec 2026, the user: "Yes,
// plain shield"; until then the door as a rounded accent tile, option A of
// 8 Dec 2026) in the accent with the vault handle in white, drawn in each
// theme's own way: glassy with a gradient (Frosted, Glass, Gel), a Motif
// bevel (Unix Classic), a Platinum outline (Gray Classic), pixel by pixel
// (Mono). On a dark bar the classic edges turn light so the shield's outline
// doesn't vanish. It draws its own hover and pressed looks, so its BarButton
// is quiet: lighter on hover, darker (or sunken, in the classic themes) while
// held. The handle turns a third of a turn as the launcher opens; it has
// three knobs, so it ends looking as it started. While a package is dragged
// over the button the handle becomes a down arrow: the drop installs it.
// Mono is drawn pixel by pixel, without smoothing, and doesn't turn.
Item {
    id: mark
    property int size: 18
    property bool hovered: false
    property bool held: false          // pressed look: the launcher is open, or a package is over it
    property bool open: false          // turns the handle when it becomes true
    property bool dropping: false
    property var tOverride: null       // previews: draw with these theme tokens instead of the current theme's
    readonly property var t: tOverride || Theme.t
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    width: size; height: size

    readonly property bool glassy: style === "frosted" || style === "glass" || style === "gel"
    // The tile's colour. A light accent (the night themes, a pale Frosted
    // accent) is made deeper so the white handle keeps its contrast: at the
    // same hue and saturation in the glassy themes (darkening alone turns it
    // grey), plainly darker in the classic ones.
    readonly property color fill: {
        const a = Qt.color(t.accent)
        if (a.hslLightness <= 0.6) return a
        return glassy ? Qt.hsla(Math.max(0, a.hslHue), a.hslSaturation, 0.46, 1) : Qt.darker(a, 1.45)
    }
    function mix(a, b, f) { return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    // Top and bottom of the glassy tiles: Glass and Gel use their primary
    // button's gradient (Gel's from a little way down, as its pale top would
    // hide the handle), Frosted (which takes any accent) one made from it
    readonly property var grad: style === "gel" && t.pBg !== t.pBg2 ? [mix(Qt.color(t.pBg), Qt.color(t.pBg2), 0.4), Qt.color(t.pBg2)]
                                : style === "glass" && t.pBg !== t.pBg2 ? [Qt.color(t.pBg), Qt.color(t.pBg2)]
                                : [Qt.lighter(fill, 1.2), Qt.darker(fill, t.dark ? 1.6 : 1.2)]

    // The handle (or the arrow), in 18-unit space: strokes [x1, y1, x2, y2, width],
    // dots [x, y, r] and holes [x, y, r] (the hub's hole shows the shield)
    readonly property real hubX: 9
    readonly property real hubY: 8.5
    function geometry(arrow) {
        if (arrow)
            return { segs: [[9, 3.8, 9, 10.6, 1.7], [5.9, 7.7, 9, 10.7, 1.7], [12.1, 7.7, 9, 10.7, 1.7], [5.8, 13.2, 12.2, 13.2, 1.5]],
                     dots: [], holes: [] }
        const segs = [], dots = []
        for (const deg of [-90, 30, 150]) {
            const a = deg * Math.PI / 180, x = hubX + 4.4 * Math.cos(a), y = hubY + 4.4 * Math.sin(a)
            segs.push([hubX, hubY, x, y, 1.55])
            dots.push([x, y, 1.4])
        }
        dots.push([hubX, hubY, 1.75])
        return { segs: segs, dots: dots, holes: [[hubX, hubY, 0.7]] }
    }
    // The shield (branding/mark.py's outline) in 18-unit space, s times its
    // size about its middle: a path for the canvas, and a polygon for Mono
    readonly property var outline: [[9, 0.4], [16.6, 2.4], [16.6, 8.15], [16.6, 12.78, 13.2, 15.8, 9, 17.6],
                                    [4.8, 15.8, 1.4, 12.78, 1.4, 8.15], [1.4, 2.4]]
    function sp(v, s) { return 9 + (v - 9) * s }
    function shieldPath(ctx, s) {
        const o = outline
        ctx.beginPath()
        ctx.moveTo(sp(o[0][0], s), sp(o[0][1], s))
        for (let i = 1; i < o.length; i++) {
            const p = o[i]
            if (p.length === 6) ctx.bezierCurveTo(sp(p[0], s), sp(p[1], s), sp(p[2], s), sp(p[3], s), sp(p[4], s), sp(p[5], s))
            else ctx.lineTo(sp(p[0], s), sp(p[1], s))
        }
        ctx.closePath()
    }
    // The left and top edges (light in a bevel), and the right side and the
    // point (dark), as open paths
    function upperLeft(ctx, s) {
        ctx.beginPath(); ctx.moveTo(sp(1.4, s), sp(10.5, s)); ctx.lineTo(sp(1.4, s), sp(2.4, s)); ctx.lineTo(sp(9, s), sp(0.4, s))
    }
    function lowerRight(ctx, s) {
        ctx.beginPath(); ctx.moveTo(sp(9, s), sp(0.4, s)); ctx.lineTo(sp(16.6, s), sp(2.4, s)); ctx.lineTo(sp(16.6, s), sp(8.15, s))
        ctx.bezierCurveTo(sp(16.6, s), sp(12.78, s), sp(13.2, s), sp(15.8, s), sp(9, s), sp(17.6, s))
        ctx.bezierCurveTo(sp(4.8, s), sp(15.8, s), sp(1.4, s), sp(12.78, s), sp(1.4, s), sp(10.5, s))
    }
    readonly property var polygon: {
        const pts = [], o = outline
        let cur = o[0]
        pts.push(cur)
        for (let i = 1; i < o.length; i++) {
            const p = o[i]
            if (p.length === 6) {
                for (let k = 1; k <= 12; k++) {
                    const u = k / 12, v = 1 - u
                    pts.push([v * v * v * cur[0] + 3 * v * v * u * p[0] + 3 * v * u * u * p[2] + u * u * u * p[4],
                              v * v * v * cur[1] + 3 * v * v * u * p[1] + 3 * v * u * u * p[3] + u * u * u * p[5]])
                }
                cur = [p[4], p[5]]
            } else { pts.push(p); cur = p }
        }
        return pts
    }
    function inShield(x, y) {
        const p = polygon
        let c = false
        for (let i = 0, j = p.length - 1; i < p.length; j = i++)
            if ((p[i][1] > y) !== (p[j][1] > y) && x < (p[j][0] - p[i][0]) * (y - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0]) c = !c
        return c
    }
    function inside(g, x, y) {
        for (const h of g.holes) if (Math.hypot(x - h[0], y - h[1]) <= h[2]) return false
        for (const d of g.dots) if (Math.hypot(x - d[0], y - d[1]) <= d[2]) return true
        for (const s of g.segs) {
            const dx = s[2] - s[0], dy = s[3] - s[1]
            const u = Math.max(0, Math.min(1, ((x - s[0]) * dx + (y - s[1]) * dy) / (dx * dx + dy * dy)))
            if (Math.hypot(x - s[0] - u * dx, y - s[1] - u * dy) <= s[4] / 2) return true
        }
        return false
    }
    function drawShape(ctx, g, col) {
        ctx.strokeStyle = col; ctx.fillStyle = col; ctx.lineCap = "round"
        for (const s of g.segs) { ctx.lineWidth = s[4]; ctx.beginPath(); ctx.moveTo(s[0], s[1]); ctx.lineTo(s[2], s[3]); ctx.stroke() }
        for (const d of g.dots) { ctx.beginPath(); ctx.arc(d[0], d[1], d[2], 0, 2 * Math.PI); ctx.fill() }
    }

    // The tile (and, in Mono, the whole icon)
    Canvas {
        id: tile
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const n = Math.round(width), k = width / 18, st = mark.style
            if (mark.mono) {
                // Pixel by pixel: a black shield with a white handle; hovered
                // or held, a white shield with a black edge and handle
                const g = mark.geometry(mark.dropping), inv = mark.hovered || mark.held
                const dark = mark.t.barText, light = mark.t.barSolid
                for (let py = 0; py < n; py++) {
                    for (let px = 0; px < n; px++) {
                        const x = (px + 0.5) / k, y = (py + 0.5) / k
                        if (!mark.inShield(x, y)) continue
                        const edge = !mark.inShield(x - 1 / k, y) || !mark.inShield(x + 1 / k, y) || !mark.inShield(x, y - 1 / k) || !mark.inShield(x, y + 1 / k)
                        const on = mark.inside(g, x, y)
                        ctx.fillStyle = inv ? (on || edge ? dark : light) : (on ? light : dark)
                        ctx.fillRect(px, py, 1, 1)
                    }
                }
                return
            }
            const f = mark.held ? Qt.darker(mark.fill, 1.18) : mark.hovered ? Qt.lighter(mark.fill, 1.12) : mark.fill
            ctx.scale(k, k)
            const px1 = 1 / k                       // one pixel, in 18-unit space
            ctx.lineJoin = "round"
            if (st === "unix") {
                // Motif: a bevel round the shield, raised, sunken while held,
                // inside a thin edge (light on a dark bar)
                const lt = Qt.lighter(mark.fill, 1.45), dk = Qt.darker(mark.fill, 2.0)
                mark.shieldPath(ctx, 1); ctx.fillStyle = f; ctx.fill()
                ctx.lineWidth = 1.2 * px1
                mark.upperLeft(ctx, 0.88); ctx.strokeStyle = mark.held ? dk : lt; ctx.stroke()
                mark.lowerRight(ctx, 0.88); ctx.strokeStyle = mark.held ? lt : dk; ctx.stroke()
                mark.shieldPath(ctx, 1); ctx.lineWidth = px1
                ctx.strokeStyle = mark.t.dark ? Qt.rgba(1, 1, 1, 0.6) : mark.t.barBorder; ctx.stroke()
                return
            }
            if (st === "gray") {
                // Platinum: an outline (black, or light on a dark bar), a light
                // inner edge along the top and left (dark while held)
                mark.shieldPath(ctx, 1); ctx.fillStyle = f; ctx.fill()
                ctx.lineWidth = px1; ctx.strokeStyle = mark.t.dark ? Qt.rgba(1, 1, 1, 0.72) : "#000000"; ctx.stroke()
                mark.upperLeft(ctx, 0.84); ctx.lineWidth = px1
                ctx.strokeStyle = mark.held ? Qt.darker(mark.fill, 1.6) : Qt.lighter(mark.fill, 1.4); ctx.stroke()
                return
            }
            // Frosted, Glass, Gel: a gradient shield with an edge and a highlight
            const g = ctx.createLinearGradient(0, 0, 0, 18)
            g.addColorStop(0, mark.grad[0])
            g.addColorStop(1, mark.grad[1])
            mark.shieldPath(ctx, 0.97)
            ctx.fillStyle = g; ctx.fill()
            if (mark.hovered || mark.held) {
                ctx.fillStyle = mark.held ? Qt.rgba(0, 0, 0, 0.18) : Qt.rgba(1, 1, 1, 0.16)
                ctx.fill()
            }
            ctx.lineWidth = st === "gel" ? 0.9 : (mark.t.dark ? 0.8 : 0.7)
            ctx.strokeStyle = st === "gel" ? mark.t.pBorder : (mark.t.dark ? Qt.rgba(1, 1, 1, 0.42) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22))
            ctx.stroke()
            if (st === "gel") {
                // The gel gloss across the top, kept inside the shield
                ctx.save()
                mark.shieldPath(ctx, 0.9); ctx.clip()
                const gl = ctx.createLinearGradient(0, 1.2, 0, 7.2)
                gl.addColorStop(0, Qt.rgba(1, 1, 1, mark.held ? 0.4 : 0.7)); gl.addColorStop(1, Qt.rgba(1, 1, 1, 0.1))
                ctx.fillStyle = gl
                ctx.beginPath(); ctx.moveTo(1, 7.2); ctx.lineTo(1, 0); ctx.lineTo(17, 0); ctx.lineTo(17, 7.2)
                ctx.bezierCurveTo(13.5, 6.0, 11.5, 5.7, 9, 5.7); ctx.bezierCurveTo(6.5, 5.7, 4.5, 6.0, 1, 7.2)
                ctx.closePath(); ctx.fill()
                ctx.restore()
            } else if (!mark.held) {
                // A light inner edge along the top and left that fades out downwards
                const hl = ctx.createLinearGradient(0, 0, 0, 10)
                hl.addColorStop(0, Qt.rgba(1, 1, 1, mark.t.dark ? 0.6 : 0.55)); hl.addColorStop(1, Qt.rgba(1, 1, 1, 0))
                ctx.lineWidth = 0.7; ctx.strokeStyle = hl
                mark.upperLeft(ctx, 0.84); ctx.stroke()
            }
        }
    }

    // The handle, on its own so it can turn about its hub
    Canvas {
        id: handle
        anchors.fill: parent
        visible: !mark.mono
        transform: Rotation { id: turn; origin.x: mark.hubX * mark.width / 18; origin.y: mark.hubY * mark.width / 18 }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (mark.mono) return
            ctx.scale(width / 18, height / 18)
            const g = mark.geometry(mark.dropping)
            if (mark.style === "gel") {
                // Gel's handle sits a little proud of the gloss: a soft shadow under it
                ctx.save(); ctx.translate(0, 0.55); mark.drawShape(ctx, g, Qt.rgba(11 / 255, 42 / 255, 107 / 255, 0.45)); ctx.restore()
            }
            mark.drawShape(ctx, g, "#FFFFFF")
            ctx.globalCompositeOperation = "destination-out"
            ctx.fillStyle = "#000000"
            for (const h of g.holes) { ctx.beginPath(); ctx.arc(h[0], h[1], h[2], 0, 2 * Math.PI); ctx.fill() }
            ctx.globalCompositeOperation = "source-over"
        }
    }

    // A third of a turn with a little overshoot, then back to 0 (the same
    // picture, drawn without resampling)
    SequentialAnimation {
        id: spin
        NumberAnimation { target: turn; property: "angle"; from: 0; to: 120; duration: 380; easing.type: Easing.OutBack; easing.overshoot: 1.4 }
        ScriptAction { script: turn.angle = 0 }
    }
    onOpenChanged: if (open && !mono && !Theme.reduceMotion && !dropping) spin.restart()

    onTChanged: { tile.requestPaint(); handle.requestPaint() }
    onHoveredChanged: tile.requestPaint()
    onHeldChanged: tile.requestPaint()
    onDroppingChanged: { tile.requestPaint(); handle.requestPaint() }
    onSizeChanged: { tile.requestPaint(); handle.requestPaint() }
}
