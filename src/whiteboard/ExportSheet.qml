import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Export (board WhiteboardMore › Export): PNG, SVG or PDF; the page shown (the
// whole board, when it has one page), the selection, or frames or every page as PDF pages; paper or see-through; light or dark;
// 1× to 3×; and a PNG that carries the board inside it.
Sheet {
    id: sheet
    property BoardCanvas canvas
    title: qsTr("Export")
    subtitle: WhiteboardApp.board.name
    cardWidth: 620

    readonly property var st: WhiteboardApp.settings
    readonly property string format: st.exportFormat || "png"
    readonly property bool hasSelection: canvas && canvas.selectionCount > 0
    readonly property int frameCount: WhiteboardApp.board.slideCount
    readonly property int pageCount: WhiteboardApp.board.pageCount
    readonly property string what: {
        const w = st.exportWhat || "board"
        if (w === "selection" && !hasSelection) return "board"
        if (w === "frames" && (format !== "pdf" || frameCount === 0)) return "board"
        if (w === "pages" && (format !== "pdf" || pageCount < 2)) return "board"
        return w
    }
    readonly property var options: ({ format: format, what: what, background: st.exportBackground || "paper",
                                      paper: st.exportPaper || "light", size: st.exportSize || 2, embed: st.exportEmbed !== false })
    property var info: ({})
    function refresh() { if (visible) info = WhiteboardApp.exportInfo(options) }
    onOptionsChanged: infoTimer.restart()
    onVisibleChanged: refresh()
    Timer { id: infoTimer; interval: 250; onTriggered: sheet.refresh() }
    function sizeText(bytes) {
        if (bytes < 1024 * 1024) return qsTr("about %1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
        return qsTr("about %1 MB").arg((bytes / 1024 / 1024).toFixed(1))
    }

    // What it will look like
    Rectangle {
        width: parent.width; height: 170
        radius: Tokens.square ? 0 : 8
        color: sheet.options.background === "clear" ? "transparent" : (sheet.options.paper === "dark" ? "#171D29" : "#FFFFFF")
        border.width: 1; border.color: Tokens.line
        // See-through shows a check pattern behind
        Image {
            visible: sheet.options.background === "clear"
            anchors.fill: parent; anchors.margins: 1
            fillMode: Image.Tile
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAIUlEQVR42mN49OLDf3yYEGAYNWBYGEBIASELRg0YFgYAADW82q5EHQv4AAAAAElFTkSuQmCC"
        }
        BoardThumb {
            anchors.fill: parent
            board: WhiteboardApp.board
            only: sheet.what === "selection" ? sheet.canvas.selection : []
            frameId: sheet.what === "frames" && sheet.frameCount > 0 ? WhiteboardApp.board.firstSlide : 0
            page: sheet.what === "pages" ? WhiteboardApp.board.pages[0].key : WhiteboardApp.board.page
            paper: false
            darkPaper: sheet.options.paper === "dark"
            padding: 12
            normalFont: Theme.t.font
            handFont: WhiteboardApp.handFont
        }
    }

    Repeater {
        model: [
            { key: "exportFormat", label: qsTr("Format"), value: sheet.format,
              opts: [["PNG", "png"], ["SVG", "svg"], ["PDF", "pdf"]] },
            { key: "exportWhat", label: qsTr("What"), value: sheet.what,
              opts: sheet.pageCount > 1
                    ? [[qsTr("This page"), "board"], [qsTr("Every page"), "pages"], [qsTr("Selection"), "selection"], [qsTr("Frames as pages"), "frames"]]
                    : [[qsTr("Whole board"), "board"], [qsTr("Selection"), "selection"], [qsTr("Frames as pages"), "frames"]] },
            { key: "exportBackground", label: qsTr("Background"), value: sheet.options.background,
              opts: [[qsTr("Paper"), "paper"], [qsTr("See-through"), "clear"]] },
            { key: "exportPaper", label: qsTr("Paper"), value: sheet.options.paper,
              opts: [[qsTr("Light", "colour schemes: light, not dark"), "light"], [qsTr("Dark"), "dark"]] },
            { key: "exportSize", label: qsTr("Size"), value: sheet.options.size,
              opts: [["1×", 1], ["2×", 2], ["3×", 3]] }
        ]
        delegate: StyleRow {
            id: row
            required property var modelData
            label: modelData.label
            width: sheet.card.width - 2 * sheet.card.padding
            Choice {
                width: parent.width
                cellHeight: 26
                enabled: row.modelData.key !== "exportSize" || sheet.format === "png"
                options: row.modelData.opts.map(([label, value]) => ({ label: label, value: value }))
                current: row.modelData.value
                onPicked: (v) => {
                    if (row.modelData.key === "exportWhat" && v === "selection" && !sheet.hasSelection) return
                    if (row.modelData.key === "exportWhat" && v === "frames" && sheet.frameCount === 0) return
                    WhiteboardApp.set(row.modelData.key, v)
                    if (row.modelData.key === "exportWhat" && (v === "frames" || v === "pages")) WhiteboardApp.set("exportFormat", "pdf")
                }
            }
        }
    }
    Item {
        width: parent.width; height: 40
        visible: sheet.format === "png"
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60
            spacing: 2
            Text { text: qsTr("Keep the board inside the PNG"); color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
            Text {
                text: qsTr("Open the picture in Whiteboard to change it again.")
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Toggle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Keep the board inside the PNG")
            checked: sheet.options.embed
            onToggled: (on) => WhiteboardApp.set("exportEmbed", on)
        }
    }
    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width; height: 32
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: sheet.info.width ? (sheet.format === "pdf" && (sheet.what === "frames" || sheet.what === "pages")
                                      ? qsTr("%n pages", "", sheet.info.pages) + " · " + sheet.sizeText(sheet.info.bytes)
                                      : qsTr("%1 × %2 · %3").arg(sheet.info.width).arg(sheet.info.height).arg(sheet.sizeText(sheet.info.bytes)))
                                   : ""
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                text: qsTr("Copy as picture")
                onClicked: { if (sheet.canvas.copyAsPicture()) sheet.close() }
            }
            PushButton {
                text: qsTr("Export…")
                primary: true
                onClicked: { if (WhiteboardApp.exportBoard(sheet.options).ok) sheet.close() }
            }
        }
    }
}
