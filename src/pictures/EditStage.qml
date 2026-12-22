import QtQuick
import Zirah.Ui
import Zirah.Draw
import Zirah.Pictures
import "PicIcons.js" as Icons

// The picture being edited (board PicturesEdit): the live preview, with the
// crop frame, the retouch brush or the mark-up canvas over it as the tool asks;
// undo and redo, before and after, and zoom on the floating tool bar.
Item {
    id: es
    property var ed: PicturesApp.editor
    required property Item panel
    property bool showBefore: false
    readonly property bool markUp: ed.tool === "Mark up"
    readonly property bool fitted: markUp ? canvas.fit : pv.fitted
    signal action(string id)             // a command of the window's list
    // What the window's commands do here (Mark up's marks have their own undo and view)
    function undo() { if (markUp) canvas.undo(); else ed.undo() }
    function redo() { if (markUp) canvas.redo(); else ed.redo() }
    function zoomIn() { if (markUp) canvas.zoomIn(); else pv.zoomIn() }
    function zoomOut() { if (markUp) canvas.zoomOut(); else pv.zoomOut() }
    function fit() { if (markUp) canvas.fitToView(); else pv.fit() }
    function realSize() { if (markUp) canvas.zoomTo(100); else pv.realSize(Qt.point(-1, -1)) }

    PictureView {
        id: pv
        anchors.fill: parent
        margin: es.ed.tool === "Crop" ? 40 : 28
        visible: es.ed.tool !== "Mark up"
        image: es.showBefore ? es.ed.before : es.ed.preview
        interactive: es.ed.tool !== "Crop"
    }
    Rectangle {
        readonly property rect r: pv.pictureRect
        visible: pv.visible && r.width > 0 && !Tokens.classic
        x: r.x; y: r.y + (Tokens.mono ? 3 : 6); width: r.width; height: r.height; z: -1
        color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, Tokens.glass || Tokens.dark ? 0.5 : 0.16)
    }

    CropOverlay {
        anchors.fill: parent
        visible: es.ed.tool === "Crop"
        view: pv
        ratio: 0
    }
    RetouchOverlay {
        anchors.fill: parent
        visible: es.ed.tool === "Retouch"
        view: pv
        mode: es.panel.retouchMode
        size: es.panel.brushSize
        softness: es.panel.brushSoft
    }
    DrawCanvas {
        id: canvas
        anchors.fill: parent
        visible: es.ed.tool === "Mark up" && es.ed.markupReady
        document: es.ed.markup
        padding: 28
        tool: es.panel.drawCanvasTool
        color: es.panel.drawColour
        lineWidth: es.panel.drawWidth
        style: es.panel.drawStyle
        fill: es.panel.drawFill
        accent: Tokens.mono ? "#000000" : Theme.t.accent
        squareHandles: Tokens.square
        pageShadow: !Tokens.classic
        focus: visible
    }
    // Pick grey: one click on the picture
    MouseArea {
        anchors.fill: parent
        visible: es.panel.pickingGrey && es.ed.tool === "Adjust"
        cursorShape: Qt.CrossCursor
        onClicked: (m) => { const f = pv.toPicture(Qt.point(m.x, m.y)); if (f.x >= 0 && f.x <= 1 && f.y >= 0 && f.y <= 1) { es.ed.pickGrey(f.x, f.y); es.panel.pickingGrey = false } }
    }

    // ---- the tool bar ----
    PillBar {
        anchors.horizontalCenter: parent.horizontalCenter; y: 12
        PillButton { path: Icons.ic.undo; label: qsTr("Undo (Ctrl+Z)"); command: "undo"; enabled: es.markUp ? true : es.ed.canUndo; onClicked: es.action(command) }
        PillButton { path: Icons.ic.redo; label: qsTr("Redo (Ctrl+Shift+Z)"); command: "redo"; enabled: es.markUp ? true : es.ed.canRedo; onClicked: es.action(command) }
        PillSep {}
        PillButton {
            path: Icons.ic.compare; label: qsTr("Before and after (hold %1)").arg("\\"); command: "beforeAfter"; on: es.showBefore
            onClicked: es.action(command)
        }
        PillSep {}
        PillButton { path: Icons.ic.zoomOut; label: qsTr("Zoom out"); command: "zoomOut"; onClicked: es.action(command) }
        PillButton { text: qsTr("Fit"); command: "fit"; on: es.fitted; onClicked: es.action(command) }
        PillButton { path: Icons.ic.zoomIn; label: qsTr("Zoom in"); command: "zoomIn"; onClicked: es.action(command) }
        PillSep {}
        PillButton { text: qsTr("Open in Paint"); label: qsTr("Layers and painting: open the picture in Paint"); command: "openInPaint"; onClicked: es.action(command) }
    }
    // Saving, or the full-size picture being read
    Rectangle {
        visible: es.ed.busy || es.ed.loading || (es.ed.tool === "Mark up" && !es.ed.markupReady)
        anchors.centerIn: parent
        width: busyText.implicitWidth + 28; height: 30
        radius: Tokens.square ? 0 : 15
        color: Tokens.hud; border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
        Text { id: busyText; anchors.centerIn: parent; text: es.ed.loading ? qsTr("Reading the picture at full size…") : es.ed.busy && es.ed.tool !== "Mark up" ? qsTr("Saving…") : qsTr("Getting the picture ready…"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.hudInk }
    }
    Text {
        visible: es.ed.error !== ""
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        text: es.ed.error; color: Tokens.badInk
        font.family: Tokens.font; font.pixelSize: Theme.fs(12)
    }
    // A before label while it's shown
    Rectangle {
        visible: es.showBefore
        x: pv.pictureRect.x + 10; y: pv.pictureRect.y + 10
        width: beforeText.implicitWidth + 16; height: 22; radius: Tokens.square ? 0 : 4
        color: Qt.rgba(0, 0, 0, 0.55)
        Text { id: beforeText; anchors.centerIn: parent; text: qsTr("Before"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; color: "#FFFFFF" }
    }
    focus: true
    Keys.onPressed: (e) => { if (e.key === Qt.Key_Backslash && !e.isAutoRepeat) es.showBefore = true }
    Keys.onReleased: (e) => { if (e.key === Qt.Key_Backslash && !e.isAutoRepeat) es.showBefore = false }
}
