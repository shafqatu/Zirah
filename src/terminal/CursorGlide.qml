import QtQuick
import Zirah.Ui
import Zirah.Terminal

// The cursor glides when it jumps (L6): a fading trail from where it was to
// where it is, so the eye follows it. Typing (one cell at a time) doesn't
// glide; nor does anything with Reduce motion.
Item {
    id: glide
    property TerminalView view: null
    property color colour: "white"
    property bool on: true
    property rect last: Qt.rect(0, 0, 0, 0)
    anchors.fill: parent

    Connections {
        target: glide.view
        function onCursorMoved() { glide.moved() }
    }
    function moved() {
        const r = view.cursorRect
        const from = last
        last = r
        if (!on || Theme.reduceMotion || !view.cursorShown || from.width === 0) return
        const dx = r.x - from.x, dy = r.y - from.y
        if (dy === 0 && Math.abs(dx) <= view.cellWidth * 1.5) return
        if (Math.abs(dx) + Math.abs(dy) > width + height) return
        if (dy === 0) {
            // Along the line: a streak that shrinks into the cursor
            trail.y = r.y; trail.height = r.height
            trail.x = Math.min(from.x, r.x); trail.width = Math.abs(dx) + r.width
            toX.from = trail.x; toX.to = r.x
            toW.from = trail.width; toW.to = r.width
            toY.from = r.y; toY.to = r.y
        } else {
            trail.x = from.x; trail.y = from.y; trail.width = r.width; trail.height = r.height
            toX.from = from.x; toX.to = r.x
            toW.from = r.width; toW.to = r.width
            toY.from = from.y; toY.to = r.y
        }
        run.restart()
    }

    Rectangle {
        id: trail
        color: glide.colour
        opacity: 0
        radius: 1
    }
    ParallelAnimation {
        id: run
        NumberAnimation { id: toX; target: trail; property: "x"; duration: 130; easing.type: Easing.OutCubic }
        NumberAnimation { id: toY; target: trail; property: "y"; duration: 130; easing.type: Easing.OutCubic }
        NumberAnimation { id: toW; target: trail; property: "width"; duration: 130; easing.type: Easing.OutCubic }
        NumberAnimation { target: trail; property: "opacity"; from: 0.42; to: 0; duration: 170; easing.type: Easing.InQuad }
    }
}
