import QtQuick
import Zirah.Ui

// The start button's icon: Zirah's own logo, the steel badge, made for small
// sizes (22 Dec 2026, the user: "A · Steel badge", branding first; before it a
// plain shield in the theme's accent, and before that the door tile of 8 Dec).
// A gunmetal shield round a light steel field, the round vault door in blue
// with its steel ring, and the white three-spoke handle: always Zirah's
// colours, in every theme, on a light bar or a dark one. Mono draws it pixel
// by pixel, without smoothing: a black shield, a white ring and handle.
// It draws its own hover and pressed looks, so its BarButton is quiet: a
// little lighter on hover, darker while held. The handle turns a third of a
// turn as the launcher opens; it has three spokes, so it ends looking as it
// started. While a package is dragged over the button the handle becomes a
// down arrow: the drop installs it. Mono doesn't turn.
Item {
    id: mark
    property int size: 20
    property bool hovered: false
    property bool held: false          // pressed look: the launcher is open, or a package is over it
    property bool open: false          // turns the handle when it becomes true
    property bool dropping: false
    property var tOverride: null       // previews: draw with these theme tokens instead of the current theme's
    readonly property var t: tOverride || Theme.t
    readonly property bool mono: t.style === "mono"
    width: size; height: size

    // ---- the logo (branding/mark.py) in 18-unit space ----
    // The shield's outline; the field is the same outline, s = 0.81 about its middle
    readonly property var outline: [[9, 0.4], [16.6, 2.4], [16.6, 8.15], [16.6, 12.78, 13.2, 15.8, 9, 17.6],
                                    [4.8, 15.8, 1.4, 12.78, 1.4, 8.15], [1.4, 2.4]]
    readonly property real fieldScale: 0.81
    // The door: its centre, the steel ring and the blue face
    readonly property real hubX: 9
    readonly property real hubY: 8.64
    readonly property real ringR: 4.14
    readonly property real faceR: 3.15

    // The handle (or the arrow), inside the door: strokes [x1, y1, x2, y2, width] and dots [x, y, r]
    function geometry(arrow) {
        if (arrow)
            return { segs: [[hubX, hubY - 2.1, hubX, hubY + 1.9, 0.9], [hubX - 1.55, hubY + 0.35, hubX, hubY + 1.95, 0.9],
                            [hubX + 1.55, hubY + 0.35, hubX, hubY + 1.95, 0.9]], dots: [] }
        const segs = [], dots = []
        for (const deg of [-90, 30, 150]) {
            const a = deg * Math.PI / 180, x = hubX + 2.15 * Math.cos(a), y = hubY + 2.15 * Math.sin(a)
            segs.push([hubX, hubY, x, y, 0.82])
            dots.push([x, y, 0.64])
        }
        dots.push([hubX, hubY, 0.74])
        return { segs: segs, dots: dots }
    }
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
    // Mono's pixels: the outline as a polygon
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

    // The badge (and, in Mono, the whole icon)
    Canvas {
        id: badge
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const n = Math.round(width), k = width / 18
            if (mark.mono) {
                // Pixel by pixel: a black shield, the door's ring and the handle
                // in white; hovered or held, a white shield with a black edge,
                // ring and handle
                const g = mark.geometry(mark.dropping), inv = mark.hovered || mark.held
                const dark = mark.t.barText, light = mark.t.barSolid
                for (let py = 0; py < n; py++) {
                    for (let px = 0; px < n; px++) {
                        const x = (px + 0.5) / k, y = (py + 0.5) / k
                        if (!mark.inShield(x, y)) continue
                        const edge = !mark.inShield(x - 1 / k, y) || !mark.inShield(x + 1 / k, y) || !mark.inShield(x, y - 1 / k) || !mark.inShield(x, y + 1 / k)
                        const r = Math.hypot(x - mark.hubX, y - mark.hubY)
                        const ring = r <= mark.ringR && r >= mark.ringR - Math.max(1.2 / k, 0.9)   // a pixel or so wide
                        const on = ring || mark.inside(g, x, y)
                        ctx.fillStyle = inv ? (on || edge ? dark : light) : (on ? light : dark)
                        ctx.fillRect(px, py, 1, 1)
                    }
                }
                return
            }
            ctx.scale(k, k)
            ctx.lineJoin = "round"
            const px1 = 1 / k                       // one pixel, in 18-unit space
            // The gunmetal shield
            const gun = ctx.createLinearGradient(1.4, 0.4, 16.6, 17.6)
            gun.addColorStop(0, "#C9D2DE"); gun.addColorStop(0.35, "#7C8899"); gun.addColorStop(0.7, "#4A5361"); gun.addColorStop(1, "#262C36")
            mark.shieldPath(ctx, 1); ctx.fillStyle = gun; ctx.fill()
            // The light steel field inside it
            const field = ctx.createLinearGradient(3, 2, 15, 16)
            field.addColorStop(0, "#F1F5F9"); field.addColorStop(1, "#9AA8BA")
            mark.shieldPath(ctx, mark.fieldScale); ctx.fillStyle = field; ctx.fill()
            // The door: a steel ring, the blue face
            const ring = ctx.createLinearGradient(mark.hubX - mark.ringR, mark.hubY - mark.ringR, mark.hubX + mark.ringR, mark.hubY + mark.ringR)
            ring.addColorStop(0, "#C9D2DE"); ring.addColorStop(0.45, "#6B7686"); ring.addColorStop(1, "#262C36")
            ctx.beginPath(); ctx.arc(mark.hubX, mark.hubY, mark.ringR, 0, 2 * Math.PI); ctx.fillStyle = ring; ctx.fill()
            const face = ctx.createRadialGradient(mark.hubX - 1.0, mark.hubY - 1.1, 0.2, mark.hubX, mark.hubY, mark.faceR)
            face.addColorStop(0, "#7DB4FF"); face.addColorStop(0.55, "#2F6FE8"); face.addColorStop(1, "#173A9A")
            ctx.beginPath(); ctx.arc(mark.hubX, mark.hubY, mark.faceR, 0, 2 * Math.PI); ctx.fillStyle = face; ctx.fill()
            // Hovered a little lighter, held a little darker (the whole badge)
            if (mark.hovered || mark.held) {
                mark.shieldPath(ctx, 1)
                ctx.fillStyle = mark.held ? Qt.rgba(0, 0, 0, 0.2) : Qt.rgba(1, 1, 1, 0.16)
                ctx.fill()
            }
            // Its edge: dark on a light bar, a faint light line on a dark one
            mark.shieldPath(ctx, 1)
            ctx.lineWidth = px1
            ctx.strokeStyle = mark.t.dark ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(27 / 255, 32 / 255, 41 / 255, 0.55)
            ctx.stroke()
        }
    }

    // The handle, on its own so it can turn about the door's middle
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
            mark.drawShape(ctx, mark.geometry(mark.dropping), "#FFFFFF")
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

    onTChanged: { badge.requestPaint(); handle.requestPaint() }
    onHoveredChanged: badge.requestPaint()
    onHeldChanged: badge.requestPaint()
    onDroppingChanged: { badge.requestPaint(); handle.requestPaint() }
    onSizeChanged: { badge.requestPaint(); handle.requestPaint() }
}
