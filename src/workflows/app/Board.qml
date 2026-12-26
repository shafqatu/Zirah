import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// The diagram (canvas step "The diagram"): boxes on a dotted board, wires
// between their plugs coloured by what they carry. Drag a box to move it;
// drag from a plug to join it to another box, or let go in empty space for
// the list of actions that take what it carries ("Connecting"); a wire into
// a box that doesn't fit says why and offers what would fit between. Drop an
// action from the sidebar to add it. With a try or a run showing, each box
// says what happened in it, and the wires how many files went along.
Rectangle {
    id: board
    required property var app
    readonly property var editor: Workflows.editor
    readonly property var t: Theme.t
    readonly property real boxW: 150
    readonly property real boxH: 104
    property real zoom: 1.0
    property bool demoConnect: false
    readonly property var me: board     // for the boxes, whose own "board" would hide this one
    function fit() {
        const ns = editor.nodes
        if (!ns.length) return
        let x1 = 1e9, y1 = 1e9, x2 = 0, y2 = 0
        for (const n of ns) { x1 = Math.min(x1, n.x); y1 = Math.min(y1, n.y - 24); x2 = Math.max(x2, n.x + boxW); y2 = Math.max(y2, n.y + boxH) }
        for (const n of editor.notes) { x1 = Math.min(x1, n.x); y1 = Math.min(y1, n.y); x2 = Math.max(x2, n.x + n.w); y2 = Math.max(y2, n.y + 70) }
        const z = Math.max(0.5, Math.min(1, (width - 40) / (x2 - x1 + 40), (height - 60) / (y2 - y1 + 40)))
        zoom = Math.round(z * 20) / 20
        flick.contentX = Math.max(0, (x1 - 20) * zoom)
        flick.contentY = Math.max(0, (y1 - 20) * zoom)
    }
    // Fitted once per workflow, when the board has its real size (opened from
    // Zirah Jobs, the workflow comes before the window's layout does)
    property string fittedFor: ""
    function fitWhenReady() {
        if (!editor.valid || fittedFor === editor.id || width < 200 || height < 150) return
        fittedFor = editor.id
        Qt.callLater(fit)
    }
    Connections {
        target: board.editor
        function onChanged() { board.fitWhenReady() }
    }
    onWidthChanged: fitWhenReady()
    onHeightChanged: fitWhenReady()

    radius: Tokens.square ? 0 : 10
    color: Tokens.board
    border.width: 1; border.color: Tokens.boardEdge
    clip: true

    // Where boxes are while one is being dragged (id → {x, y})
    property var live: ({})
    function posOf(id) {
        const l = live[id]
        if (l) return l
        const n = editor.nodes.find((x) => x.id === id)
        return n ? { x: n.x, y: n.y } : { x: 0, y: 0 }
    }
    function nodeOf(id) { return editor.nodes.find((x) => x.id === id) }
    function outY(n, out) { return n && n.outs[out] ? n.outs[out].y : 54 }
    // Where a wire leaves a box: its plug on the right, or the red "didn't
    // work" plug under it (kErrPort, 9)
    readonly property int errPort: 9
    function outPoint(id, out) {
        const q = posOf(id)
        return out === errPort ? Qt.point(q.x + boxW / 2, q.y + boxH) : Qt.point(q.x + boxW, q.y + outY(nodeOf(id), out))
    }

    // ---- what a try or a run says about each box -------------------------------------------------
    readonly property string mode: app.under === "try" ? "try" : app.under === "run" && app.shownRun ? "run" : ""
    function footOf(id) {
        if (mode === "try") {
            const r = (editor.tryResult.nodes || {})[id]
            if (!r) return null
            if (r.error) return { text: r.error, tone: "bad" }
            const s = (r.samples || [])[0] || {}
            const n = nodeOf(id)
            if (n && n.isIf) return { text: s.yes ? qsTr("Yes: %1").arg(Workflows.sizeText(s.size)) : qsTr("No: %1").arg(Workflows.sizeText(s.size)), tone: "ok" }
            if (s.saveAs) return { text: s.name, tone: "ok" }
            if (s.name && !s.size) return { text: s.name, tone: "ok" }
            if (s.size) return { text: Workflows.sizeText(s.size), tone: "ok" }
            if (n && n.isStart) return { text: editor.tryResult.file || "", tone: "none" }
            return r.in ? { text: qsTr("Done"), tone: "ok" } : null
        }
        if (mode === "run") {
            const r = (app.shownRun.nodes || {})[id]
            if (!r) return null
            if (r.error) return { text: r.code === "unplugged" ? qsTr("Drive not plugged in") : qsTr("Stopped"), tone: "bad" }
            const n = nodeOf(id)
            if (!r.in && !(n && n.isStart)) return { text: qsTr("Nothing reached it"), tone: "none" }
            if (n && n.isIf) return { text: qsTr("%1 yes, %2 no").arg(r.out).arg(r.no), tone: "ok" }
            if (n && n.isStart) return { text: Workflows.kindWords(n.kindOut, r.in), tone: "ok" }
            if ((r.failed || 0) > 0) return { text: r.out ? qsTr("%1 done, %2 didn’t").arg(r.out).arg(r.failed) : qsTr("%1 didn’t work").arg(r.failed), tone: "warn" }
            return { text: qsTr("All %1 · %2").arg(r.out).arg(r.ms < 1000 ? qsTr("<1 s") : Math.round(r.ms / 1000) + " s"), tone: "ok" }
        }
        return null
    }
    function badgeOf(id) {
        if (mode !== "run") return null
        const r = (app.shownRun.nodes || {})[id]
        if (!r) return null
        if (r.error) return { text: "!", tone: "bad" }
        const n = nodeOf(id)
        if (n && n.isIf) return { text: r.out + " · " + r.no, tone: "ok" }
        return r.in || (n && n.isStart) ? { text: String(n && n.isStart ? r.in : r.out), tone: "ok" } : null
    }
    function wireCount(w) {
        if (mode !== "run") return ""
        const r = (app.shownRun.nodes || {})[w.from]
        if (!r) return ""
        return String(w.out === errPort ? (r.failed || 0) : w.out === 1 ? r.no : r.out)
    }

    // ---- drawing a wire ------------------------------------------------------------------------------
    property var wire: null          // {from, out, kind, x1, y1}
    property point wireEnd: Qt.point(0, 0)
    property var hoverTarget: null   // {id, ok}
    property var pick: null          // {from, out, kind, x, y}: the list of what fits
    property var hint: null          // {x, y, why, suggest, suggestTitle, from, out, to}
    readonly property bool picking: pick !== null
    // A note where the board is scrolled to (the Note button, Insert › Note)
    function addNoteHere() { editor.addNote(40 + flick.contentX / zoom, 20 + flick.contentY / zoom) }
    function cancelPick() { pick = null; hint = null; wire = null }

    function nodeAt(p) {
        for (let i = editor.nodes.length - 1; i >= 0; --i) {
            const n = editor.nodes[i], q = posOf(n.id)
            if (p.x >= q.x - 10 && p.x <= q.x + boxW + 10 && p.y >= q.y - 10 && p.y <= q.y + boxH + 10) return n
        }
        return null
    }
    function beginWire(n, out) {
        if (editor.viewOnly) return
        const p = outPoint(n.id, out)
        pick = null; hint = null
        wire = { from: n.id, out: out, kind: out === errPort ? (n.errKind || "files") : n.outs[out].kind, x1: p.x, y1: p.y }
        wireEnd = Qt.point(wire.x1, wire.y1)
    }
    function moveWire(p) {
        wireEnd = p
        const n = nodeAt(p)
        if (n && wire && n.id !== wire.from) {
            if (!hoverTarget || hoverTarget.id !== n.id) hoverTarget = { id: n.id, ok: editor.checkWire(wire.from, wire.out, n.id).ok }
        } else {
            hoverTarget = null
        }
    }
    function endWire(p) {
        if (!wire) return
        const n = nodeAt(p)
        const w = wire
        hoverTarget = null
        if (n && n.id !== w.from) {
            const r = editor.connectWire(w.from, w.out, n.id)
            wire = null
            if (!r.ok) {
                const q = posOf(n.id)
                hint = { x: q.x, y: q.y + boxH + 8, why: r.why, suggest: r.suggest, suggestTitle: r.suggestTitle, from: w.from, out: w.out, to: n.id }
            }
        } else if (Math.abs(p.x - w.x1) + Math.abs(p.y - w.y1) > 30) {
            // Let go in empty space: what takes what it carries
            pick = { from: w.from, out: w.out, kind: w.kind, x: p.x, y: p.y }
        } else {
            wire = null
        }
    }

    // The design's "Connecting" step: a wire let go from Resize, the list open
    onDemoConnectChanged: if (demoConnect) Qt.callLater(() => {
        const r = editor.nodes.find((n) => n.action === "pictures.resize")
        if (!r) return
        beginWire(r, 0)
        wireEnd = Qt.point(r.x + boxW + 90, r.y - 40)
        pick = { from: r.id, out: 0, kind: r.outs[0].kind, x: wireEnd.x, y: wireEnd.y }
    })

    // ---- the board itself ----------------------------------------------------------------------------
    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: canvas.width * board.zoom
        contentHeight: canvas.height * board.zoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: board.wire === null

        Item {
            id: canvas
            width: 2400; height: 1400
            scale: board.zoom
            transformOrigin: Item.TopLeft

            // Dots: one tile drawn once, repeated
            Canvas {
                id: dotTile
                width: 18; height: 18
                visible: false
                readonly property color d: Tokens.dot
                property bool taken: false
                onDChanged: { taken = false; requestPaint() }
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    g.fillStyle = d
                    g.beginPath(); g.arc(9, 9, 1.1, 0, Math.PI * 2); g.fill()
                }
                // The picture is taken after the paint has finished: toDataURL
                // inside onPainted runs the canvas's flush again, freeing its
                // drawing list twice (AddressSanitizer, Qt 6.12)
                onPainted: if (!taken) { taken = true; Qt.callLater(() => { dots.source = dotTile.toDataURL("image/png") }) }
            }
            Image {
                id: dots
                anchors.fill: parent
                fillMode: Image.Tile
                smooth: false
            }
            MouseArea {
                anchors.fill: parent
                onClicked: { board.editor.selected = ""; board.cancelPick() }
                onDoubleClicked: (m) => { if (!board.editor.viewOnly) board.editor.addNote(m.x, m.y) }
            }
            DropArea {
                anchors.fill: parent
                keys: ["zirah-action"]
                onDropped: (drop) => { if (drop.source && drop.source.action) board.editor.addNode(drop.source.action, drop.x - 20, drop.y - 20) }
            }

            Repeater {
                model: board.editor.notes
                delegate: StickyNote { locked: board.editor.viewOnly }
            }

            // Wires
            Repeater {
                model: board.editor.wires
                delegate: Item {
                    id: wireItem
                    required property var modelData
                    readonly property bool err: modelData.err === true
                    readonly property var a: board.outPoint(modelData.from, modelData.out)
                    readonly property var b: board.posOf(modelData.to)
                    readonly property real x1: a.x
                    readonly property real y1: a.y
                    readonly property real x2: b.x
                    readonly property real y2: b.y + 54
                    readonly property real dx: Math.max(34, Math.abs(x2 - x1) / 2)
                    // A red wire leaves downwards, then turns to the box it goes to
                    readonly property real c1x: err ? x1 : x1 + dx
                    readonly property real c1y: err ? y1 + Math.max(40, Math.abs(y2 - y1) * 0.6) : y1
                    readonly property bool taken: {
                        if (board.mode !== "try") return true
                        const r = (board.editor.tryResult.nodes || {})[modelData.from]
                        return r ? (err ? r.failed > 0 : modelData.out === 1 ? r.no > 0 : r.out > 0) : false
                    }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        opacity: wireItem.taken ? 1 : 0.45
                        ShapePath {
                            strokeWidth: 2.6
                            strokeColor: wireItem.err ? (Tokens.mono ? Tokens.ink : Tokens.bad) : Tokens.kind(wireItem.modelData.kind)
                            fillColor: "transparent"
                            capStyle: ShapePath.RoundCap
                            strokeStyle: wireItem.taken && !wireItem.err ? ShapePath.SolidLine : ShapePath.DashLine
                            dashPattern: wireItem.err ? [2.6, 1.8] : [2.2, 2]
                            startX: wireItem.x1; startY: wireItem.y1
                            PathCubic { x: wireItem.x2; y: wireItem.y2; control1X: wireItem.c1x; control1Y: wireItem.c1y; control2X: wireItem.x2 - wireItem.dx; control2Y: wireItem.y2 }
                        }
                    }
                    // How many went along (a run), or a ✕ to take it away (a box picked)
                    Rectangle {
                        id: wireBadge
                        readonly property string count: board.wireCount(wireItem.modelData)
                        readonly property bool remover: count === "" && !board.editor.viewOnly
                                                        && (board.editor.selected === wireItem.modelData.from || board.editor.selected === wireItem.modelData.to)
                        visible: count !== "" || remover
                        x: (wireItem.x1 + wireItem.x2) / 2 - width / 2; y: (wireItem.y1 + wireItem.y2) / 2 - height / 2 + (wireItem.err ? 18 : 0)
                        width: count !== "" ? countText.implicitWidth + 14 : 18; height: 18
                        radius: Tokens.square ? 0 : 9
                        color: Tokens.mono ? Tokens.paper : count !== "" ? (wireItem.err ? Tokens.bad : Tokens.kind(wireItem.modelData.kind)) : Tokens.node
                        border.width: Tokens.mono || count === "" ? 1 : 0; border.color: Tokens.mono ? Tokens.ink : Tokens.nodeEdge
                        Text { id: countText; anchors.centerIn: parent; visible: parent.count !== ""; text: parent.count; color: Tokens.mono ? Tokens.ink : "#FFFFFF"; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.family: board.t.font }
                        PathIcon { anchors.centerIn: parent; visible: parent.remover; path: Icons.cross; size: 10; color: Theme.c.muted; lineWidth: 2.6 }
                        MouseArea { anchors.fill: parent; enabled: parent.remover; cursorShape: Qt.PointingHandCursor; onClicked: board.editor.disconnectWire(wireItem.modelData.from, wireItem.modelData.out, wireItem.modelData.to)
                                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Remove") }
                        HoverHandler { id: wireHover }
                        HoverTip {
                            target: wireBadge
                            hovered: wireHover.hovered
                            text: wireBadge.remover ? qsTr("Remove")
                                : wireItem.err ? qsTr("%1 didn’t work").arg(wireBadge.count) : qsTr("%1 went this way").arg(wireBadge.count)
                        }
                    }
                    // An If's no that this try didn't take: said in words
                    Rectangle {
                        visible: board.mode === "try" && !wireItem.taken && wireItem.modelData.out === 1
                        x: (wireItem.x1 + wireItem.x2) / 2 - width / 2 + 10; y: (wireItem.y1 + wireItem.y2) / 2 - height / 2
                        width: noText.implicitWidth + 14; height: 18
                        radius: Tokens.square ? 0 : 9
                        color: Tokens.node
                        border.width: 1; border.color: Theme.c.divider
                        Text { id: noText; anchors.centerIn: parent; text: qsTr("no: not taken by this file"); color: Theme.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.family: board.t.font }
                    }
                }
            }
            // The wire being drawn
            Shape {
                visible: board.wire !== null
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 2.6
                    readonly property bool err: board.wire !== null && board.wire.out === board.errPort
                    strokeColor: board.wire ? (err ? Tokens.bad : Tokens.kind(board.wire.kind)) : "transparent"
                    fillColor: "transparent"
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [2.4, 1.6]
                    startX: board.wire ? board.wire.x1 : 0; startY: board.wire ? board.wire.y1 : 0
                    PathCubic {
                        x: board.wireEnd.x; y: board.wireEnd.y
                        control1X: (board.wire ? board.wire.x1 : 0) + (parent.err ? 0 : 50); control1Y: (board.wire ? board.wire.y1 : 0) + (parent.err ? 50 : 0)
                        control2X: board.wireEnd.x - 30; control2Y: board.wireEnd.y
                    }
                }
            }
            Rectangle {
                visible: board.wire !== null
                x: board.wireEnd.x - 7; y: board.wireEnd.y - 7
                width: 14; height: 14; radius: 7
                color: Tokens.node
                border.width: 2.5; border.color: board.wire ? (board.wire.out === board.errPort ? Tokens.bad : Tokens.kind(board.wire.kind)) : "transparent"
            }

            // Boxes
            Repeater {
                model: board.editor.nodes
                delegate: NodeBox {
                    required property var modelData
                    node: modelData
                    board: me
                    x: me.posOf(modelData.id).x
                    y: me.posOf(modelData.id).y
                    width: me.boxW; height: me.boxH
                    selected: me.editor.selected === modelData.id
                    foot: me.footOf(modelData.id)
                    badge: me.badgeOf(modelData.id)
                    hoverState: me.hoverTarget && me.hoverTarget.id === modelData.id ? (me.hoverTarget.ok ? "ok" : "bad") : ""
                    starterKind: (me.editor.starters[0] || {}).kind || "start"
                    workflowHue: me.editor.hue
                }
            }

            // A wire that didn't fit: why, and what would fit between
            Rectangle {
                visible: board.hint !== null
                x: board.hint ? board.hint.x - 20 : 0; y: board.hint ? board.hint.y : 0
                width: 230; height: hintCol.height + 18
                radius: Tokens.square ? 0 : 8
                color: Tokens.sheet
                border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : Tokens.warn
                Column {
                    id: hintCol
                    x: 10; y: 9; width: parent.width - 20
                    spacing: 7
                    Row {
                        spacing: 6
                        PathIcon { path: Icons.warn; size: 14; color: Tokens.toneInk("warn"); lineWidth: 2.2 }
                        Text { width: hintCol.width - 20; wrapMode: Text.Wrap; text: board.hint ? board.hint.why : ""; color: Theme.c.text; font.pixelSize: Theme.fs(12); font.family: board.t.font }
                    }
                    Row {
                        spacing: 6
                        PushButton {
                            visible: board.hint !== null && board.hint.suggest !== ""
                            primary: true
                            fontSize: 12
                            text: board.hint ? qsTr("Add %1 between").arg(board.hint.suggestTitle) : ""
                            onClicked: { board.editor.insertBetween(board.hint.from, board.hint.out, board.hint.to, board.hint.suggest); board.hint = null }
                        }
                        PushButton { fontSize: 12; text: qsTr("OK"); onClicked: board.hint = null }
                    }
                }
            }

            // Let go in empty space: the actions that take it
            Picker {
                visible: board.pick !== null
                x: board.pick ? Math.min(board.pick.x + 14, canvas.width - width - 10) : 0
                y: board.pick ? Math.max(8, board.pick.y - 30) : 0
                kind: board.pick ? board.pick.kind : "files"
                onChosen: (action) => {
                    const p = board.pick
                    board.editor.addAfter(p.from, p.out, action, p.x, p.y - 50)
                    board.cancelPick()
                }
                onClosed: board.cancelPick()
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; y: 4; height: parent.height - 8 }
    ScrollBar { flickable: flick; horizontal: true; anchors.bottom: parent.bottom; x: 4; width: parent.width - 8 }

    // ---- zoom, tidy, a note; what the colours mean ---------------------------------------------------
    Row {
        x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        spacing: 5
        Rectangle {
            width: zoomRow.width + 8; height: 28
            radius: Tokens.square ? 0 : Theme.t.pRadius
            color: Theme.c.sBg; border.width: 1; border.color: Theme.c.sBorder
            Row {
                id: zoomRow
                x: 4; anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Item {
                    id: zoomOutButton
                    property string command: "zoomOut"
                    width: 22; height: 22
                    PathIcon { anchors.centerIn: parent; path: Icons.minus; size: 14; color: Theme.c.sText }
                    MouseArea { id: zoomOutMouse; anchors.fill: parent; hoverEnabled: true; onClicked: board.app.run("zoomOut"); Accessible.name: qsTr("Zoom out"); Accessible.role: Accessible.Button }
                    HoverTip { target: zoomOutButton; hovered: zoomOutMouse.containsMouse; commands: board.app.commandList; command: zoomOutButton.command; text: qsTr("Zoom out") }
                }
                Text { anchors.verticalCenter: parent.verticalCenter; width: 38; horizontalAlignment: Text.AlignHCenter; text: Math.round(board.zoom * 100) + "%"; color: Theme.c.sText; font.pixelSize: Theme.fs(11.5); font.family: board.t.font }
                Item {
                    id: zoomInButton
                    property string command: "zoomIn"
                    width: 22; height: 22
                    PathIcon { anchors.centerIn: parent; path: Icons.plus; size: 14; color: Theme.c.sText }
                    MouseArea { id: zoomInMouse; anchors.fill: parent; hoverEnabled: true; onClicked: board.app.run("zoomIn"); Accessible.name: qsTr("Zoom in"); Accessible.role: Accessible.Button }
                    HoverTip { target: zoomInButton; hovered: zoomInMouse.containsMouse; commands: board.app.commandList; command: zoomInButton.command; text: qsTr("Zoom in") }
                }
            }
        }
        PushButton { text: qsTr("Tidy up"); fontSize: 12; enabled: !board.editor.viewOnly; property string command: "tidy"; onClicked: board.app.run(command) }
        PushButton { text: qsTr("Note"); fontSize: 12; enabled: !board.editor.viewOnly; property string command: "note"; onClicked: board.addNoteHere() }
    }
    Rectangle {
        anchors.right: parent.right; anchors.rightMargin: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        width: legendRow.width + 18; height: 22
        radius: Tokens.square ? 0 : 11
        color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(30 / 255, 30 / 255, 33 / 255, 0.85) : Tokens.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.85)
        border.width: 1; border.color: Tokens.line
        Row {
            id: legendRow
            anchors.centerIn: parent
            spacing: 10
            Repeater {
                model: ["pictures", "pdf", "files", "text"]
                delegate: Row {
                    required property string modelData
                    spacing: 4
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: Tokens.square ? 0 : 5; color: Tokens.kind(modelData); border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink }
                    Text { text: Tokens.kindName(modelData); color: Theme.c.muted; font.pixelSize: Theme.fs(11); font.family: board.t.font }
                }
            }
        }
    }

    // What isn't joined up yet, said on the board itself
    Text {
        visible: board.editor.nodes.length <= 1 && !board.editor.viewOnly
        anchors.centerIn: parent
        text: qsTr("Drag an action from the sidebar onto the board, or drag from the start’s plug.")
        color: Theme.c.muted; font.pixelSize: Theme.fs(13); font.family: board.t.font
    }
}
