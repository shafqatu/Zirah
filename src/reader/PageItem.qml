import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// One page: the paper, the picture of it (whole, or in tiles when zoomed in
// far), and over it search hits, the text selection, the chosen annotation
// with its handles, form fields, and the current tool's mouse handling.
// Only pages near the view build all that (near).
Item {
    id: pr
    property int page: 0
    property var view
    property var pane
    property var win
    property bool near: false
    readonly property var doc: pane.doc
    readonly property var t: Theme.t
    readonly property int rev: doc.revision >= 0 ? doc.pageRevision(page) : 0
    // Night colours (the toolbar's Night): pages drawn light on dark, hues kept
    readonly property bool night: BookLibrary.look.pdfNight === true || BookLibrary.look.pdfNight === "true"

    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Page %1").arg(page + 1)

    // Shadow and paper
    Rectangle {
        visible: !pr.t.hardShadow
        x: 0; y: 2
        width: parent.width; height: parent.height
        color: Qt.rgba(0, 0, 0, 0.16)
    }
    Rectangle {
        visible: pr.t.hardShadow
        x: 2; y: 2
        width: parent.width; height: parent.height
        color: pr.t.style === "mono" ? "#000000" : Qt.rgba(0, 0, 0, 0.35)
    }
    Rectangle {
        anchors.fill: parent
        color: pr.night ? "#17181C" : "#FFFFFF"
        border.width: pr.t.hardShadow ? 1 : 0
        border.color: pr.t.style === "mono" ? "#000000" : pr.t.sideBorder
    }

    Loader {
        anchors.fill: parent
        active: pr.near
        sourceComponent: layerComponent
    }
    // The paper's edge, over the picture, where the desk is as light as the page
    Rectangle {
        anchors.fill: parent
        visible: pr.t.style === "mono"
        color: "transparent"
        border.width: 1
        border.color: "#000000"
    }

    Component {
        id: layerComponent
        Item {
            id: pg
            // A page is a picture: never mirrored in a window read from the right
            // (src/language/turner.h). What lies on it by page fractions (search hits,
            // the selection, redaction marks, the chosen annotation, form fields, the
            // drawing in progress) and the pointer then stand over its own words;
            // turned with the window, plain shapes stood across from them, and only
            // pictures were turned back about their own middle.
            property bool upright: true
            readonly property real scale: Math.round(pr.view.zoom * pr.view.dpr * 1000) / 1000
            readonly property real pixelW: Math.round(width * pr.view.dpr)
            readonly property real pixelH: Math.round(height * pr.view.dpr)
            readonly property bool tiled: pixelW > 2600 || pixelH > 2600
            readonly property string base: (pr.night ? "image://pagenight/" : "image://page/") + pr.doc.docId + "/" + pr.page + "/" + pr.rev + "/" + Math.round(scale * 1000)
            readonly property var annots: pr.rev >= 0 ? pr.doc.annotations(pr.page) : []
            readonly property var fields: pr.rev >= 0 && pr.doc.hasForms ? pr.doc.formFields(pr.page) : []
            readonly property var links: pr.doc.layoutRevision >= 0 ? pr.doc.links(pr.page) : []
            readonly property var selected: {
                const id = pr.pane.selectedAnnot
                if (!id) return null
                for (let i = 0; i < annots.length; ++i) if (annots[i].id === id) return annots[i]
                return null
            }

            // ---- the picture of the page --------------------------------------------
            Image {
                anchors.fill: parent
                asynchronous: true
                smooth: true
                source: pr.pane.thumbSource(pr.page)
                visible: pg.tiled || full.status !== Image.Ready
            }
            Image {
                id: full
                anchors.fill: parent
                visible: !pg.tiled
                asynchronous: true
                retainWhileLoading: true
                smooth: true
                source: pg.tiled ? "" : pg.base
            }
            Repeater {
                readonly property int tile: 512
                readonly property int cols: Math.ceil(pg.width / tile)
                readonly property int rows: Math.ceil(pg.height / tile)
                id: tiles
                model: pg.tiled ? cols * rows : 0
                delegate: Image {
                    required property int index
                    readonly property int col: index % tiles.cols
                    readonly property int row: Math.floor(index / tiles.cols)
                    readonly property real vx: pr.view.flick.contentX - pr.x
                    readonly property real vy: pr.view.flick.contentY - pr.y
                    // (its place among the view's: across from x where the window is turned, the page not)
                    readonly property real viewX: Say.rightToLeft ? pg.width - x - width : x
                    readonly property bool inView: viewX + width > vx - 200 && viewX < vx + pr.view.flick.width + 200
                                                   && y + height > vy - 200 && y < vy + pr.view.flick.height + 200
                    readonly property int px: Math.round(col * tiles.tile * pr.view.dpr)
                    readonly property int py: Math.round(row * tiles.tile * pr.view.dpr)
                    readonly property int pw: Math.min(Math.round(tiles.tile * pr.view.dpr), pg.pixelW - px)
                    readonly property int ph: Math.min(Math.round(tiles.tile * pr.view.dpr), pg.pixelH - py)
                    x: px / pr.view.dpr; y: py / pr.view.dpr
                    width: pw / pr.view.dpr; height: ph / pr.view.dpr
                    asynchronous: true
                    retainWhileLoading: true
                    smooth: false
                    source: inView ? pg.base + "/" + px + "/" + py + "/" + pw + "/" + ph : ""
                }
            }

            // ---- search hits, selection, redaction marks -------------------------------
            Repeater {
                model: pr.pane.matchesByPage[pr.page] || []
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool current: modelData.i === pr.pane.matchIndex
                    x: modelData.x * pg.width - 1; y: modelData.y * pg.height - 1
                    width: modelData.w * pg.width + 2; height: modelData.h * pg.height + 2
                    readonly property bool mono: pr.t.style === "mono"
                    color: mono ? Qt.rgba(0, 0, 0, current ? 0.3 : 0.15) : (current ? Qt.rgba(0.96, 0.62, 0.04, 0.45) : Qt.rgba(0.99, 0.88, 0.28, 0.42))
                    border.width: current ? 1 : 0
                    border.color: mono ? "#000000" : "#B45309"
                }
            }
            Repeater {
                model: pr.pane.selectionRectsFor(pr.page)
                delegate: Rectangle {
                    required property var modelData
                    x: modelData.x * pg.width; y: modelData.y * pg.height
                    width: modelData.w * pg.width; height: modelData.h * pg.height
                    color: Qt.rgba(Qt.color(Theme.c.accent).r, Qt.color(Theme.c.accent).g, Qt.color(Theme.c.accent).b, 0.3)
                }
            }
            Repeater {
                model: pg.annots.filter((a) => a.type === "redact")
                delegate: Item {
                    required property var modelData
                    x: modelData.x * pg.width; y: modelData.y * pg.height
                    width: modelData.w * pg.width; height: modelData.h * pg.height
                    Rectangle { anchors.fill: parent; color: Qt.rgba(0.86, 0.15, 0.15, 0.16) }
                }
            }

            // ---- the tool at work ---------------------------------------------------------
            property string action: ""        // text, move, resize, draw, shape, link
            property var start: null           // { x, y } page fractions
            property var current: null
            property var points: []
            property var moveFrom: null        // the selected annotation's box when the drag began
            property var box: null             // the moved or resized box
            property string corner: ""
            property var pressLink: null
            property bool moved: false

            function norm(mx, my) { return { x: Math.max(0, Math.min(1, mx / width)), y: Math.max(0, Math.min(1, my / height)) } }
            function hitAnnot(p) {
                const padX = 5 / width, padY = 5 / height
                for (let i = annots.length - 1; i >= 0; --i) {
                    const a = annots[i]
                    if (a.quads && a.quads.length) {
                        for (let k = 0; k < a.quads.length; ++k) {
                            const q = a.quads[k]
                            if (p.x >= q.x && p.x <= q.x + q.w && p.y >= q.y && p.y <= q.y + q.h) return a
                        }
                        continue
                    }
                    if (p.x >= a.x - padX && p.x <= a.x + a.w + padX && p.y >= a.y - padY && p.y <= a.y + a.h + padY) return a
                }
                return null
            }
            function hitLink(p) {
                for (let i = 0; i < links.length; ++i) {
                    const l = links[i]
                    if (p.x >= l.x && p.x <= l.x + l.w && p.y >= l.y && p.y <= l.y + l.h) return l
                }
                return null
            }
            function hitCorner(p) {
                const s = selected
                if (!s || !s.editable || s.type === "note") return ""
                const rx = 7 / width, ry = 7 / height
                const near = (ax, ay) => Math.abs(p.x - ax) <= rx && Math.abs(p.y - ay) <= ry
                if (near(s.x, s.y)) return "tl"
                if (near(s.x + s.w, s.y)) return "tr"
                if (near(s.x, s.y + s.h)) return "bl"
                if (near(s.x + s.w, s.y + s.h)) return "br"
                return ""
            }
            function contentPoint(mx, my) {
                const p = pg.mapToItem(pr.view.flick.contentItem, mx, my)
                return pr.view.locate(p.x, p.y)
            }
            function selectFrom(loc) {
                if (!loc) return
                const sel = pr.pane.selection
                const w = pr.doc.nearestWord(loc.page, loc.x, loc.y)
                if (w < 0) return
                pr.pane.selection = { sp: sel.sp, si: sel.si, ep: loc.page, ei: w }
            }
            function finish() {
                action = ""; start = null; current = null; points = []; box = null; moveFrom = null; corner = ""
                pr.view.dragging = false
                preview.requestPaint()
            }

            MouseArea {
                id: mouse
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                readonly property string tool: pr.win.tool
                cursorShape: Qt.ArrowCursor

                onPositionChanged: (e) => {
                    const p = pg.norm(e.x, e.y)
                    if (!pressed) {
                        // What's under the pointer decides the pointer's look
                        if (tool !== "select" && tool !== "highlight" && tool !== "underline" && tool !== "strike" && tool !== "redact")
                            cursorShape = Qt.CrossCursor
                        else if (tool === "select" && pg.hitCorner(p) !== "") cursorShape = Qt.SizeFDiagCursor
                        else if (tool === "select" && pg.hitAnnot(p)) cursorShape = Qt.PointingHandCursor
                        else if (tool === "select" && pg.hitLink(p)) cursorShape = Qt.PointingHandCursor
                        else if (pr.doc.wordAt(pr.page, p.x, p.y) >= 0) cursorShape = Qt.IBeamCursor
                        else cursorShape = tool === "redact" ? Qt.CrossCursor : Qt.ArrowCursor
                        return
                    }
                    const vp = pg.mapToItem(pr.view, e.x, e.y)
                    pr.view.dragY = vp.y
                    if (Math.abs(p.x - (pg.start ? pg.start.x : p.x)) * pg.width > 3
                        || Math.abs(p.y - (pg.start ? pg.start.y : p.y)) * pg.height > 3) pg.moved = true
                    switch (pg.action) {
                    case "link": {
                        // Dragging from a link's words selects them, as on any text
                        if (!pg.moved || tool !== "select" || pr.doc.wordAt(pr.page, pg.start.x, pg.start.y) < 0) break
                        pg.action = "text"
                        const w = pr.doc.nearestWord(pr.page, pg.start.x, pg.start.y)
                        pr.pane.selection = w >= 0 ? { sp: pr.page, si: w, ep: pr.page, ei: w, fresh: true } : null
                        if (!pr.pane.selection) break
                        const c = pg.mapToItem(pr.view.flick.contentItem, e.x, e.y)
                        pg.selectFrom(pr.view.locate(c.x, c.y))
                        break
                    }
                    case "text": {
                        const c = pg.mapToItem(pr.view.flick.contentItem, e.x, e.y)
                        pg.selectFrom(pr.view.locate(c.x, c.y))
                        break
                    }
                    case "move": {
                        const f = pg.moveFrom
                        pg.box = { x: Math.max(-f.w / 2, Math.min(1 - f.w / 2, f.x + p.x - pg.start.x)),
                                      y: Math.max(-f.h / 2, Math.min(1 - f.h / 2, f.y + p.y - pg.start.y)), w: f.w, h: f.h }
                        break
                    }
                    case "resize": {
                        const f = pg.moveFrom
                        let x1 = f.x, y1 = f.y, x2 = f.x + f.w, y2 = f.y + f.h
                        if (pg.corner[1] === "l") x1 = Math.min(p.x, x2 - 0.01); else x2 = Math.max(p.x, x1 + 0.01)
                        if (pg.corner[0] === "t") y1 = Math.min(p.y, y2 - 0.01); else y2 = Math.max(p.y, y1 + 0.01)
                        if (pg.selected && pg.selected.type === "stamp") {   // keep a signature's shape
                            const h = (x2 - x1) * f.h / f.w
                            if (pg.corner[0] === "t") y1 = y2 - h
                            else y2 = y1 + h
                        }
                        pg.box = { x: x1, y: y1, w: x2 - x1, h: y2 - y1 }
                        break
                    }
                    case "draw":
                        pg.points.push(p.x, p.y)
                        preview.requestPaint()
                        break
                    case "shape":
                        pg.current = p
                        preview.requestPaint()
                        break
                    }
                }

                onPressed: (e) => {
                    pr.win.focusPages()
                    const p = pg.norm(e.x, e.y)
                    pg.start = p
                    pg.moved = false
                    if (e.button === Qt.RightButton) {
                        const a = tool === "select" ? pg.hitAnnot(p) : null
                        if (a) pr.pane.selectAnnotation(a.id, false)
                        const w = pg.mapToItem(pr.win.frame, e.x, e.y)
                        pr.win.pageMenu(w.x, w.y, pr.page, p, a)
                        return
                    }
                    pr.view.dragging = true
                    pr.view.dragY = pg.mapToItem(pr.view, e.x, e.y).y
                    if (tool === "select") {
                        const corner = pg.hitCorner(p)
                        if (corner !== "") {
                            pg.action = "resize"; pg.corner = corner
                            pg.moveFrom = { x: pg.selected.x, y: pg.selected.y, w: pg.selected.w, h: pg.selected.h }
                            return
                        }
                        const a = pg.hitAnnot(p)
                        if (a) {
                            pr.pane.selectAnnotation(a.id, false)
                            pr.pane.selection = null
                            if (a.editable) { pg.action = "move"; pg.moveFrom = { x: a.x, y: a.y, w: a.w, h: a.h } }
                            return
                        }
                        pr.pane.selectedAnnot = ""
                        const l = pg.hitLink(p)
                        // A click on a link opens it, on its words too (most links are
                        // words); a drag from its words still selects them (below)
                        if (l) { pg.action = "link"; pg.pressLink = l; return }
                    }
                    if (tool === "select" || Icons.markupTool(tool) || (tool === "redact" && pr.doc.wordAt(pr.page, p.x, p.y) >= 0)) {
                        pg.action = "text"
                        const w = pr.doc.nearestWord(pr.page, p.x, p.y)
                        if (e.modifiers & Qt.ShiftModifier && pr.pane.selection) pg.selectFrom({ page: pr.page, x: p.x, y: p.y })
                        else pr.pane.selection = w >= 0 ? { sp: pr.page, si: w, ep: pr.page, ei: w, fresh: true } : null
                        return
                    }
                    pr.pane.selection = null
                    if (tool === "ink") { pg.action = "draw"; pg.points = [p.x, p.y]; return }
                    if (Icons.strokeTool(tool) || tool === "redact") { pg.action = "shape"; pg.current = p; return }
                }

                onReleased: (e) => {
                    if (e.button === Qt.RightButton) return
                    const p = pg.norm(e.x, e.y)
                    const pane = pr.pane, doc = pr.doc
                    switch (pg.action) {
                    case "text":
                        if (!pg.moved && pane.selection && pane.selection.fresh) pane.selection = null
                        else if (pane.selection) {
                            const s = pane.selection
                            pane.selection = { sp: s.sp, si: s.si, ep: s.ep, ei: s.ei }
                            if (Icons.markupTool(tool)) pane.markSelection(tool)
                            else if (tool === "redact") pane.redactSelection()
                        }
                        break
                    case "link":
                        if (!pg.moved) pr.win.followLink(pg.pressLink)
                        break
                    case "move":
                    case "resize":
                        if (pg.moved && pg.box && pg.selected)
                            doc.setAnnotationRect(pg.selected.id, pg.box.x, pg.box.y, pg.box.w, pg.box.h)
                        break
                    case "draw":
                        if (pg.points.length >= 4 || !pg.moved) {
                            const pts = pg.points.length >= 4 ? pg.points : [p.x, p.y, p.x + 0.002, p.y]
                            pane.addAnnotation(pr.page, { type: "ink", paths: [pts] })
                        }
                        break
                    case "shape": {
                        const a = pg.start, b = p
                        const big = Math.abs(b.x - a.x) * pg.width > 4 || Math.abs(b.y - a.y) * pg.height > 4
                        if (tool === "line" || tool === "arrow") {
                            if (big) pane.addAnnotation(pr.page, { type: tool, points: [a.x, a.y, b.x, b.y] })
                        } else if (big) {
                            pane.addAnnotation(pr.page, { type: tool, x: Math.min(a.x, b.x), y: Math.min(a.y, b.y),
                                                            w: Math.abs(b.x - a.x), h: Math.abs(b.y - a.y) })
                        } else if (tool !== "redact") {
                            // A click: a shape of a usual size there
                            const w = 120 / (pg.width / pr.view.zoom), h = 80 / (pg.height / pr.view.zoom)
                            pane.addAnnotation(pr.page, { type: tool, x: Math.min(a.x, 1 - w), y: Math.min(a.y, 1 - h), w: w, h: h })
                        }
                        break
                    }
                    default:
                        if (tool === "note" || tool === "text") {
                            const w = pg.mapToItem(pr.win.frame, e.x, e.y)
                            pr.win.openEditor({ mode: "new", type: tool, page: pr.page, x: p.x, y: p.y, at: w })
                        } else if (tool === "stamp") {
                            pr.win.placeSignature(pr.page, p)
                        }
                    }
                    pg.finish()
                }

                onDoubleClicked: (e) => {
                    const p = pg.norm(e.x, e.y)
                    if (tool !== "select") return
                    const a = pg.hitAnnot(p)
                    if (a) {
                        const w = pg.mapToItem(pr.win.frame, e.x, e.y)
                        pr.win.openEditor({ mode: "edit", id: a.id, type: a.type, page: pr.page, at: w })
                        return
                    }
                    const word = pr.doc.wordAt(pr.page, p.x, p.y)
                    if (word >= 0) pr.pane.selection = { sp: pr.page, si: word, ep: pr.page, ei: word }
                }
                onCanceled: pg.finish()
            }

            // What's being drawn
            Canvas {
                id: preview
                anchors.fill: parent
                visible: pg.action === "draw" || pg.action === "shape"
                renderStrategy: Canvas.Immediate
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    if (!pg.start) return
                    const tool = pr.win.tool
                    const w = width, h = height
                    ctx.lineCap = "round"; ctx.lineJoin = "round"
                    ctx.strokeStyle = tool === "redact" ? "#DC2626" : pr.win.inkColor
                    ctx.lineWidth = tool === "redact" ? 1.5 : Math.max(1, pr.win.penWidth * pr.view.zoom)
                    if (pg.action === "draw") {
                        const pts = pg.points
                        ctx.beginPath()
                        ctx.moveTo(pts[0] * w, pts[1] * h)
                        for (let i = 2; i + 1 < pts.length; i += 2) ctx.lineTo(pts[i] * w, pts[i + 1] * h)
                        ctx.stroke()
                        return
                    }
                    const a = pg.start, b = pg.current || pg.start
                    const x = Math.min(a.x, b.x) * w, y = Math.min(a.y, b.y) * h
                    const rw = Math.abs(b.x - a.x) * w, rh = Math.abs(b.y - a.y) * h
                    ctx.beginPath()
                    if (tool === "rect" || tool === "redact") {
                        if (tool === "redact") { ctx.fillStyle = "rgba(220,38,38,0.16)"; ctx.fillRect(x, y, rw, rh) }
                        ctx.rect(x, y, rw, rh)
                    } else if (tool === "oval") ctx.ellipse(x, y, rw, rh)
                    else {
                        ctx.moveTo(a.x * w, a.y * h)
                        ctx.lineTo(b.x * w, b.y * h)
                        if (tool === "arrow") {
                            const ang = Math.atan2((b.y - a.y) * h, (b.x - a.x) * w), len = 10 + 3 * pr.win.penWidth
                            ctx.moveTo(b.x * w - len * Math.cos(ang - 0.45), b.y * h - len * Math.sin(ang - 0.45))
                            ctx.lineTo(b.x * w, b.y * h)
                            ctx.lineTo(b.x * w - len * Math.cos(ang + 0.45), b.y * h - len * Math.sin(ang + 0.45))
                        }
                    }
                    ctx.stroke()
                }
            }

            // The chosen annotation: an outline, corner handles, and where it's going
            Item {
                visible: pg.selected !== null
                readonly property var r: pg.box || pg.selected || { x: 0, y: 0, w: 0, h: 0 }
                x: r.x * pg.width - 3; y: r.y * pg.height - 3
                width: r.w * pg.width + 6; height: r.h * pg.height + 6
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 1.5
                    border.color: Theme.c.accent
                }
                Repeater {
                    model: pg.selected && pg.selected.editable && pg.selected.type !== "note" ? ["tl", "tr", "bl", "br"] : []
                    delegate: Rectangle {
                        required property string modelData
                        width: 9; height: 9
                        x: modelData[1] === "l" ? -4 : parent.width - 5
                        y: modelData[0] === "t" ? -4 : parent.height - 5
                        radius: Theme.c.square ? 0 : 2
                        color: "#FFFFFF"
                        border.width: 1.5
                        border.color: Theme.c.accent
                    }
                }
            }

            // ---- form fields ------------------------------------------------------------------
            Repeater {
                model: pg.fields
                delegate: Item {
                    id: field
                    required property var modelData
                    readonly property bool signing: pr.win.mode === "sign"
                    property bool editing: false
                    x: modelData.x * pg.width; y: modelData.y * pg.height
                    width: modelData.w * pg.width; height: modelData.h * pg.height
                    enabled: pr.win.tool === "select" && !modelData.readOnly
                    Accessible.role: modelData.kind === "check" || modelData.kind === "radio" ? Accessible.CheckBox : Accessible.EditableText
                    Accessible.name: modelData.name

                    // Fields are always faintly marked; in Fill & Sign, and under the pointer, more so
                    Rectangle {
                        anchors.fill: parent
                        visible: field.enabled
                        color: Qt.rgba(Qt.color(Theme.c.accent).r, Qt.color(Theme.c.accent).g, Qt.color(Theme.c.accent).b,
                                       field.signing || fm.containsMouse ? 0.10 : 0.05)
                        border.width: 1
                        border.color: Qt.rgba(Qt.color(Theme.c.accent).r, Qt.color(Theme.c.accent).g, Qt.color(Theme.c.accent).b,
                                              field.signing || fm.containsMouse ? 0.55 : 0.25)
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: field.editing
                        color: "#FFFFFF"
                        border.width: 2
                        border.color: Theme.c.accent
                        TextEdit {
                            id: input
                            anchors.fill: parent
                            anchors.leftMargin: 3; anchors.rightMargin: 3
                            verticalAlignment: field.modelData.multiline ? TextEdit.AlignTop : TextEdit.AlignVCenter
                            wrapMode: field.modelData.multiline ? TextEdit.Wrap : TextEdit.NoWrap
                            clip: true
                            color: "#000000"
                            selectionColor: Theme.c.accent
                            selectedTextColor: "#FFFFFF"
                            font.family: "DejaVu Sans"
                            font.pixelSize: Math.max(8, Math.min(field.height * 0.62,
                                                     (field.modelData.fontSize > 0 ? field.modelData.fontSize : 11) * pr.view.zoom * 1.05))
                            Keys.onReturnPressed: (e) => { if (field.modelData.multiline) e.accepted = false; else field.commit() }
                            Keys.onEnterPressed: field.commit()
                            Keys.onEscapePressed: field.editing = false
                            Keys.onTabPressed: field.commit()
                            onActiveFocusChanged: if (!activeFocus && field.editing && !formSpell.menuOpen) field.commit()
                            // (a form's fields: names, words; dates and numbers are never marked)
                            SpellCheck { id: formSpell; field: "reader/forms"; place: qsTr("Reader’s PDF forms"); app: "Reader" }
                        }
                    }
                    function commit() {
                        if (!editing) return
                        editing = false
                        pr.doc.setFieldText(pr.page, modelData.id, input.text)
                    }
                    MouseArea {
                        id: fm
                        anchors.fill: parent
                        visible: !field.editing
                        hoverEnabled: true
                        cursorShape: field.modelData.kind === "text" ? Qt.IBeamCursor : Qt.PointingHandCursor
                        onClicked: {
                            const f = field.modelData
                            if (f.kind === "text") {
                                input.text = f.value
                                field.editing = true
                                input.forceActiveFocus()
                                input.cursorPosition = input.length
                            } else if (f.kind === "check" || f.kind === "radio") {
                                pr.doc.setFieldChecked(pr.page, f.id, !f.checked)
                            } else if (f.kind === "choice") {
                                // (from the field's corner at the window's start: its right on an upright page in a turned window)
                                const a = field.mapToItem(pr.win.frame, 0, field.height + 2), b = field.mapToItem(pr.win.frame, field.width, field.height + 2)
                                pr.win.chooseFromList(Math.min(a.x, b.x), a.y, Math.max(160, field.width), f.choices, f.current,
                                                        (i) => pr.doc.setFieldChoice(pr.page, f.id, i))
                            } else if (f.kind === "signature") {
                                pr.win.placeSignature(pr.page, { x: f.x + f.w / 2, y: f.y + f.h / 2 }, f.w * 0.9, f.h * 0.9)
                            }
                        }
                    }
                }
            }
        }
    }
}
