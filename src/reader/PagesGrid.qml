import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// Pages as a grid: choose pages (Ctrl and Shift for several), drag them to
// a new place, turn, duplicate, delete, insert pages from other files, or
// save some as a new PDF. Double-click a page to read it.
Item {
    id: grid
    required property var pane
    required property var win
    readonly property var doc: pane.doc
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    property var chosen: [pane.currentPage]
    property int anchorPage: pane.currentPage
    // Dragging
    property int dragFrom: -1
    property int dropAt: -1
    property point dragPos: Qt.point(0, 0)

    function choose(i, modifiers) {
        if (modifiers & Qt.ControlModifier) {
            const c = chosen.slice()
            const at = c.indexOf(i)
            if (at >= 0 && c.length > 1) c.splice(at, 1); else if (at < 0) c.push(i)
            chosen = c
            anchorPage = i
        } else if ((modifiers & Qt.ShiftModifier) && anchorPage >= 0) {
            const c = []
            for (let k = Math.min(anchorPage, i); k <= Math.max(anchorPage, i); ++k) c.push(k)
            chosen = c
        } else {
            chosen = [i]
            anchorPage = i
        }
    }
    function result(r, what) {
        if (!r.ok) { win.toast(r.error); return false }
        if (what) win.note(what)
        return true
    }
    function rotate(deg) { result(doc.rotatePages(chosen, deg), "") }
    function duplicate() {
        const first = Math.min.apply(null, chosen)
        if (result(doc.duplicatePages(chosen), qsTr("Duplicated"))) chosen = [first + 1]
    }
    function remove() {
        if (chosen.length >= doc.pageCount) { win.toast(qsTr("A PDF needs at least one page.")); return }
        const n = chosen.length
        const go = () => { const first = Math.min.apply(null, chosen); if (result(doc.deletePages(chosen), n === 1 ? qsTr("Page deleted") : qsTr("%1 pages deleted").arg(n))) chosen = [Math.min(first, doc.pageCount - 1)] }
        go()
    }
    function insert() {
        const at = Math.max.apply(null, chosen) + 1
        win.chooser.openIn("pick", PdfApp.lastFolder, { title: qsTr("Insert Pages"), action: qsTr("Insert"), filter: "insert", multiple: true },
                           (paths) => { if (result(doc.insertFiles(paths, at), qsTr("Pages inserted"))) chosen = [at] })
    }
    function extract() {
        const sorted = chosen.slice().sort((a, b) => a - b)
        const name = sorted.length === 1 ? qsTr("%1, page %2.pdf").arg(PdfApp.baseName(doc.name)).arg(sorted[0] + 1)
                                         : qsTr("%1, pages.pdf").arg(PdfApp.baseName(doc.name))
        const folder = doc.untitled ? PdfApp.lastFolder : PdfApp.folderOf(doc.path)
        win.chooser.openIn("save", folder, { title: qsTr("Save Pages as a New PDF"), name: PdfApp.freeName(folder, name) }, (path) => {
            if (result(doc.extractPages(sorted, path), "")) win.openFiles([path])
        })
    }

    Rectangle { anchors.fill: parent; color: grid.pane.deskColor }

    // Actions for the chosen pages
    Rectangle {
        id: actions
        width: parent.width
        height: 46
        color: grid.t.cBg
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: grid.c.divider }
        Row {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: 110
                text: grid.chosen.length === 1 ? qsTr("Page %1").arg(grid.chosen[0] + 1) : qsTr("%1 pages").arg(grid.chosen.length)
                color: grid.c.text; font.family: grid.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            // (the window's commands, which act on the pages chosen here: its Page menu)
            PushButton { property string command: "rotateLeft"; text: qsTr("Rotate Left"); onClicked: grid.win.run(command) }
            PushButton { property string command: "rotate"; text: qsTr("Rotate Right"); onClicked: grid.win.run(command) }
            PushButton { property string command: "straighten"; text: qsTr("Straighten…"); enabled: grid.chosen.length === 1; onClicked: grid.win.run(command) }
            PushButton { property string command: "duplicatePages"; text: qsTr("Duplicate"); onClicked: grid.win.run(command) }
            PushButton { property string command: "deletePage"; text: qsTr("Delete"); enabled: grid.chosen.length < grid.doc.pageCount; onClicked: grid.win.run(command) }
            PushButton { property string command: "insertPages"; text: qsTr("Insert…"); onClicked: grid.win.run(command) }
            PushButton { property string command: "extractPages"; text: qsTr("Save as PDF…"); onClicked: grid.win.run(command) }
        }
        PushButton {
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Done")
            primary: true
            property string command: "pages"
            onClicked: grid.win.run(command)
        }
    }

    GridView {
        id: view
        anchors.top: actions.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left; anchors.right: parent.right
        anchors.margins: 12
        clip: true
        cellWidth: 184
        cellHeight: 236
        model: grid.doc.pageCount
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Pages")
        delegate: Item {
            id: cell
            required property int index
            readonly property var size: grid.pane.pageSizeAt(index)
            readonly property bool on: grid.chosen.indexOf(index) >= 0
            readonly property real w: Math.min(150, 190 * size.w / Math.max(1, size.h))
            readonly property real h: w * size.h / size.w
            width: view.cellWidth; height: view.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("Page %1").arg(index + 1)
            Accessible.selected: on
            opacity: grid.dragFrom >= 0 && on ? 0.45 : 1
            Rectangle {
                id: paper
                anchors.horizontalCenter: parent.horizontalCenter
                y: 8 + (190 - cell.h) / 2
                width: cell.w + 4; height: cell.h + 4
                color: "#FFFFFF"
                border.width: cell.on ? 3 : 1
                border.color: cell.on ? grid.c.accent : grid.t.sideBorder
                Image {
                    anchors.fill: parent
                    anchors.margins: cell.on ? 3 : 1
                    asynchronous: true
                    retainWhileLoading: true
                    smooth: true
                    readonly property real scale: Math.round(Math.max(0.2, 152 / cell.size.w) * grid.dpr * 20) / 20
                    source: "image://page/" + grid.doc.docId + "/" + cell.index + "/" + (grid.doc.revision >= 0 ? grid.doc.pageRevision(cell.index) : 0) + "/" + Math.round(scale * 1000)
                }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 206
                width: num.implicitWidth + 16; height: 20
                radius: grid.c.square ? 0 : 10
                color: cell.on ? grid.c.accent : "transparent"
                Text {
                    id: num
                    anchors.centerIn: parent
                    text: cell.index + 1
                    color: cell.on ? "#FFFFFF" : grid.c.text
                    font.family: grid.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            MouseArea {
                anchors.fill: parent
                property point pressAt
                onPressed: (e) => {
                    pressAt = Qt.point(e.x, e.y)
                    if (!cell.on || (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) grid.choose(cell.index, e.modifiers)
                }
                onPositionChanged: (e) => {
                    if (!pressed) return
                    if (grid.dragFrom < 0 && Math.abs(e.x - pressAt.x) + Math.abs(e.y - pressAt.y) > 10) grid.dragFrom = cell.index
                    if (grid.dragFrom < 0) return
                    const p = mapToItem(view.contentItem, e.x, e.y)
                    grid.dragPos = mapToItem(grid, e.x, e.y)
                    let i = view.indexAt(p.x, p.y)
                    if (i < 0) i = p.y > view.contentHeight - view.cellHeight ? grid.doc.pageCount - 1 : 0
                    const cx = (i % Math.max(1, Math.floor(view.width / view.cellWidth))) * view.cellWidth + view.cellWidth / 2
                    grid.dropAt = p.x > cx ? i + 1 : i
                }
                onReleased: {
                    if (grid.dragFrom >= 0 && grid.dropAt >= 0) {
                        const moving = grid.chosen.slice().sort((a, b) => a - b)
                        const before = grid.dropAt
                        let first = before
                        for (let k = 0; k < moving.length; ++k) if (moving[k] < before) --first
                        if (grid.result(grid.doc.movePages(moving, before), "")) {
                            const c = []
                            for (let k = 0; k < moving.length; ++k) c.push(first + k)
                            grid.chosen = c
                        }
                    } else if (!(grid.dragFrom >= 0)) {
                        grid.choose(cell.index, 0)
                    }
                    grid.dragFrom = -1
                    grid.dropAt = -1
                }
                onDoubleClicked: grid.pane.goToPage(cell.index, 0)
            }
        }
        // Where dropped pages will go
        Rectangle {
            visible: grid.dropAt >= 0
            readonly property int cols: Math.max(1, Math.floor(view.width / view.cellWidth))
            readonly property int at: Math.min(grid.dropAt, grid.doc.pageCount)
            x: (at % cols === 0 && at > 0 && at === grid.doc.pageCount ? cols : at % cols) * view.cellWidth - 2
            y: Math.floor((at === grid.doc.pageCount && at % cols === 0 && at > 0 ? at - 1 : at) / cols) * view.cellHeight + 8
            width: 4; height: 196
            color: grid.c.accent
        }
        ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    Keys.onDeletePressed: grid.remove()
    Component.onCompleted: forceActiveFocus()
}
