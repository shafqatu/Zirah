import QtQuick
import Zirah.Ui
import Zirah.Print

// A sheet of paper on the print sheet's stage, with the pages it carries
// (one, two or four to a side), drawn the same in every theme: it's paper.
// A tag on its top edge says which sheet it is. Children go on the paper
// (the blank paper of an app that makes its pages later).
Item {
    id: paper
    property PrintPages pages: null
    property var pagesHere: []          // page indices, in order
    property real pageShape: 0.7        // a page's width / height
    property int perSheet: 1
    property bool grey: false
    property string tag: ""
    default property alias content: holder.data

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property var cells: {
        const out = []
        const pad = perSheet > 1 ? Math.round(width * 0.025) : 0
        if (perSheet === 2) {
            const across = width >= height
            for (let i = 0; i < 2; ++i)
                out.push(across ? { x: pad + i * (width - pad) / 2, y: pad, w: (width - 3 * pad) / 2, h: height - 2 * pad }
                                : { x: pad, y: pad + i * (height - pad) / 2, w: width - 2 * pad, h: (height - 3 * pad) / 2 })
        } else if (perSheet === 4) {
            for (let r = 0; r < 2; ++r)
                for (let col = 0; col < 2; ++col)
                    out.push({ x: pad + col * (width - pad) / 2, y: pad + r * (height - pad) / 2, w: (width - 3 * pad) / 2, h: (height - 3 * pad) / 2 })
        } else {
            out.push({ x: 0, y: 0, w: width, h: height })
        }
        return out
    }

    // Its shadow: soft, or Mono's hard one
    Rectangle {
        visible: !paper.mono
        x: 0; y: paper.dark ? 8 : 6; width: parent.width; height: parent.height
        color: paper.dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
        radius: 2
    }
    Rectangle {
        visible: paper.mono
        x: 3; y: 3; width: parent.width; height: parent.height
        color: "#000000"
    }
    Rectangle {
        anchors.fill: parent
        color: "#FFFFFF"
        border.width: 1
        border.color: paper.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14)
    }
    Repeater {
        model: Math.min(paper.pagesHere.length, paper.cells.length)
        delegate: Item {
            id: cellItem
            required property int index
            readonly property var cell: paper.cells[index]
            readonly property real fit: Math.min(cell.w / paper.pageShape, cell.h)
            x: cell.x + (cell.w - fit * paper.pageShape) / 2
            y: cell.y + (cell.h - fit) / 2
            width: fit * paper.pageShape; height: fit
            Rectangle {
                anchors.fill: parent
                visible: paper.perSheet > 1
                color: "transparent"
                border.width: 1; border.color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
            }
            PrintPage {
                anchors.fill: parent
                pages: paper.pages
                index: paper.pagesHere[cellItem.index] ?? 0
                grey: paper.grey
            }
        }
    }
    Item {
        id: holder
        anchors.fill: parent
    }
    Rectangle {
        visible: paper.tag !== ""
        anchors.right: parent.right; anchors.rightMargin: 8
        y: -11
        height: 20
        width: tagText.implicitWidth + 16
        radius: paper.t.appRadius === 0 ? 0 : 10
        color: paper.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.78)
        Text {
            id: tagText
            anchors.centerIn: parent
            text: paper.tag
            color: "#FFFFFF"
            font.family: paper.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        }
    }
}
