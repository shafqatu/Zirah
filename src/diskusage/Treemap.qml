import QtQuick
import Zirah.Ui

// Boxes as big as what they hold: the list is split in two halves of
// similar size along the longer side, again and again.
Item {
    id: map
    property var items: []            // [{ name, size, sizeText, dir }], biggest first
    property var colorFor: function (index) { return "#2563EB" }
    signal opened(var item)
    readonly property var c: Theme.c
    readonly property var cells: {
        const out = []
        const list = items.map((it, i) => Object.assign({ index: i }, it)).filter(it => it.size > 0)
        function layout(part, x, y, w, h) {
            if (!part.length) return
            if (part.length === 1) { out.push(Object.assign({ x: x, y: y, w: w, h: h }, part[0])); return }
            const total = part.reduce((a, b) => a + b.size, 0)
            let acc = 0, cut = 0
            for (; cut < part.length - 1; ++cut) { if (acc + part[cut].size > total / 2 && cut > 0) break; acc += part[cut].size }
            if (cut === 0) { acc = part[0].size; cut = 1 }
            const frac = acc / total
            if (w >= h) { layout(part.slice(0, cut), x, y, w * frac, h); layout(part.slice(cut), x + w * frac, y, w - w * frac, h) }
            else { layout(part.slice(0, cut), x, y, w, h * frac); layout(part.slice(cut), x, y + h * frac, w, h - h * frac) }
        }
        layout(list, 0, 0, width, height)
        return out
    }

    // Empty: a soft well
    Rectangle {
        anchors.fill: parent
        visible: map.cells.length === 0
        radius: map.c.square ? 0 : 8
        color: map.c.segBg; border.width: 1; border.color: map.c.mono ? map.c.text : map.c.divider
    }
    // Tiles with a little air between them, rounded where the theme is
    Repeater {
        model: map.cells
        delegate: Rectangle {
            id: cell
            required property var modelData
            readonly property var col: map.colorFor(modelData.index)
            readonly property bool roomy: width > 70 && height > 34
            readonly property real air: map.c.mono ? 0 : 1.5
            x: Math.round(modelData.x + air); y: Math.round(modelData.y + air)
            width: Math.max(1, Math.round(modelData.x + modelData.w - air) - Math.round(modelData.x + air))
            height: Math.max(1, Math.round(modelData.y + modelData.h - air) - Math.round(modelData.y + air))
            radius: map.c.square ? 0 : Math.min(6, width / 4, height / 4)
            color: mouse.containsMouse && modelData.dir ? Qt.lighter(col.bg, 1.12) : col.bg
            border.width: map.c.mono || map.c.square ? 1 : 0
            border.color: map.c.mono ? map.c.text : Qt.darker(col.bg, 1.35)
            clip: true
            Accessible.role: modelData.dir ? Accessible.Button : Accessible.StaticText
            Accessible.name: modelData.name + ": " + modelData.sizeText
            Column {
                visible: cell.roomy
                x: 8; y: 6
                width: parent.width - 16
                Text { width: parent.width; elide: Text.ElideRight; text: cell.modelData.name; color: cell.col.fg; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { text: cell.modelData.sizeText; color: cell.col.fg; opacity: 0.9; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: cell.modelData.dir ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: if (cell.modelData.dir) map.opened(cell.modelData)
            }
            // A small tile shows no words: its name and size in a tip
            HoverTip { target: cell; hovered: !cell.roomy && mouse.containsMouse; text: cell.Accessible.name }
        }
    }
}
