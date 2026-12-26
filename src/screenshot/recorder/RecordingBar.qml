import QtQuick
import QtQuick.Window
import QtMultimedia
import Zirah.Ui

// The recording bar (board "ScreenshotRecord", step Recording): the time,
// pause, stop, drawing on the screen (on/off, pen colour, clear), the camera
// bubble, the microphone with its level, and the sound from apps. It sits
// above the recorded area (inside its top edge when there's no room) on a
// layer surface whose namespace starts with zirah-capture-hidden, so the
// capture plugin leaves it out of the recording.
//
// The surface is sized once, before it shows, with room under the bar for
// the pen colours and a hint; only the bar (and the colours while open)
// take the pointer.
Window {
    id: win
    required property RecordingState ui
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    transientParent: null
    visible: false
    title: "Recording bar"     // for tests; Wayfire knows layer surfaces by their namespace

    readonly property var t: Theme.t
    readonly property bool square: t.winRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property int barH: 44
    readonly property int pad: 10                 // room for the shadow
    readonly property color red: t.danger
    readonly property color ink: t.text
    property bool paletteOpen: false
    property string hint: ""

    MediaDevices { id: devices }
    readonly property bool hasCamera: devices.videoInputs.length > 0

    Component.onCompleted: {
        // Room to grow: the bar gets wider when the microphone's meter comes
        // on or the time passes an hour, and the surface can't be resized.
        width = Math.ceil(Math.max(row.implicitWidth + 16 + 64, colours.implicitWidth + 12) + 2 * pad)
        height = pad + barH + 6 + 36 + pad
        const a = ui.local, s = ui.screen
        let x = Math.round(a.x + a.width / 2 - width / 2)
        x = Math.max(0, Math.min(x, s.width - width))
        // Above the area, clear of the top bar; else just inside its top edge
        const topBar = 34
        let y = a.y - barH - 10 - pad
        if (y < topBar - pad) y = Math.max(topBar, a.y + 12) - pad
        y = Math.max(0, Math.min(y, s.height - height))
        RecorderLayer.setup(win, "zirah-capture-hidden-recbar", ui.screenName, x, y, RecorderLayer.Overlay)
        updateInput()
        visible = true
    }
    onPaletteOpenChanged: updateInput()
    function updateInput() {
        let x0 = bar.x, x1 = bar.x + bar.width, y1 = bar.y + bar.height
        if (paletteOpen) {
            // (where it is on the surface: under the pen, so across from its own x in a
            // window turned round for Urdu, Pashto or Arabic, src/language; the bar is
            // in the middle either way)
            const px = Say.rightToLeft ? win.width - palette.x - palette.width : palette.x
            x0 = Math.min(x0, px); x1 = Math.max(x1, px + palette.width)
            y1 = palette.y + palette.height
        }
        RecorderLayer.setInputRect(win, Math.floor(x0), Math.floor(bar.y), Math.ceil(x1 - x0), Math.ceil(y1 - bar.y))
    }

    function clock(s) {
        s = Math.floor(s)
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        const two = (n) => (n < 10 ? "0" : "") + n
        return h > 0 ? h + ":" + two(m) + ":" + two(sec) : two(m) + ":" + two(sec)
    }

    // One of the bar's buttons: a line icon, "on" in the selection colour
    component BarButton: Rectangle {
        id: b
        property string label: ""
        property string path: ""
        property bool on: false
        property bool enabled: true
        default property alias extra: extras.data
        signal clicked()
        readonly property color fg: on ? win.t.selText : win.t.text
        height: 32
        width: Math.max(32, content.implicitWidth + 12)
        radius: win.square ? 0 : 6
        color: on ? win.t.selBg : (mouse.pressed ? win.t.press : (mouse.containsMouse && enabled ? win.t.hover : "transparent"))
        opacity: enabled ? 1 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.checked: on
        Row {
            id: content
            anchors.centerIn: parent
            spacing: 5
            PathIcon { visible: b.path !== ""; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; color: b.fg; path: b.path }
            Row { id: extras; anchors.verticalCenter: parent.verticalCenter; spacing: 5 }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: b.enabled
            onContainsMouseChanged: if (containsMouse) win.hint = b.label; else if (win.hint === b.label) win.hint = ""
            onClicked: b.clicked()
        }
        // What it does, after a moment
        HoverTip { target: b; hovered: mouse.containsMouse; text: b.label }
    }
    component Separator: Rectangle { width: 1; height: 22; color: win.t.divider; anchors.verticalCenter: parent.verticalCenter }

    Glass {
        id: bar
        kind: "pop"
        radius: win.square ? 0 : 12
        x: Math.round((win.width - width) / 2)
        y: win.pad
        width: row.implicitWidth + 16
        height: win.barH
        onXChanged: win.updateInput()
        onWidthChanged: win.updateInput()

        Row {
            id: row
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            // The time, with the red dot (hollow and blinking while paused)
            Item {
                width: timeRow.implicitWidth + 14
                height: 32
                Accessible.role: Accessible.StaticText
                Accessible.name: Recorder.paused ? qsTr("Paused at %1").arg(timeText.text) : qsTr("Recording, %1").arg(timeText.text)
                Row {
                    id: timeRow
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Rectangle {
                        id: dot
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10; height: 10; radius: win.square ? 0 : 5
                        color: Recorder.paused ? "transparent" : win.red
                        border.width: Recorder.paused ? 2 : 0
                        border.color: win.red
                        SequentialAnimation on opacity {
                            running: Recorder.paused && !Theme.reduceMotion
                            loops: Animation.Infinite
                            onRunningChanged: if (!running) dot.opacity = 1
                            NumberAnimation { to: 0.25; duration: Theme.durBreath }
                            NumberAnimation { to: 1; duration: Theme.durBreath }
                        }
                    }
                    Text {
                        id: timeText
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.clock(Recorder.elapsed)
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        font.features: { "tnum": 1 }
                    }
                }
            }
            BarButton {
                label: Recorder.paused ? (Recorder.locked ? qsTr("Paused while the screen is locked") : qsTr("Resume")) : qsTr("Pause")
                path: Recorder.paused ? "" : "M8 5v14 M16 5v14"
                enabled: !Recorder.locked
                onClicked: Recorder.togglePause()
                PlayGlyph { visible: Recorder.paused; size: 17; color: win.t.text }
            }
            BarButton {
                label: qsTr("Stop and save")
                onClicked: Recorder.stop()
                Rectangle { width: 12; height: 12; color: win.red; radius: win.square ? 0 : 1.5 }
            }
            Separator {}
            BarButton {
                label: win.ui.drawing ? qsTr("Stop drawing (Esc)") : qsTr("Draw on the screen")
                path: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4"
                on: win.ui.drawing
                onClicked: { win.ui.drawing = !win.ui.drawing; win.paletteOpen = false }
            }
            BarButton {
                id: penButton
                label: qsTr("Pen colour")
                onClicked: win.paletteOpen = !win.paletteOpen
                Rectangle {
                    width: 13; height: 13; radius: win.square ? 0 : 6.5
                    color: win.ui.penColor
                    // A white or black pen still shows on the bar
                    border.width: 1
                    border.color: Qt.rgba(win.ink.r, win.ink.g, win.ink.b, 0.35)
                }
            }
            BarButton {
                label: qsTr("Clear drawings")
                path: "M4 20h16 M7 16l9-11 4 4-8 7H7z"
                onClicked: win.ui.clearCount = win.ui.clearCount + 1
            }
            Separator {}
            BarButton {
                label: win.hasCamera ? (win.ui.camera ? qsTr("Hide the camera") : qsTr("Show the camera")) : qsTr("No camera found")
                path: "M3 7h12v10H3z M15 10.5l6-3v9l-6-3"
                on: win.ui.camera
                enabled: win.hasCamera || win.ui.camera
                onClicked: win.ui.camera = !win.ui.camera
            }
            BarButton {
                id: micButton
                label: Recorder.microphone ? qsTr("Microphone on") : qsTr("Microphone off")
                path: "M9 4a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0 M12 18v3" + (Recorder.microphone ? "" : " M4 3l16 18")
                on: Recorder.microphone
                onClicked: Recorder.microphone = !Recorder.microphone
                // The level: five bars, lit from the left
                Row {
                    visible: Recorder.microphone
                    height: 14
                    spacing: 2
                    Repeater {
                        model: [6, 10, 14, 9, 4]
                        delegate: Rectangle {
                            required property int index
                            required property int modelData
                            anchors.bottom: parent.bottom
                            width: 3; height: modelData; radius: win.square ? 0 : 1
                            readonly property bool lit: index < Math.round(Recorder.micLevel * 5)
                            color: lit ? (win.mono ? micButton.fg : win.t.okDot) : micButton.fg
                            opacity: lit ? 1 : 0.3
                        }
                    }
                }
            }
            BarButton {
                label: Recorder.appSound ? qsTr("Sound from apps on") : qsTr("Sound from apps off")
                path: "M4 9h4l5-4v14l-5-4H4z" + (Recorder.appSound ? " M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12" : " M16 9l5 6 M21 9l-5 6")
                on: Recorder.appSound
                onClicked: Recorder.appSound = !Recorder.appSound
            }
        }
    }

    // Pen colours, under the pen button
    Glass {
        id: palette
        kind: "pop"
        radius: win.square ? 0 : 10
        visible: win.paletteOpen
        width: colours.implicitWidth + 12
        height: 34
        x: Math.max(0, Math.min(win.width - width, bar.x + row.x + penButton.x + penButton.width / 2 - width / 2))
        y: bar.y + bar.height + 6
        Row {
            id: colours
            anchors.centerIn: parent
            spacing: 6
            Repeater {
                model: win.mono ? ["#000000", "#FFFFFF"]
                                : ["#DC2626", "#F59E0B", "#16A34A", "#2563EB", "#7C3AED", "#FFFFFF", "#0F172A"]
                delegate: Rectangle {
                    id: penDot
                    required property string modelData
                    readonly property bool chosen: Qt.colorEqual(win.ui.penColor, modelData)
                    readonly property string name: ({ "#000000": qsTr("Black"), "#FFFFFF": qsTr("White"), "#DC2626": qsTr("Red"), "#F59E0B": qsTr("Amber"),
                                                      "#16A34A": qsTr("Green"), "#2563EB": qsTr("Blue"), "#7C3AED": qsTr("Purple"), "#0F172A": qsTr("Black") })[modelData] || modelData
                    width: 22; height: 22; radius: win.square ? 0 : 11
                    color: modelData
                    border.width: chosen ? 2 : 1
                    border.color: chosen ? win.ink : Qt.rgba(win.ink.r, win.ink.g, win.ink.b, 0.3)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: name
                    Accessible.checked: chosen
                    MouseArea {
                        id: penMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { win.ui.penColor = parent.modelData; win.ui.drawing = true; win.paletteOpen = false }
                    }
                    HoverTip { target: penDot; hovered: penMouse.containsMouse; text: penDot.name }
                }
            }
        }
    }

    // What went wrong with the sound (while no button is pointed at: its tip says what it does)
    Rectangle {
        readonly property string text: win.hint === "" ? Recorder.soundProblem : ""
        visible: !win.paletteOpen && text !== ""
        x: Math.round((win.width - width) / 2)
        y: bar.y + bar.height + 8
        width: hintText.implicitWidth + 16
        height: 22
        radius: win.square ? 0 : 5
        color: win.mono ? (Theme.dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
        Text {
            id: hintText
            anchors.centerIn: parent
            text: parent.text
            color: win.mono && Theme.dark ? "#000000" : "#FFFFFF"
            font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    Repainter { id: repaint }
}
