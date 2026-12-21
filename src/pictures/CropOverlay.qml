import QtQuick
import Zirah.Ui
import Zirah.Pictures

// The crop frame over the turned, straightened picture (board step Crop):
// what's cut away dimmed, the thirds, corner handles; drag a corner or an edge
// to resize, inside to move. With a shape chosen, corners keep it.
Item {
    id: ov
    required property PictureView view
    property var ed: PicturesApp.editor
    property real ratio: 0          // width / height in picture pixels; 0 = free
    readonly property rect pic: view.pictureRect
    readonly property var c: ed.recipe.crop
    readonly property rect box: c ? Qt.rect(pic.x + c.x * pic.width, pic.y + c.y * pic.height, c.w * pic.width, c.h * pic.height) : pic

    // The dim outside, as four bands
    Rectangle { x: ov.pic.x; y: ov.pic.y; width: ov.pic.width; height: ov.box.y - ov.pic.y; color: Qt.rgba(0, 0, 0, 0.5) }
    Rectangle { x: ov.pic.x; y: ov.box.y + ov.box.height; width: ov.pic.width; height: ov.pic.y + ov.pic.height - y; color: Qt.rgba(0, 0, 0, 0.5) }
    Rectangle { x: ov.pic.x; y: ov.box.y; width: ov.box.x - ov.pic.x; height: ov.box.height; color: Qt.rgba(0, 0, 0, 0.5) }
    Rectangle { x: ov.box.x + ov.box.width; y: ov.box.y; width: ov.pic.x + ov.pic.width - x; height: ov.box.height; color: Qt.rgba(0, 0, 0, 0.5) }
    Rectangle {
        x: ov.box.x; y: ov.box.y; width: ov.box.width; height: ov.box.height
        color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.9)
        Repeater {
            model: 2
            delegate: Item {
                required property int index
                anchors.fill: parent
                Rectangle { x: parent.width * (index + 1) / 3; width: 1; height: parent.height; color: Qt.rgba(1, 1, 1, 0.55) }
                Rectangle { y: parent.height * (index + 1) / 3; height: 1; width: parent.width; color: Qt.rgba(1, 1, 1, 0.55) }
            }
        }
    }
    // Corner handles
    Repeater {
        model: [{ h: 0, v: 0 }, { h: 1, v: 0 }, { h: 0, v: 1 }, { h: 1, v: 1 }]
        delegate: Item {
            required property var modelData
            x: ov.box.x + modelData.h * ov.box.width - (modelData.h ? 19 : 3)
            y: ov.box.y + modelData.v * ov.box.height - (modelData.v ? 19 : 3)
            width: 22; height: 22
            Rectangle { x: modelData.h ? 0 : 0; y: modelData.v ? 19 : 0; width: 22; height: 3; color: "#FFFFFF" }
            Rectangle { x: modelData.h ? 19 : 0; y: 0; width: 3; height: 22; color: "#FFFFFF" }
        }
    }

    function frac(px, py) { return Qt.point((px - pic.x) / pic.width, (py - pic.y) / pic.height) }
    MouseArea {
        anchors.fill: parent
        preventStealing: true
        property string grab: ""
        property point start
        property rect startBox
        cursorShape: grab === "move" ? Qt.ClosedHandCursor : Qt.CrossCursor
        function edgeAt(x, y) {
            const b = ov.box, m = 14
            const l = Math.abs(x - b.x) < m, r = Math.abs(x - (b.x + b.width)) < m
            const t = Math.abs(y - b.y) < m, bo = Math.abs(y - (b.y + b.height)) < m
            const inX = x > b.x - m && x < b.x + b.width + m, inY = y > b.y - m && y < b.y + b.height + m
            let g = ""
            if (t && inX) g += "t"; if (bo && inX) g += "b"
            if (l && inY) g += "l"; if (r && inY) g += "r"
            if (g === "" && x > b.x && x < b.x + b.width && y > b.y && y < b.y + b.height) g = "move"
            return g
        }
        onPressed: (m) => { grab = edgeAt(m.x, m.y); start = Qt.point(m.x, m.y); startBox = ov.box }
        onPositionChanged: (m) => {
            if (!pressed || grab === "") return
            const dx = m.x - start.x, dy = m.y - start.y
            let x1 = startBox.x, y1 = startBox.y, x2 = startBox.x + startBox.width, y2 = startBox.y + startBox.height
            const P = ov.pic
            if (grab === "move") {
                const w = x2 - x1, h = y2 - y1
                x1 = Math.max(P.x, Math.min(P.x + P.width - w, x1 + dx)); y1 = Math.max(P.y, Math.min(P.y + P.height - h, y1 + dy))
                x2 = x1 + w; y2 = y1 + h
            } else {
                if (grab.indexOf("l") >= 0) x1 = Math.max(P.x, Math.min(x2 - 20, x1 + dx))
                if (grab.indexOf("r") >= 0) x2 = Math.min(P.x + P.width, Math.max(x1 + 20, x2 + dx))
                if (grab.indexOf("t") >= 0) y1 = Math.max(P.y, Math.min(y2 - 20, y1 + dy))
                if (grab.indexOf("b") >= 0) y2 = Math.min(P.y + P.height, Math.max(y1 + 20, y2 + dy))
                // A chosen shape: the height follows the width (in picture pixels)
                if (ov.ratio > 0 && grab.length === 2) {
                    const pxRatio = ov.ratio * (P.width / ov.view.imageSize.width) / (P.height / ov.view.imageSize.height)
                    const h = (x2 - x1) / pxRatio
                    if (grab.indexOf("t") >= 0) y1 = Math.max(P.y, y2 - h); else y2 = Math.min(P.y + P.height, y1 + h)
                }
            }
            const a = ov.frac(x1, y1), b = ov.frac(x2, y2)
            ov.ed.setCrop(a.x, a.y, b.x - a.x, b.y - a.y)
        }
        onReleased: { grab = ""; ov.ed.commit() }
    }
}
