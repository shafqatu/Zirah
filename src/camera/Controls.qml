import QtQuick
import Zirah.Ui
import Zirah.Camera
import "CamIcons.js" as Icons

// Under the picture: the four modes; the last shot (or the microphone's
// level while filming) on the left; the shutter in the middle; the timer,
// Flip, Grid and the camera on the right. Mirror has the screen light's
// slider instead of the shutter; QR code "From a picture" and Light.
Item {
    id: ctl
    property bool taking: false
    signal camerasClicked()
    readonly property string mode: CameraApp.mode

    // ---- the modes
    Row {
        id: modes
        visible: !ctl.taking
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10
        Rectangle {
            width: modeRow.implicitWidth + 6; height: 34
            radius: Tokens.segR
            color: Tokens.segBg
            border.width: Tokens.segBorder === "transparent" ? 0 : 1; border.color: Tokens.segBorder
            Row {
                id: modeRow
                anchors.centerIn: parent
                spacing: 3
                Repeater {
                    model: [{ id: "photo", label: qsTr("Photo"), icon: Icons.photo, command: "modePhoto" },
                            { id: "video", label: qsTr("Video"), icon: Icons.video, command: "modeVideo" },
                            { id: "qr", label: qsTr("QR code"), icon: Icons.qr, command: "modeQr" },
                            { id: "mirror", label: qsTr("Mirror"), icon: Icons.mirror, command: "modeMirror" }]
                    delegate: Rectangle {
                        id: seg
                        required property var modelData
                        readonly property string command: modelData.command
                        readonly property bool on: CameraApp.mode === modelData.id
                        width: segLabel.implicitWidth + 40; height: 28
                        radius: Tokens.segR - 3
                        color: on ? Tokens.segOn : (segMouse.containsMouse ? Tokens.hover : "transparent")
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: modelData.icon; color: parent.parent.on ? Tokens.segOnInk : Tokens.segInk }
                            Text { id: segLabel; text: modelData.label; color: parent.parent.on ? Tokens.segOnInk : Tokens.segInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: parent.parent.on ? Font.Bold : Font.Medium }
                        }
                        MouseArea { id: segMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.mode = modelData.id }
                        HoverTip { target: seg; hovered: segMouse.containsMouse; command: seg.command; text: seg.modelData.label }
                    }
                }
            }
        }
    }

    Item {
        id: rowArea
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: ctl.taking ? parent.top : modes.bottom
        anchors.bottom: parent.bottom

        // ---- left: the last shot, the microphone, or Contacts' Cancel
        Item {
            id: left
            width: parent.width * 0.33; height: parent.height
            Row {
                visible: !ctl.taking && ctl.mode !== "video" && ctl.mode !== "qr" && ctl.mode !== "mirror" && CameraApp.shots.last.path !== undefined
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Rectangle {
                    id: lastShot
                    width: 58; height: 58
                    radius: Tokens.r; clip: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Open the Last Shot")
                    color: "#000000"
                    border.width: 2; border.color: Theme.t.panelBorder
                    Image {
                        anchors.fill: parent; anchors.margins: 2
                        fillMode: Image.PreserveAspectCrop
                        source: CameraApp.shots.last.url || ""
                        sourceSize.width: 116; asynchronous: true
                    }
                    MouseArea { id: lastMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.openShot(CameraApp.shots.last.path) }
                    HoverTip { target: lastShot; hovered: lastMouse.containsMouse; command: "openLast"; text: qsTr("Open the Last Shot") }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    // (cut short before the shutter in the middle)
                    width: Math.max(0, left.width - lastShot.width - 10 - 8)
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: CameraApp.countdown > 0 ? qsTr("Photo in %1 seconds").arg(CameraApp.countdown)
                              : CameraApp.shots.last.when === qsTr("Just now") ? qsTr("Just now") : qsTr("Last photo")
                        color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: CameraApp.countdown > 0 ? qsTr("Press again to stop it")
                              : qsTr("%1 · Pictures › Camera").arg(CameraApp.shots.last.when || "")
                        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            // Filming: the microphone and its level
            Row {
                visible: !ctl.taking && ctl.mode === "video"
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Rectangle {
                    id: micButton
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32; radius: 16
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Record Sound")
                    Accessible.checked: CameraApp.sound
                    color: CameraApp.sound ? Tokens.onSoft : Tokens.toolBg
                    border.width: 1; border.color: CameraApp.sound ? Tokens.on : Tokens.toolBorder
                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: Icons.mic; color: CameraApp.sound ? Tokens.on : Tokens.muted }
                    MouseArea { id: micMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: !CameraApp.recording; onClicked: CameraApp.sound = !CameraApp.sound }
                    HoverTip { target: micButton; hovered: micMouse.containsMouse; text: CameraApp.sound ? qsTr("Record without sound") : qsTr("Record sound") }
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Repeater {
                        model: CameraApp.levels.slice(-14)
                        Rectangle {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            width: 4; height: Math.max(3, 28 * modelData); radius: Tokens.square ? 0 : 1
                            color: Tokens.on
                        }
                    }
                    height: 28
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(40, left.width - 32 - 14 * 6 - 16 - 6)
                    Text { width: parent.width; elide: Text.ElideRight; text: CameraApp.soundText; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: CameraApp.sound ? qsTr("Your voice, as Opus") : qsTr("Films without sound"); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
            FButton {
                id: cancelButton
                visible: ctl.taking
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Cancel")
                onClicked: CameraApp.cancelTake()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; command: "cancelTake"; text: qsTr("Cancel") }
            }
        }

        // ---- middle: the shutter
        Row {
            id: middle
            anchors.centerIn: parent
            spacing: 18
            visible: ctl.mode !== "mirror" || ctl.taking
            RoundButton {
                visible: ctl.mode === "video" && CameraApp.recording && !ctl.taking
                icon: CameraApp.paused ? Icons.video : Icons.pause
                command: "pauseFilming"
                tip: CameraApp.paused ? qsTr("Go on filming") : qsTr("Pause")
                onClicked: CameraApp.togglePause()
            }
            Shutter {
                anchors.verticalCenter: parent.verticalCenter
                command: "shutter"
                mode: ctl.taking ? "photo" : ctl.mode
                ready: CameraApp.state === "live"
            }
            RoundButton {
                visible: ctl.mode === "video" && CameraApp.recording && !ctl.taking
                icon: Icons.photo
                command: "takePhoto"
                tip: qsTr("Take a photo while filming")
                onClicked: CameraApp.takePhoto()
            }
        }
        // Mirror: the screen light
        Column {
            visible: ctl.mode === "mirror" && !ctl.taking
            anchors.centerIn: parent
            spacing: 6
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.lightSmall; color: Tokens.muted }
                ValueSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 200
                    from: 0; to: 1; step: 0.05
                    value: CameraApp.light
                    onMoved: (v) => CameraApp.light = v
                }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2.2; path: Icons.light; color: Tokens.muted }
            }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Screen light: the window lights your face"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
        // Contacts: the timer as words
        Row {
            visible: ctl.taking
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Repeater {
                model: [{ s: 0, l: qsTr("Now") }, { s: 3, l: qsTr("3 s") }, { s: 10, l: qsTr("10 s") }]
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: CameraApp.timer === modelData.s
                    width: tl.implicitWidth + 20; height: 28; radius: Tokens.smallR
                    color: on ? Tokens.segOn : Tokens.segBg
                    border.width: 1; border.color: on ? Tokens.segBorder : "transparent"
                    Text { id: tl; anchors.centerIn: parent; text: modelData.l; color: parent.on ? Tokens.segOnInk : Tokens.segInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.timer = modelData.s }
                }
            }
        }

        // ---- right: the tools
        Row {
            visible: !ctl.taking
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            ToolButton {
                visible: ctl.mode === "photo"
                icon: Icons.timer
                command: "timer"
                label: CameraApp.timer === 0 ? qsTr("Off") : qsTr("%1 s").arg(CameraApp.timer)
                on: CameraApp.timer > 0
                tip: qsTr("Timer: off, 3 or 10 seconds")
                onClicked: CameraApp.timer = CameraApp.timer === 0 ? 3 : CameraApp.timer === 3 ? 10 : 0
            }
            ToolButton {
                visible: ctl.mode === "qr"
                icon: Icons.picture
                command: "readPicture"
                label: qsTr("From a picture")
                tip: qsTr("Drop a picture on the window to read its code")
                onClicked: CameraApp.message(qsTr("Drop a picture with a code on the window."))
            }
            ToolButton {
                visible: ctl.mode === "qr" || ctl.mode === "mirror"
                icon: Icons.light
                command: "light"
                label: qsTr("Light")
                on: ctl.mode === "mirror"
                tip: qsTr("Light your face with the screen")
                onClicked: CameraApp.mode = ctl.mode === "mirror" ? "photo" : "mirror"
            }
            ToolButton {
                visible: ctl.mode === "photo" || ctl.mode === "video"
                icon: Icons.flip
                command: "flip"
                label: qsTr("Flip")
                on: CameraApp.flip
                tip: qsTr("Show the picture as in a mirror (photos are always saved the right way round)")
                onClicked: CameraApp.flip = !CameraApp.flip
            }
            ToolButton {
                visible: ctl.mode !== "qr"
                icon: Icons.grid
                command: "grid"
                label: qsTr("Grid")
                on: CameraApp.grid
                onClicked: CameraApp.grid = !CameraApp.grid
            }
            ToolButton {
                icon: Icons.camera
                command: "cameras"
                label: ({ front: qsTr("Built-in"), back: qsTr("Back", "the camera on the back"), usb: qsTr("USB") })[CameraApp.current.place] || qsTr("Camera")
                tip: qsTr("Cameras")
                onClicked: ctl.camerasClicked()
            }
        }
    }

    // Contacts' sheet: what Contacts gets
    Row {
        visible: ctl.taking
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 6
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; path: Icons.lock; color: Tokens.muted }
        Text { text: qsTr("Contacts gets only the picture you keep. It never sees the camera."); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }

    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string tip: ""
        property string command: ""
        signal clicked()
        anchors.verticalCenter: parent.verticalCenter
        width: 44; height: 44; radius: 22
        color: rbMouse.containsMouse ? Tokens.hover : Tokens.toolBg
        border.width: 1; border.color: Tokens.toolBorder
        Accessible.role: Accessible.Button
        Accessible.name: tip
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.1; path: rb.icon; color: Tokens.ink }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; command: rb.command; text: rb.tip }
    }
}
