import QtQuick
import Zirah.Ui
import Zirah.Draw
import "EditorIcons.js" as EIcons

// Copy text, over the picture: a box around each line found. Click a line
// to copy it, or drag across lines to copy them together; "Copied" shows
// beside what went to the clipboard. The wheel still scrolls and zooms the
// picture underneath.
Item {
    id: overlay
    required property var editor
    required property DrawCanvas canvas
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property var lines: editor.ocrLines
    // Follows the canvas's zoom and scroll
    readonly property real zoom: canvas.zoom
    readonly property real ox: canvas.originX
    readonly property real oy: canvas.originY
    readonly property real pad: Math.max(2, 3 * zoom)

    function itemRect(l) {
        return Qt.rect(ox + l.x * zoom - pad, oy + l.y * zoom - pad, l.w * zoom + 2 * pad, l.h * zoom + 2 * pad)
    }
    // The line under a point, or the nearest one above or below it
    function lineAt(x, y, nearest) {
        let best = -1, bestDist = 1e9
        for (let i = 0; i < lines.length; ++i) {
            const r = itemRect(lines[i])
            if (x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height) return i
            if (!nearest) continue
            const dy = y < r.y ? r.y - y : (y > r.y + r.height ? y - r.y - r.height : 0)
            const dx = x < r.x ? r.x - x : (x > r.x + r.width ? x - r.x - r.width : 0)
            const d = dy * 4 + dx
            if (d < bestDist) { bestDist = d; best = i }
        }
        return best
    }

    Repeater {
        model: overlay.lines
        delegate: Rectangle {
            id: box
            required property var modelData
            required property int index
            readonly property bool on: index >= overlay.editor.selFrom && index <= overlay.editor.selTo
            readonly property rect r: overlay.itemRect(modelData)
            x: r.x; y: r.y; width: r.width; height: r.height
            radius: 3
            color: overlay.mono ? "transparent" : (on ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.38) : Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.14))
            border.width: on ? 2 : 1
            border.color: overlay.mono ? "#000000" : (on ? "#60A5FA" : Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.6))
            // One-bit: a white line inside the black, so it shows on any picture
            Rectangle {
                visible: overlay.mono
                anchors.fill: parent; anchors.margins: parent.border.width
                radius: 2
                color: "transparent"
                border.width: 1
                border.color: "#FFFFFF"
            }
        }
    }

    // What was copied
    Rectangle {
        id: copied
        visible: overlay.editor.copiedFrom >= 0 && overlay.editor.copiedFrom < overlay.lines.length
        readonly property rect first: visible ? overlay.itemRect(overlay.lines[overlay.editor.copiedFrom]) : Qt.rect(0, 0, 0, 0)
        readonly property real rightEdge: {
            let r = 0
            if (!visible) return 0
            for (let i = overlay.editor.copiedFrom; i <= overlay.editor.copiedTo && i < overlay.lines.length; ++i) {
                const b = overlay.itemRect(overlay.lines[i])
                r = Math.max(r, b.x + b.width)
            }
            return r
        }
        x: Math.min(rightEdge + 8, overlay.width - width - 6)
        y: first.y + Math.max(0, (first.height - height) / 2)
        width: copiedRow.implicitWidth + 16
        height: 22
        radius: Theme.c.square ? 0 : 5
        color: overlay.mono ? "#000000" : "#15803D"
        border.width: overlay.mono ? 1 : 0
        border.color: "#FFFFFF"
        Row {
            id: copiedRow
            anchors.centerIn: parent
            spacing: 5
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.8; path: EIcons.check; color: "#FFFFFF" }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Copied")
                color: "#FFFFFF"
                font.family: overlay.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        property int from: -1
        cursorShape: overlay.lineAt(mouseX, mouseY, false) >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
        hoverEnabled: true
        onPressed: (e) => {
            from = overlay.lineAt(e.x, e.y, false)
            if (from < 0) { overlay.editor.pickLines(-1, -1, false); overlay.editor.selFrom = overlay.editor.selTo = -1; return }
            overlay.editor.pickLines(from, from, false)
        }
        onPositionChanged: (e) => {
            if (!pressed || from < 0) return
            const to = overlay.lineAt(e.x, e.y, true)
            if (to >= 0) overlay.editor.pickLines(from, to, false)
        }
        onReleased: {
            if (from >= 0) overlay.editor.copySelectedText()
            from = -1
            overlay.canvas.forceActiveFocus()
        }
    }
}
