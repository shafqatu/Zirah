import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "palette.js" as Pal

// The board as drawn on the Ludo board: 15 × 15 squares, the four yards in
// the corners, the track of 52 round the middle, each colour's lane of five
// to home, stars on the safe squares, and the pieces (with their shapes) on
// it. A piece of the seat at this computer that can move has a ring; a click
// (or the keys, from the window) moves it.
Item {
    id: board
    property var game: ({})          // the state, as the host sends it
    property var lu
    property bool interactive: false  // a seat at this computer has the turn
    property int lit: -1              // the piece the keys are on
    property int hovered: -1
    signal pick(int piece)
    implicitWidth: 600
    implicitHeight: 600
    readonly property real q: width / 15          // one square
    readonly property real f: q / 40              // the design's pixel
    readonly property real corner: lu ? lu.boardR * f : 0
    readonly property int turn: game.turn !== undefined ? game.turn : -1
    readonly property int mover: game.mover !== undefined ? game.mover : turn
    // What can move, and where to: the one dice's, or the picked roll's (Main.qml)
    property var movable: game.movable || []
    property var targets: game.targets || []
    readonly property var place: game.place || [[-1, -1, -1, -1], [-1, -1, -1, -1], [-1, -1, -1, -1], [-1, -1, -1, -1]]
    readonly property var seats: game.seats || []
    readonly property int count: game.pieces || 4

    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Ludo board")

    function rect(r, c) { return "M" + (c * q) + " " + (r * q) + "h" + q + "v" + q + "h" + (-q) + "z" }
    function circle(cx, cy, r) { return "M" + (cx - r) + " " + cy + "a" + r + " " + r + " 0 1 0 " + (2 * r) + " 0a" + r + " " + r + " 0 1 0 " + (-2 * r) + " 0z" }
    function robotFor(c) {
        const s = seats[c] || {}
        return s.kind === "computer" || (s.kind === "nearby" && s.connected === false) || (c === turn && game.computer === true && game.slow === true)
    }

    // ---- the board itself (only its size and look change it) ----
    Rectangle {
        anchors.fill: parent
        radius: board.corner
        color: board.lu ? board.lu.board : "white"
    }
    // The yards, each with one rounded corner where the board's is
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: board.lu ? board.lu[0].fill : "red"; strokeColor: "transparent"; strokeWidth: 0
            PathSvg { path: { const q = board.q, R = board.corner; return "M0 " + R + "A" + R + " " + R + " 0 0 1 " + R + " 0H" + (6 * q) + "V" + (6 * q) + "H0Z" } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[1].fill : "green"; strokeColor: "transparent"; strokeWidth: 0
            PathSvg { path: { const q = board.q, R = board.corner; return "M" + (9 * q) + " 0H" + (15 * q - R) + "A" + R + " " + R + " 0 0 1 " + (15 * q) + " " + R + "V" + (6 * q) + "H" + (9 * q) + "Z" } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[2].fill : "yellow"; strokeColor: "transparent"; strokeWidth: 0
            PathSvg { path: { const q = board.q, R = board.corner; return "M" + (9 * q) + " " + (9 * q) + "H" + (15 * q) + "V" + (15 * q - R) + "A" + R + " " + R + " 0 0 1 " + (15 * q - R) + " " + (15 * q) + "H" + (9 * q) + "Z" } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[3].fill : "blue"; strokeColor: "transparent"; strokeWidth: 0
            PathSvg { path: { const q = board.q, R = board.corner; return "M0 " + (9 * q) + "H" + (6 * q) + "V" + (15 * q) + "H" + R + "A" + R + " " + R + " 0 0 1 0 " + (15 * q - R) + "Z" } }
        }
    }
    Repeater {
        model: 4
        delegate: Item {
            id: yard
            required property int index
            readonly property var at: Pal.YARD[index]
            x: at[1] * board.q; y: at[0] * board.q
            width: 6 * board.q; height: width
            Rectangle {
                x: 30 * board.f; y: 30 * board.f; width: 180 * board.f; height: width
                radius: board.lu ? board.lu.innerR * board.f : 0
                color: board.lu ? board.lu.board : "white"
                border.color: board.lu ? board.lu[yard.index].tokLine : "black"
                border.width: 1.5
            }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: board.lu ? board.lu[yard.index].soft : "white"
                    strokeColor: board.lu ? board.lu[yard.index].spotLine : "black"
                    strokeWidth: 1.6
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [1.9, 1.9]
                    PathSvg {
                        path: Pal.SPOTS.map(s => board.circle(s[0] * board.f, s[1] * board.f, 24 * board.f)).join(" ")
                    }
                }
            }
            Glyph {
                x: 120 * board.f - width / 2; y: 120 * board.f - height / 2
                colour: yard.index
                s: 26 * board.f
                fill: board.lu ? board.lu[yard.index].mark : "grey"
            }
        }
    }
    // The track and lanes
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: board.lu ? board.lu.cell : "white"
            strokeColor: board.lu ? board.lu.line : "grey"
            strokeWidth: 1
            PathSvg {
                path: {
                    let d = ""
                    for (let i = 0; i < 52; ++i) if (Pal.START.indexOf(i) < 0) d += board.rect(Pal.TRACK[i][0], Pal.TRACK[i][1])
                    return d
                }
            }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[0].lane : "red"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: { let d = board.rect(Pal.TRACK[Pal.START[0]][0], Pal.TRACK[Pal.START[0]][1]); for (let s = 1; s <= 5; ++s) { const c = Pal.lane(0, s); d += board.rect(c[0], c[1]) } return d } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[1].lane : "green"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: { let d = board.rect(Pal.TRACK[Pal.START[1]][0], Pal.TRACK[Pal.START[1]][1]); for (let s = 1; s <= 5; ++s) { const c = Pal.lane(1, s); d += board.rect(c[0], c[1]) } return d } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[2].lane : "yellow"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: { let d = board.rect(Pal.TRACK[Pal.START[2]][0], Pal.TRACK[Pal.START[2]][1]); for (let s = 1; s <= 5; ++s) { const c = Pal.lane(2, s); d += board.rect(c[0], c[1]) } return d } }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[3].lane : "blue"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: { let d = board.rect(Pal.TRACK[Pal.START[3]][0], Pal.TRACK[Pal.START[3]][1]); for (let s = 1; s <= 5; ++s) { const c = Pal.lane(3, s); d += board.rect(c[0], c[1]) } return d } }
        }
        // The stars: safe squares
        ShapePath {
            fillColor: "transparent"
            strokeColor: board.lu ? board.lu.star : "grey"
            strokeWidth: 1.8 * Math.max(0.7, board.f)
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: {
                    let d = ""
                    for (const i of Pal.STARS) {
                        const cx = (Pal.TRACK[i][1] + 0.5) * board.q, cy = (Pal.TRACK[i][0] + 0.5) * board.q
                        for (let k = 0; k < 10; ++k) {
                            const a = -Math.PI / 2 + k * Math.PI / 5, rr = (k % 2 === 0 ? 11.5 : 4.8) * board.f
                            d += (k === 0 ? "M" : "L") + (cx + rr * Math.cos(a)) + " " + (cy + rr * Math.sin(a))
                        }
                        d += "z"
                    }
                    return d
                }
            }
        }
        // The middle: each colour's triangle, where its pieces come home
        ShapePath {
            fillColor: board.lu ? board.lu[0].fill : "red"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: "M" + 6 * board.q + " " + 6 * board.q + "L" + 6 * board.q + " " + 9 * board.q + "L" + 7.5 * board.q + " " + 7.5 * board.q + "z" }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[1].fill : "green"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: "M" + 6 * board.q + " " + 6 * board.q + "L" + 9 * board.q + " " + 6 * board.q + "L" + 7.5 * board.q + " " + 7.5 * board.q + "z" }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[2].fill : "yellow"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: "M" + 9 * board.q + " " + 6 * board.q + "L" + 9 * board.q + " " + 9 * board.q + "L" + 7.5 * board.q + " " + 7.5 * board.q + "z" }
        }
        ShapePath {
            fillColor: board.lu ? board.lu[3].fill : "blue"; strokeColor: board.lu ? board.lu.line : "grey"; strokeWidth: 1
            PathSvg { path: "M" + 6 * board.q + " " + 9 * board.q + "L" + 9 * board.q + " " + 9 * board.q + "L" + 7.5 * board.q + " " + 7.5 * board.q + "z" }
        }
    }
    // Each lane's shapes, and the arrow out of each start square
    Repeater {
        model: 20
        delegate: Glyph {
            required property int index
            readonly property int colour_: Math.floor(index / 5)
            readonly property var cell: Pal.lane(colour_, index % 5 + 1)
            colour: colour_
            s: 11 * board.f
            x: (cell[1] + 0.5) * board.q - width / 2
            y: (cell[0] + 0.5) * board.q - height / 2
            fill: board.lu ? board.lu[colour_].laneGlyph : "black"
        }
    }
    Repeater {
        model: 4
        delegate: Item {
            id: arrow
            required property int index
            readonly property var cell: Pal.TRACK[Pal.START[index]]
            x: cell[1] * board.q; y: cell[0] * board.q
            width: board.q; height: board.q
            rotation: index * 90
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: board.lu ? board.lu[arrow.index].laneGlyph : "black"
                    strokeWidth: 2.6 * board.f
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M" + 12 * board.f + " " + 20 * board.f + "h" + 16 * board.f + "M" + 22 * board.f + " " + 14 * board.f + "l" + 6 * board.f + " " + 6 * board.f + "l" + (-6 * board.f) + " " + 6 * board.f }
                }
            }
        }
    }
    Rectangle {
        x: 6 * board.q; y: 6 * board.q; width: 3 * board.q; height: width
        color: "transparent"
        border.color: board.lu ? board.lu.line : "grey"
        border.width: 1
    }

    // ---- where a move goes: the square it lands on, and the way there ----
    readonly property int shown: hovered >= 0 ? hovered : lit
    Repeater {
        model: board.interactive ? board.movable.length : 0
        delegate: Rectangle {
            required property int index
            readonly property int piece: board.movable[index]
            readonly property var at: Pal.where(board.mover, piece, board.targets[index])
            visible: !at.home
            x: (at.x - 0.5) * board.q + 2 * board.f; y: (at.y - 0.5) * board.q + 2 * board.f
            width: 36 * board.f; height: width
            radius: board.lu ? board.lu.cellR * board.f : 0
            color: board.lu ? board.lu.hiWash : "transparent"
            border.color: board.lu ? board.lu.hi : "blue"
            border.width: piece === board.shown ? 2.6 : 1.4
            opacity: board.shown < 0 || piece === board.shown ? 1 : 0.55
        }
    }
    Shape {
        anchors.fill: parent
        visible: board.interactive && board.shown >= 0 && board.movable.indexOf(board.shown) >= 0
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: board.lu ? board.lu.hi : "blue"
            strokeWidth: 3 * Math.max(0.7, board.f)
            strokeStyle: ShapePath.DashLine
            dashPattern: [0.7, 2]
            capStyle: ShapePath.RoundCap
            PathSvg {
                path: {
                    const i = board.movable.indexOf(board.shown)
                    if (i < 0) return ""
                    const from = board.place[board.mover][board.shown], to = board.targets[i]
                    const pts = Pal.path(board.mover, from, to)
                    const start = Pal.where(board.mover, board.shown, from)
                    let d = "M" + start.x * board.q + " " + start.y * board.q
                    for (const p of pts) d += "L" + p.x * board.q + " " + p.y * board.q
                    if (to >= 56) { const h = Pal.where(board.mover, board.shown, 56); d += "L" + h.x * board.q + " " + h.y * board.q }
                    return d
                }
            }
        }
    }

    // ---- the pieces ----
    // Pieces on one square stand side by side
    readonly property var spots: {
        const out = {}, groups = {}
        for (let c = 0; c < 4; ++c) {
            if (!seats[c] || seats[c].kind === "empty") continue
            for (let p = 0; p < count; ++p) {
                const pl = place[c] ? place[c][p] : -1
                const w = Pal.where(c, p, pl === undefined ? -1 : pl)
                const key = pl < 0 || pl >= 56 ? "own" + c + "/" + p : Math.round(w.x * 2) + "," + Math.round(w.y * 2)
                ;(groups[key] = groups[key] || []).push(c * 4 + p)
                out[c * 4 + p] = w
            }
        }
        for (const key in groups) {
            const g = groups[key]
            if (g.length < 2) continue
            g.forEach((id, k) => { out[id] = { x: out[id].x + (k - (g.length - 1) / 2) * 0.24, y: out[id].y + (k % 2 ? 0.1 : -0.1), home: out[id].home, small: true } })
        }
        return out
    }
    Repeater {
        model: 16
        delegate: Token {
            id: piece
            required property int index
            readonly property int colour_: Math.floor(index / 4)
            readonly property int pieceNo: index % 4
            readonly property var spot: board.spots[index]
            readonly property bool canMove: board.interactive && colour_ === board.mover && board.movable.indexOf(pieceNo) >= 0
            visible: spot !== undefined
            colour: colour_
            lu: board.lu
            r: (spot && spot.home ? 9.5 : spot && spot.small ? 12 : 15) * board.f
            ring: canMove
            lit: canMove && board.shown === pieceNo
            robot: board.robotFor(colour_)
            x: (spot ? spot.x : 0) * board.q - width / 2
            y: (spot ? spot.y : 0) * board.q - height / 2
            z: canMove ? 3 : 2
            Behavior on x { enabled: !Theme.reduceMotion; NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
            Behavior on y { enabled: !Theme.reduceMotion; NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
            Accessible.role: piece.canMove ? Accessible.Button : Accessible.Graphic
            Accessible.name: piece.canMove ? qsTr("Move this piece") : ""
            MouseArea {
                anchors.fill: parent
                enabled: piece.canMove
                hoverEnabled: true
                cursorShape: piece.canMove ? Qt.PointingHandCursor : Qt.ArrowCursor
                onEntered: board.hovered = piece.pieceNo
                onExited: if (board.hovered === piece.pieceNo) board.hovered = -1
                onClicked: { board.hovered = -1; board.pick(piece.pieceNo) }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: board.corner
        color: "transparent"
        border.color: board.lu ? board.lu.frame : "grey"
        border.width: 2
    }
}
