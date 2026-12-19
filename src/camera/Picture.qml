import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Camera
import "CamIcons.js" as Icons

// The picture on its own rounded black area: the camera (or the design's
// drawn scene for --screenshot), the grid, chips naming the camera, the
// recording badge, the timer's count, a code's frame, the flash, the saved
// card, and what shows when there's no picture (camera off, none, waiting).
// In Mirror, the window around it turns white to light your face.
Item {
    id: pic
    property bool taking: false
    property string savedName: ""
    signal openPrivacy()
    readonly property var demo: CameraApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string camState: CameraApp.state
    readonly property bool mirror: CameraApp.mode === "mirror"

    function flash() { flashAnim.restart() }
    function toast(message, path, video) {
        savedCard.message = message
        savedCard.path = path
        savedCard.video = video
        savedCard.thumb = path ? "image://shots/" + encodeURIComponent(path) + "?" + Date.now() : ""
        savedTimer.restart()
    }

    // Mirror's screen light: the panel around the picture turns white
    Rectangle {
        visible: pic.mirror
        anchors.fill: parent
        anchors.margins: -10
        radius: Tokens.picR + 8
        color: "#FFFFFF"
        opacity: 0.55 + CameraApp.light * 0.45
    }

    Rectangle {
        id: area
        anchors.fill: parent
        anchors.margins: pic.mirror ? 8 : 0
        radius: Tokens.picR
        color: Tokens.picBg
        clip: true

        CameraView {
            id: view
            anchors.fill: parent
            live: !pic.demoMode
            still: pic.demoMode ? pic.demo.scene : ""
            mirrored: pic.demoMode ? pic.mirror : (CameraApp.flip || pic.mirror)
            transform: Scale { origin.x: view.width / 2; xScale: view.mirrored ? -1 : 1 }
            visible: pic.camState === "live"
        }
        // The grid (rule of thirds)
        Shape {
            visible: CameraApp.grid && pic.camState === "live"
            anchors.fill: parent
            ShapePath {
                strokeColor: Tokens.gridLine; strokeWidth: 1; fillColor: "transparent"
                PathMove { x: area.width / 3; y: 0 } PathLine { x: area.width / 3; y: area.height }
                PathMove { x: area.width * 2 / 3; y: 0 } PathLine { x: area.width * 2 / 3; y: area.height }
                PathMove { x: 0; y: area.height / 3 } PathLine { x: area.width; y: area.height / 3 }
                PathMove { x: 0; y: area.height * 2 / 3 } PathLine { x: area.width; y: area.height * 2 / 3 }
            }
        }
        // Contacts' sheet: keep the face inside the circle
        Rectangle {
            visible: pic.taking && pic.camState === "live"
            anchors.centerIn: parent
            width: area.height * 0.78; height: width
            radius: width / 2
            color: "transparent"
            border.width: 3
            border.color: "#FFFFFF"
            opacity: 0.85
        }

        // Chips on the picture
        Row {
            x: 12; y: 12
            spacing: 6
            visible: pic.camState === "live"
            Repeater {
                model: {
                    const cam = CameraApp.current.label || qsTr("Camera")
                    const size = CameraApp.sizeText
                    if (pic.taking) return [{ icon: Icons.person, text: qsTr("Keep the face inside the circle") }]
                    if (CameraApp.mode === "video") return [{ icon: Icons.video, text: CameraApp.codec === "av1" ? qsTr("WebM · AV1 + Opus") : qsTr("WebM · VP9 + Opus") },
                                                            { icon: Icons.photo, text: qsTr("%1p · 30 a second").arg(CameraApp.filmHeight) }]
                    if (CameraApp.mode === "mirror") return [{ icon: Icons.mirror, text: qsTr("Mirror · nothing is kept") }, { icon: Icons.light, text: qsTr("Screen light on") }]
                    if (CameraApp.mode === "qr") return [{ icon: Icons.lock, text: qsTr("Codes are read on this computer") }]
                    if (CameraApp.countdown > 0) return [{ icon: Icons.timer, text: qsTr("Timer · %1 seconds").arg(CameraApp.timer) }, { icon: Icons.photo, text: qsTr("A short click at 0") }]
                    return [{ icon: Icons.camera, text: size ? cam + " · " + size : cam }]
                }
                delegate: Rectangle {
                    required property var modelData
                    height: 26; width: chipRow.implicitWidth + 18
                    radius: Tokens.ovR
                    color: Tokens.ovBg
                    border.width: 1; border.color: Tokens.ovBorder
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: modelData.icon; color: Tokens.ovInk }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.text; color: Tokens.ovInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        // Recording
        Rectangle {
            visible: CameraApp.recording
            anchors.right: parent.right; anchors.rightMargin: 12; y: 12
            height: 28; width: recRow.implicitWidth + 20
            radius: Tokens.ovR
            color: Tokens.ovBg
            border.width: 1; border.color: Tokens.ovBorder
            Row {
                id: recRow
                anchors.centerIn: parent
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10; height: 10; radius: 5
                    color: CameraApp.paused ? "transparent" : Tokens.recDot
                    border.width: CameraApp.paused ? 2 : 0; border.color: Tokens.ovInk
                    SequentialAnimation on opacity {
                        running: CameraApp.recording && !CameraApp.paused && !Theme.reduceMotion
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.35; duration: Theme.durBreath } NumberAnimation { to: 1; duration: Theme.durBreath }
                    }
                }
                Text { text: CameraApp.recTime; color: Tokens.ovInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                Text { text: CameraApp.recSize; color: Tokens.ovInk; opacity: 0.85; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
        // The timer's count
        Rectangle {
            visible: CameraApp.countdown > 0
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.18)
            Rectangle {
                anchors.centerIn: parent
                width: 190; height: 190; radius: 95
                color: Tokens.mono ? Tokens.monoBg : Qt.rgba(0.05, 0.06, 0.09, 0.45)
                border.width: 4; border.color: Tokens.mono ? Tokens.monoInk : Qt.rgba(1, 1, 1, 0.35)
                Text {
                    anchors.centerIn: parent
                    text: CameraApp.countdown
                    color: Tokens.ovInk
                    font.family: Theme.t.font; font.pixelSize: 96; font.weight: Font.Bold
                }
            }
        }
        // A code found: its frame and what it is
        Shape {
            preferredRendererType: Shape.CurveRenderer
            id: codeShape
            visible: CameraApp.codeBox.length === 8
            anchors.fill: parent
            readonly property var b: CameraApp.codeBox
            function px(i) { const v = b[i] || 0; return (view.mirrored ? 1 - v : v) * area.width }
            function py(i) { return (b[i] || 0) * area.height }
            ShapePath {
                strokeColor: Tokens.codeInk; strokeWidth: 5; joinStyle: ShapePath.RoundJoin
                fillColor: Qt.rgba(Qt.color(Tokens.codeInk).r, Qt.color(Tokens.codeInk).g, Qt.color(Tokens.codeInk).b, 0.12)
                startX: codeShape.px(0); startY: codeShape.py(1)
                PathLine { x: codeShape.px(2); y: codeShape.py(3) }
                PathLine { x: codeShape.px(4); y: codeShape.py(5) }
                PathLine { x: codeShape.px(6); y: codeShape.py(7) }
                PathLine { x: codeShape.px(0); y: codeShape.py(1) }
            }
        }
        Rectangle {
            visible: codeShape.visible && CameraApp.code.kindLabel !== undefined
            x: Math.max(8, Math.min(codeShape.px(0), codeShape.px(2), codeShape.px(4), codeShape.px(6)))
            y: Math.max(8, Math.min(codeShape.py(1), codeShape.py(3)) - 36)
            height: 28; width: kindRow.implicitWidth + 22
            radius: Tokens.ovR
            color: Tokens.codeInk
            Row {
                id: kindRow
                anchors.centerIn: parent
                spacing: 7
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: ({ wifi: Icons.wifi, url: Icons.link, contact: Icons.person, event: Icons.calendar, text: Icons.text })[CameraApp.code.kind] || Icons.qr; color: Tokens.codeChipInk }
                Text { text: CameraApp.code.kindLabel || ""; color: Tokens.codeChipInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
            }
        }

        // No picture: the camera off for every app, none, waiting, PipeWire away
        Rectangle {
            visible: pic.camState !== "live"
            anchors.fill: parent
            color: Tokens.offBg
            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width - 60, 480)
                spacing: 12
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 150; height: 110
                    visible: pic.camState !== "starting"
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        anchors.fill: parent
                        ShapePath {
                            strokeColor: Tokens.offInk; strokeWidth: 3; fillColor: "transparent"
                            PathSvg { path: "M26 26h98a12 12 0 0 1 12 12v50a12 12 0 0 1-12 12H26a12 12 0 0 1-12-12V38a12 12 0 0 1 12-12z M56 12h38v14H56z" }
                        }
                        ShapePath {
                            strokeColor: Tokens.offInk; strokeWidth: 3; fillColor: "transparent"
                            PathSvg { path: "M75 37a26 26 0 1 0 0.1 0z" }
                        }
                        ShapePath {
                            strokeColor: Tokens.offSlash; strokeWidth: 6; capStyle: ShapePath.RoundCap; fillColor: "transparent"
                            PathSvg { path: pic.camState === "off" ? "M10 104L140 8" : "" }
                        }
                    }
                }
                BusyDots { anchors.horizontalCenter: parent.horizontalCenter; visible: pic.camState === "starting" }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: Tokens.offInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                    text: ({ off: qsTr("The camera is off for every app"), none: qsTr("No camera is connected"),
                             starting: qsTr("Starting the camera…"), nopipewire: qsTr("The cameras can't be reached"),
                             error: qsTr("The camera stopped") })[pic.camState] || ""
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: Tokens.offInk; opacity: 0.85
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.25
                    text: CameraApp.stateText !== "" ? CameraApp.stateText
                          : pic.camState === "off" ? qsTr("Control Panel › Privacy turned it off, so its driver isn't loaded: no app can use it, Ferrix Camera included. Turning it on again asks for the administrator's password.")
                          : pic.camState === "none" ? qsTr("Plug in a USB camera and it shows up here by itself. At Strict, cameras reach apps only through Ferrix.")
                          : ""
                }
                FButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: pic.camState === "off"
                    text: qsTr("Open Privacy…")
                    onClicked: pic.openPrivacy()
                }
                FButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: pic.camState === "error"
                    text: qsTr("Try again")
                    onClicked: CameraApp.tryAgain()
                }
            }
        }

        // The flash of a photo
        Rectangle {
            id: flashRect
            anchors.fill: parent
            color: "#FFFFFF"
            opacity: 0
            NumberAnimation on opacity { id: flashAnim; running: false; from: 0.85; to: 0; duration: Theme.durSlow; easing.type: Easing.OutQuad }
        }

        // Saved (or a message)
        Rectangle {
            id: savedCard
            property string message: ""
            property string path: ""
            property bool video: false
            property string thumb: ""
            readonly property bool demoSaved: pic.demo.step === "Saved"
            visible: demoSaved || (savedTimer.running && message !== "")
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            height: 52
            width: Math.min(parent.width - 30, savedRow.implicitWidth + 16)
            radius: Tokens.square ? 0 : 12
            color: Theme.t.popSolid
            border.width: 1; border.color: Theme.t.popBorder
            Timer { id: savedTimer; interval: 6000 }
            Row {
                id: savedRow
                anchors.verticalCenter: parent.verticalCenter
                x: 8
                spacing: 10
                Rectangle {
                    visible: savedCard.thumb !== "" || savedCard.demoSaved
                    width: 64; height: 36; radius: Tokens.smallR; clip: true; color: "#000000"
                    Image { anchors.fill: parent; fillMode: Image.PreserveAspectCrop; source: savedCard.demoSaved ? "file://" + pic.demo.scene : savedCard.thumb; sourceSize.width: 128; asynchronous: true }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: savedCard.demoSaved ? qsTr("Saved to Pictures › Camera") : savedCard.message; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                    Text { visible: text !== ""; text: savedCard.demoSaved ? qsTr("Photo 2026-12-06 10.24.11.jpg · 1.9 MB") : savedCard.path !== "" ? pic.savedName : ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
                FButton {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: savedCard.path !== "" || savedCard.demoSaved
                    text: qsTr("Open")
                    onClicked: CameraApp.openShot(savedCard.path)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: savedCard.path !== "" || savedCard.demoSaved
                    text: qsTr("Show in Files"); color: Tokens.accent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    rightPadding: 8
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.showShot(savedCard.path) }
                }
            }
        }
    }

    component BusyDots: Row {
        spacing: 8
        Repeater {
            model: 3
            Rectangle {
                id: dot
                required property int index
                width: 10; height: 10; radius: 5; color: Tokens.offInk
                // Only while shown: a running animation redraws the window every frame
                SequentialAnimation on opacity {
                    running: dot.visible && !Theme.reduceMotion; loops: Animation.Infinite
                    PauseAnimation { duration: dot.index * 200 }
                    NumberAnimation { to: 0.2; duration: 400 } NumberAnimation { to: 1; duration: 400 }
                }
            }
        }
    }
}
