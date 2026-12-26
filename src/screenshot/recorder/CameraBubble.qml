import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import QtMultimedia
import Zirah.Ui

// The camera bubble: the camera in a circle with a white ring, on a layer
// surface of its own (namespace zirah-camera-bubble) so it is part of the
// recording. Small, medium or large (the picker shows while the pointer is
// on the bubble, so it is rarely in the picture); drag it anywhere. Starts
// at the bottom right of the recorded area.
//
// The surface is sized for the largest bubble and never resized (Wayfire
// and a resized layer surface don't mix well); the bubble keeps the
// surface's bottom-right corner, so it grows up and to the left.
Window {
    id: win
    required property RecordingState ui
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    transientParent: null
    visible: false
    title: "Camera"     // for tests; Wayfire knows layer surfaces by their namespace
    // (a picture placed on the screen, never turned round for Urdu, Pashto or Arabic
    // (src/language): its input region, its drag and its corner are the screen's)
    property bool upright: true

    readonly property var t: Theme.t
    readonly property bool square: t.winRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property var sizes: ({ "S": 110, "M": 150, "L": 210 })
    readonly property int side: sizes[ui.cameraSize] || 150
    readonly property int pad: 14              // shadow
    readonly property int pickerRoom: 32
    property int posX: 0
    property int posY: 0
    readonly property bool showPicker: hover.hovered || pickerHover.hovered

    Component.onCompleted: {
        width = sizes.L + 2 * pad
        height = sizes.L + 2 * pad + pickerRoom
        const a = ui.local, s = ui.screen
        if (ui.cameraAt.x >= 0) { posX = ui.cameraAt.x; posY = ui.cameraAt.y }
        else { posX = a.x + a.width - width - 12; posY = a.y + a.height - height - 12 }
        clamp()
        RecorderLayer.setup(win, "zirah-camera-bubble", ui.screenName, posX, posY, RecorderLayer.Overlay)
        updateInput()
        visible = true
    }
    function clamp() {
        const s = ui.screen
        posX = Math.max(-pad, Math.min(posX, s.width - width + pad))
        posY = Math.max(-pad - pickerRoom, Math.min(posY, s.height - height + pad))
    }
    function updateInput() {
        // The bubble, and the picker above it while shown
        const top = showPicker ? picker.y : bubble.y
        RecorderLayer.setInputRect(win, Math.floor(Math.min(bubble.x, picker.x)), Math.floor(top),
                                   Math.ceil(Math.max(bubble.width, picker.width)), Math.ceil(bubble.y + bubble.height - top))
    }
    // (once the places have settled: the compositor sizes the surface again after it
    // shows, through 1 × 1, and the bubble's and the picker's places follow one by one)
    onShowPickerChanged: Qt.callLater(updateInput)
    onSideChanged: Qt.callLater(updateInput)
    onWidthChanged: Qt.callLater(updateInput)
    onHeightChanged: Qt.callLater(updateInput)

    MediaDevices { id: devices }
    CaptureSession {
        camera: Camera {
            id: camera
            cameraDevice: devices.defaultVideoInput
            active: true
        }
        videoOutput: view.videoSink
    }

    // Soft shadow under the bubble in the modern themes, a hard one in the classic
    Repeater {
        model: win.t.hardShadow ? 1 : 3
        delegate: Rectangle {
            required property int index
            readonly property real grow: win.t.hardShadow ? 0 : 2 + index * 3
            x: bubble.x - grow + (win.t.hardShadow ? 3 : 0)
            y: bubble.y - grow + (win.t.hardShadow ? 3 : 6)
            width: bubble.width + 2 * grow; height: width
            radius: width / 2
            color: win.t.hardShadow ? (win.mono && Theme.dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12 - index * 0.03)
        }
    }

    Item {
        id: bubble
        width: win.side; height: win.side
        x: win.width - win.pad - width
        y: win.height - win.pad - height
        onXChanged: Qt.callLater(win.updateInput)
        onYChanged: Qt.callLater(win.updateInput)

        // Until the first picture: the board's silhouette (head and
        // shoulders, the shoulders cut by the circle's own edge)
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            visible: !view.hasFrame
            gradient: Gradient {
                GradientStop { position: 0; color: win.mono ? "#FFFFFF" : "#94A3B8" }
                GradientStop { position: 1; color: win.mono ? "#FFFFFF" : "#475569" }
            }
            Rectangle {
                x: parent.width * 0.33; y: parent.height * 0.23
                width: parent.width * 0.34; height: width; radius: width / 2
                color: win.mono ? "#000000" : "#E2E8F0"
            }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                anchors.fill: parent
                ShapePath {
                    fillColor: win.mono ? "#000000" : "#E2E8F0"
                    strokeColor: "transparent"
                    scale: Qt.size(bubble.width / 100, bubble.height / 100)
                    PathSvg { path: "M10 80 A50 50 0 0 0 90 80 Q50 55 10 80 Z" }
                }
            }
        }
        VideoSinkView {
            id: view
            anchors.fill: parent
            circle: true
            mirror: true
        }
        // The white ring
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: 3
            border.color: win.mono ? (Theme.dark ? "#FFFFFF" : "#000000") : "#FFFFFF"
        }
        HoverHandler { id: hover }
        MouseArea {
            anchors.fill: parent
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            // The bubble goes where it is dropped. Wayfire can let go of a press when a
            // layer surface it holds moves (the app is told the button is up, after the
            // first step: always for the pin and Video's picture in picture), so the
            // surface stays put until the button is, and every pointer position is
            // measured on it in the same place. (Moved along the way, a drag could stop
            // after the first step; adding up the steps measured on a surface that had
            // not moved yet overshot.)
            property point grab
            onPressed: (e) => grab = Qt.point(e.x, e.y)
            onReleased: (e) => {
                if (Math.abs(e.x - grab.x) + Math.abs(e.y - grab.y) <= 2) return   // (a click)
                win.posX = Math.round(win.posX + e.x - grab.x)
                win.posY = Math.round(win.posY + e.y - grab.y)
                win.clamp()
                RecorderLayer.moveTo(win, win.posX, win.posY)
                win.update()            // (the new place goes with the next frame: one now)
                win.ui.cameraAt = Qt.point(win.posX, win.posY)
            }
        }
    }

    // S, M, L
    Rectangle {
        id: picker
        visible: win.showPicker
        x: bubble.x
        y: bubble.y - height - 8
        width: pickRow.implicitWidth + 4
        height: 26
        radius: win.square ? 0 : 6
        color: win.mono ? (Theme.dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
        Accessible.role: Accessible.PageTabList
        Accessible.name: qsTr("Bubble size")
        HoverHandler { id: pickerHover }
        Row {
            id: pickRow
            anchors.centerIn: parent
            spacing: 2
            Repeater {
                model: ["S", "M", "L"]
                delegate: Rectangle {
                    id: sizeCell
                    required property string modelData
                    readonly property bool on: win.ui.cameraSize === modelData
                    readonly property string name: modelData === "S" ? qsTr("Small") : (modelData === "M" ? qsTr("Medium") : qsTr("Large"))
                    readonly property color paper: win.mono && Theme.dark ? "#000000" : "#FFFFFF"
                    readonly property color inkColor: win.mono && Theme.dark ? "#FFFFFF" : "#0F172A"
                    width: 26; height: 22
                    radius: win.square ? 0 : 6
                    color: on ? paper : "transparent"
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: name
                    Accessible.checked: on
                    Text {
                        anchors.centerIn: parent
                        text: parent.modelData
                        color: parent.on ? parent.inkColor : parent.paper
                        font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                    MouseArea { id: sizeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.ui.cameraSize = parent.modelData }
                    HoverTip { target: sizeCell; hovered: sizeMouse.containsMouse; text: sizeCell.name }
                }
            }
        }
    }

    Repainter {}
}
