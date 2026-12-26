import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// Presenting (board WhiteboardMore › Present): one frame at a time, full
// screen. Arrow keys or the bar move between frames; the laser pointer leaves
// a short trail that fades; Pen draws over the slide without changing the
// board; Esc ends.
Window {
    id: win
    property Board board
    property int startSlide: 0
    readonly property rect area: view.area          // the board the slide shows
    readonly property int page: view.page           // on this page
    signal ended()
    signal pointerMoved(real x, real y)             // the laser on the board
    signal pointerLeft()
    visibility: Window.FullScreen
    flags: Qt.Window | Qt.FramelessWindowHint
    color: view.darkPaper ? "#171D29" : "#FFFFFF"
    title: qsTr("Presenting — %1").arg(board ? board.name : "")

    function end() { win.close() }
    // Laser or Pen; what the bar, the keys and the main window's View › Presenting do
    readonly property string mode: view.mode
    function act(id) {
        switch (id) {
        case "nextFrame": view.next(); break
        case "previousFrame": view.previous(); break
        case "firstFrame": view.slide = 0; break
        case "lastFrame": view.slide = view.slideCount - 1; break
        case "laser": view.mode = "laser"; break
        case "presentPen": view.mode = "pen"; break
        case "clearInk": view.clearInk(); break
        case "endShow": win.end(); break
        }
    }
    onClosing: win.ended()
    Component.onCompleted: { view.slide = startSlide; view.forceActiveFocus() }
    onStartSlideChanged: view.slide = startSlide

    PresentView {
        id: view
        anchors.fill: parent
        focus: true
        board: win.board
        darkPaper: Tokens.dark
        normalFont: Theme.t.font
        handFont: WhiteboardApp.handFont
        laserColour: Tokens.mono ? (Tokens.dark ? "#FFFFFF" : "#000000") : "#EF4444"
        barArea: Qt.rect(bar.x - 20, bar.y - 20, bar.width + 40, bar.height + 40)
        onPointerMoved: (x, y) => win.pointerMoved(x, y)
        onPointerLeft: win.pointerLeft()
        Keys.onPressed: (e) => {
            switch (e.key) {
            case Qt.Key_Escape: win.act("endShow"); break
            case Qt.Key_Right: case Qt.Key_Down: case Qt.Key_PageDown: case Qt.Key_Space: win.act("nextFrame"); break
            case Qt.Key_Left: case Qt.Key_Up: case Qt.Key_PageUp: case Qt.Key_Backspace: win.act("previousFrame"); break
            case Qt.Key_Home: win.act("firstFrame"); break
            case Qt.Key_End: win.act("lastFrame"); break
            case Qt.Key_L: win.act("laser"); break
            case Qt.Key_P: win.act("presentPen"); break
            case Qt.Key_C: win.act("clearInk"); break
            default: return
            }
            e.accepted = true
        }
    }

    // A guest presenting a shared board keeps their watermark
    Watermark {
        anchors.fill: view
        visible: WhiteboardApp.share.state === "guest" && WhiteboardApp.share.watermarked
        name: WhiteboardApp.share.myName
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: bar.top; anchors.bottomMargin: 10
        text: qsTr("Esc ends · arrow keys move between frames")
        color: Tokens.mono ? (Tokens.dark ? "#FFFFFF" : "#000000") : "#64748B"
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        opacity: hintTimer.running ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlow } }
        Timer { id: hintTimer; interval: 4000; running: true }
    }

    // The bar: previous, where we are, next, Laser, Pen, End
    Rectangle {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 40
        width: barRow.implicitWidth + 16; height: 44
        radius: Tokens.square ? 0 : 14
        color: Tokens.mono ? (Tokens.dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
        opacity: barMouse.containsMouse || view.mode === "pen" || hintTimer.running ? 1 : 0.35
        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
        readonly property color ink: Tokens.mono && Tokens.dark ? "#000000" : "#FFFFFF"
        MouseArea { id: barMouse; anchors.fill: parent; anchors.margins: -20; hoverEnabled: true; acceptedButtons: Qt.NoButton }
        Row {
            id: barRow
            anchors.centerIn: parent
            spacing: 4
            component BarButton: Item {
                id: bb
                property string icon: ""
                property string label: ""
                property bool checked: false
                property bool dot: false
                property string tip: ""             // its name and key, after a moment
                signal clicked()
                width: icon ? 34 : content.implicitWidth + 20
                height: 32
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.square ? 0 : 8
                    color: bb.checked ? Qt.rgba(1, 1, 1, 0.2) : (bbMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.1) : "transparent")
                    border.width: bb.checked && Tokens.mono ? 1 : 0
                    border.color: bar.ink
                }
                Row {
                    id: content
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        visible: bb.dot
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: Tokens.square ? 0 : 4
                        color: Tokens.mono ? bar.ink : "#EF4444"
                    }
                    PathIcon {
                        visible: bb.icon !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 2.4
                        path: bb.icon
                        color: bar.ink
                    }
                    Text {
                        visible: bb.label !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: bb.label
                        color: bar.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                MouseArea { id: bbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { bb.clicked(); view.forceActiveFocus() } }
                HoverTip { target: bb; hovered: bbMouse.containsMouse; text: bb.tip }
                Accessible.role: Accessible.Button
                Accessible.name: label
            }
            BarButton { icon: Icons.icons.left; label: ""; tip: qsTr("Previous frame") + " (Left)"; onClicked: win.act("previousFrame"); Accessible.name: qsTr("Previous frame") }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(90, implicitWidth + 16)
                horizontalAlignment: Text.AlignHCenter
                text: view.slideName ? qsTr("%1 / %2 · %3").arg(view.slide + 1).arg(view.slideCount).arg(view.slideName)
                                     : qsTr("%1 / %2").arg(view.slide + 1).arg(view.slideCount)
                color: bar.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.features: { "tnum": 1 }
            }
            BarButton { icon: Icons.icons.right; tip: qsTr("Next frame") + " (Right)"; onClicked: win.act("nextFrame"); Accessible.name: qsTr("Next frame") }
            Rectangle { width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: bar.ink; opacity: 0.3 }
            BarButton { label: qsTr("Laser"); tip: label + " (L)"; dot: true; checked: view.mode === "laser"; onClicked: win.act("laser") }
            BarButton { label: qsTr("Pen"); tip: label + " (P)"; checked: view.mode === "pen"; onClicked: win.act("presentPen") }
            Rectangle { width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: bar.ink; opacity: 0.3 }
            BarButton { label: qsTr("End", "verb"); tip: label + " (Esc)"; onClicked: win.act("endShow") }
        }
    }
}
