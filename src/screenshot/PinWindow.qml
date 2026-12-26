import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Screenshot

// A picture pinned on top of the windows, as on the ScreenshotEdit board's Pin
// step: no title bar; hover it for the toolbar (Pinned, opacity, Click
// through, close); drag to move, scroll to zoom, Esc closes. With Click
// through on, only the toolbar takes clicks and the rest reach the window
// below. Pins stay until closed or the session ends.
//
// A top-layer surface, namespace "zirah-pin" (pins do show in screenshots).
// It is mapped once at the size of the largest zoom and never resized; the
// picture is drawn at the current zoom inside it and only the picture takes
// input. Moving changes the surface's margins.
Window {
    id: win
    required property int pinId
    required property string path
    required property int picW
    required property int picH
    required property string output
    required property int slot
    screen: {
        for (const s of Qt.application.screens) if (s.name === output) return s
        return Qt.application.screens[0]
    }
    readonly property var t: Theme.t
    readonly property int pad: 24                  // room for the shadow
    readonly property int hintH: 40                // the hint under the picture
    readonly property real scrW: screen ? screen.width : 1280
    readonly property real scrH: screen ? screen.height : 800
    readonly property real fitZoom: Math.min(1, 0.6 * scrW / picW, 0.6 * scrH / picH)
    readonly property real maxZoom: Math.max(fitZoom, Math.min(2, (scrW - 2 * pad) / picW, (scrH - 2 * pad - hintH) / picH))
    property real zoom: fitZoom
    property real shade: 0.94                      // the picture's opacity
    property bool clickThrough: false
    property int ml: Math.max(0, Math.round(scrW - picW * fitZoom - pad - 40 - slot * 30))
    property int mt: Math.max(0, 70 + slot * 30 - pad)
    width: Math.ceil(picW * maxZoom) + 2 * pad
    height: Math.ceil(picH * maxZoom) + 2 * pad + hintH
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    title: qsTr("Pinned picture")

    Component.onCompleted: {
        Layer.setup(win, Layer.Top, Layer.AnchorTop | Layer.AnchorLeft, -1, Layer.KeyboardOnDemand, "zirah-pin", mt, 0, 0, ml)
        appliedMl = ml
        appliedMt = mt
        updateInput()
        visible = true
        ScreenshotApp.paintWhole(win)
        hintTimer.start()
    }
    function updateInput() {
        // (the bar where it is on the surface: at the picture's other corner in a window
        // turned round for Urdu, Pashto or Arabic, src/language)
        const bx = pic.x + bar.x
        if (clickThrough) Layer.setInputRects(win, [Qt.rect(Say.rightToLeft ? win.width - bx - bar.width : bx, pic.y + bar.y, bar.width, bar.height)])
        else Layer.setInputRects(win, [Qt.rect(pic.x, pic.y, pic.width, pic.height)])
    }
    function moveTo(left, top) {
        ml = Math.round(Math.max(-pic.width / 2 - pad, Math.min(scrW - pad - 40, left)))
        mt = Math.round(Math.max(-pad, Math.min(scrH - pad - 40, top)))
        Layer.setMargins(win, mt, 0, 0, ml)
        win.requestUpdate()     // the new place applies with the next frame
    }
    onClickThroughChanged: updateInput()
    // Where the compositor has the surface now: the margins sent with the last frame
    property int appliedMl: 0
    property int appliedMt: 0
    onFrameSwapped: { appliedMl = ml; appliedMt = mt }
    Repainter { id: repaint }

    property bool hovering: picHover.hovered || barHover.hovered
    readonly property bool tools: hovering || clickThrough || hintTimer.running
    Timer { id: hintTimer; interval: 3500 }

    // A soft shadow (the compositor draws none for layer surfaces); the classic themes' hard one
    Repeater {
        model: win.t.hardShadow ? 0 : 4
        delegate: Rectangle {
            required property int index
            x: pic.x - index * 3; y: pic.y + 6 + index * 3
            width: pic.width + index * 6; height: pic.height + index * 2
            color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08 - index * 0.015)
            opacity: win.shade
        }
    }
    Rectangle {
        visible: win.t.hardShadow
        x: pic.x + 3; y: pic.y + 3
        width: pic.width; height: pic.height
        color: Look.mono ? win.t.text : Qt.rgba(0, 0, 0, 0.35)
    }

    Item {
        id: pic
        x: win.pad; y: win.pad
        width: Math.round(win.picW * win.zoom)
        height: Math.round(win.picH * win.zoom)
        onWidthChanged: win.updateInput()
        onHeightChanged: win.updateInput()
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Pinned screenshot")

        Image {
            anchors.fill: parent
            source: "image://shot/pin/" + win.pinId
            fillMode: Image.Stretch
            smooth: true
            mipmap: win.zoom < 0.75
            opacity: win.shade
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.width: Look.mono ? 2 : 1
            border.color: Look.mono ? win.t.text : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.25)
        }
        HoverHandler { id: picHover }

        // Drag to move, wheel to zoom, Esc to close
        MouseArea {
            id: mover
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            // The surface moves under the pointer, so pointer positions are
            // turned into screen positions with the place the compositor has
            // actually applied (it changes with the frame after setMargins)
            property point startMargin
            property point startAt
            onPressed: (m) => {
                startMargin = Qt.point(win.ml, win.mt)
                startAt = Qt.point(win.appliedMl + pic.x + m.x, win.appliedMt + pic.y + m.y)
                keys.forceActiveFocus()
            }
            onPositionChanged: (m) => {
                if (!pressed) return
                win.moveTo(startMargin.x + win.appliedMl + pic.x + m.x - startAt.x,
                           startMargin.y + win.appliedMt + pic.y + m.y - startAt.y)
            }
            onWheel: (w) => {
                const steps = w.angleDelta.y / 120
                win.zoom = Math.max(0.2, Math.min(win.maxZoom, win.zoom * Math.pow(1.1, steps)))
            }
            onDoubleClicked: ScreenshotApp.edit(win.path)
        }

        // The resize corner zooms too
        Item {
            anchors.right: parent.right; anchors.bottom: parent.bottom
            width: 18; height: 18
            visible: !win.clickThrough
            PathIcon {
                anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 3
                size: 14; lineWidth: 1.6 * 24 / 14
                path: "M22 8.5L8.5 22 M22 15.4l-6.6 6.6"
                color: win.t.cMuted
            }
            MouseArea {
                id: cornerMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeFDiagCursor
                property real startZoom
                property point from
                onPressed: (m) => { startZoom = win.zoom; from = mapToItem(pic, m.x, m.y) }
                onPositionChanged: (m) => {
                    const p = mapToItem(pic, m.x, m.y)
                    const z = startZoom * Math.max(p.x / Math.max(1, from.x), p.y / Math.max(1, from.y))
                    win.zoom = Math.max(0.2, Math.min(win.maxZoom, z))
                }
            }
            HoverTip { target: cornerMouse; hovered: cornerMouse.containsMouse && !cornerMouse.pressed; text: qsTr("Drag to make it bigger or smaller") }
            Accessible.role: Accessible.Grip
            Accessible.name: qsTr("Drag to make it bigger or smaller")
        }

        // The toolbar, on hover
        Rectangle {
            id: bar
            x: 10; y: 10
            width: parent.width - 20
            height: 36
            radius: Look.btnR
            color: Look.pinBar
            visible: win.tools && pic.width >= 150
            onVisibleChanged: win.updateInput()
            onWidthChanged: win.updateInput()
            HoverHandler { id: barHover }
            MouseArea { anchors.fill: parent }       // the bar itself doesn't drag the picture
            Accessible.role: Accessible.ToolBar
            Accessible.name: qsTr("Pinned picture")

            Row {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: "M9 4h6l-1 6 3 3H7l3-3z M12 13v7"; color: "#FFFFFF" }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Pinned")
                    color: "#FFFFFF"
                    font.family: win.t.font
                    font.pixelSize: Theme.fs(12)
                    font.weight: Font.DemiBold
                }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Text {
                    visible: bar.width >= 330
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Opacity")
                    color: "#FFFFFF"
                    font.family: win.t.font
                    font.pixelSize: Theme.fs(12)
                }
                // The opacity slider, white on the dark bar
                Item {
                    id: shadeSlider
                    visible: bar.width >= 270
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70; height: 18
                    Accessible.role: Accessible.Slider
                    Accessible.name: qsTr("Opacity %1%").arg(Math.round(win.shade * 100))
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: Look.square ? 0 : 2; color: Qt.rgba(1, 1, 1, 0.35) }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(4, (win.shade - 0.2) / 0.8 * parent.width); height: 4
                        radius: Look.square ? 0 : 2; color: "#FFFFFF"
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: (win.shade - 0.2) / 0.8 * (parent.width - width)
                        width: 14; height: 14; radius: Look.square ? 0 : 7
                        color: "#FFFFFF"
                    }
                    MouseArea {
                        id: shadeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        function set(x) { win.shade = 0.2 + 0.8 * Math.max(0, Math.min(1, (x - 7) / (width - 14))) }
                        onPressed: (m) => set(m.x)
                        onPositionChanged: (m) => { if (pressed) set(m.x) }
                    }
                    HoverTip { target: shadeSlider; hovered: shadeMouse.containsMouse && !shadeMouse.pressed; text: qsTr("Opacity %1%").arg(Math.round(win.shade * 100)) }
                }
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: ctText.implicitWidth + 16; height: 26
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Click through")
                    Accessible.checked: win.clickThrough
                    Rectangle {
                        anchors.fill: parent
                        radius: Look.btnR
                        color: win.clickThrough ? Qt.rgba(1, 1, 1, 0.28) : (ctMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : "transparent")
                        border.width: 1
                        border.color: Qt.rgba(1, 1, 1, 0.45)
                    }
                    Text {
                        id: ctText
                        anchors.centerIn: parent
                        text: qsTr("Click through")
                        color: "#FFFFFF"
                        font.family: win.t.font
                        font.pixelSize: Theme.fs(12)
                    }
                    MouseArea { id: ctMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.clickThrough = !win.clickThrough }
                }
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close the pinned picture")
                    Rectangle { anchors.fill: parent; radius: Look.btnR; color: closeMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(1, 1, 1, 0.18) }
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M6 6l12 12 M18 6L6 18"; color: "#FFFFFF" }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ScreenshotApp.closePin(win.pinId) }
                    HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Close the pinned picture") + " (Esc)" }
                }
            }
        }
    }

    Pill {
        visible: win.tools && !win.clickThrough
        x: Math.max(0, Math.min(win.width - width, pic.x + pic.width / 2 - width / 2))
        y: pic.y + pic.height + 12
        height: 26
        radius: Look.pillR
        padding: 12
        text: qsTr("Drag to move · scroll, + or − to zoom · Esc closes")
    }

    Item {
        id: keys
        focus: true
        Keys.onEscapePressed: ScreenshotApp.closePin(win.pinId)
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) win.zoom = Math.min(win.maxZoom, win.zoom * 1.1)
            else if (e.key === Qt.Key_Minus) win.zoom = Math.max(0.2, win.zoom / 1.1)
            else return
            e.accepted = true
        }
    }
    onActiveChanged: if (active) keys.forceActiveFocus()
}
