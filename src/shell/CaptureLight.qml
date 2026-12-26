import QtQuick
import Zirah.Ui
import Zirah.Shell

// The red light in the top bar while something records or shares the screen
// (the canvas board "Screen recording", steps Recording and Hidden windows):
// "01:24" while Screenshot records, "Sharing with Meetly" while an app sees
// the screen through Zirah's portal. A click opens the panel (who, since
// when); the square at its end stops it at once. Drawn like the status
// area's solid capsules (StatusRow.qml), and like "Screen shared" it can't be
// hidden from the top bar.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })     // the status area's sizes (barmodel.js)
    property var pal: ({ red: "#DC2626" })       // and its colours, for the theme's red
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true

    // White on the red, near-black when the red is light (as onHue in barmodel.js)
    function onHue(hex) {
        const h = String(hex)
        if (h.length !== 7 || h[0] !== "#") return "#FFFFFF"
        const r = parseInt(h.substr(1, 2), 16) / 255, g = parseInt(h.substr(3, 2), 16) / 255, b = parseInt(h.substr(5, 2), 16) / 255
        return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.6 ? "#111827" : "#FFFFFF"
    }
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000") : pal.red
    readonly property color ink: onHue(String(pal.red))
    readonly property color edge: mono ? (night ? "#FFFFFF" : "#000000")
                                : square ? (night ? (t.style === "gray" ? "#000000" : "#0E1014") : (t.style === "gray" ? "#808080" : "#6E7280"))
                                : "transparent"

    function spoken(secs) {
        const m = Math.floor(secs / 60), s = secs % 60
        return (m > 0 ? qsTr("%n minute(s)", "", m) + " " : "") + qsTr("%n second(s)", "", s)
    }
    function sharingText(names) {
        if (names.length === 1) return qsTr("Sharing with %1").arg(names[0])
        if (names.length === 2) return qsTr("Sharing with %1 and %2").arg(names[0]).arg(names[1])
        return qsTr("Sharing with %1 apps").arg(names.length)
    }
    readonly property var lights: {
        const out = []
        if (Capture.recording)
            out.push({ kind: "recording", text: Capture.recordingTime,
                       tip: qsTr("Recording, %1").arg(spoken(Capture.recordingSeconds)), stopTip: qsTr("Stop recording") })
        if (Capture.sharingWith.length)
            out.push({ kind: "sharing", text: sharingText(Capture.sharingWith),
                       tip: qsTr("%1 can see your screen").arg(Capture.sharingWith.join(", ")), stopTip: qsTr("Stop sharing") })
        // A friend who helps sees it (src/friend)
        if (FriendHelp.live)
            out.push({ kind: "friend", text: qsTr("Screen shared"), tip: qsTr("%1 can see your screen").arg(FriendHelp.name), stopTip: qsTr("Stop") })
        // Anything else the plugin let capture (a test program): shown, without Stop
        const others = Capture.sessions.filter(s => s.kind === "other")
        if (others.length)
            out.push({ kind: "other", text: others[0].label, tip: qsTr("%1 is capturing the screen").arg(others[0].label), stopTip: "" })
        return out
    }

    Repeater {
        model: light.lights
        delegate: Item {
            id: cap
            required property var modelData
            readonly property bool canStop: modelData.kind !== "other"
            width: inner.implicitWidth + 10 + (canStop ? 4 : 10)
            height: light.sz.cap
            Accessible.role: Accessible.Button
            Accessible.name: modelData.tip

            Rectangle {
                anchors.fill: parent
                radius: light.square ? 0 : light.mono ? 3 : height / 2
                color: light.fill
                border.width: light.mono || light.square ? 1 : 0
                border.color: light.edge
                // Gel's capsules are glossy: lighter at the top
                Rectangle {
                    visible: light.t.style === "gel"
                    anchors.fill: parent; anchors.margins: 1
                    radius: Math.max(0, parent.radius - 1)
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.45) }
                        GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0) }
                    }
                }
                Rectangle {
                    visible: open.containsMouse && !stop.containsMouse
                    anchors.fill: parent
                    radius: parent.radius
                    color: Qt.alpha(light.ink, 0.12)
                }
            }
            // Opens the panel: who, since when, Stop
            MouseArea {
                id: open
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: light.act("capture")
            }
            HoverTip { target: open; hovered: open.containsMouse && !stop.containsMouse; text: cap.modelData.tip }
            Row {
                id: inner
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8
                    radius: light.square ? 0 : 4
                    color: light.ink
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: cap.modelData.text
                    color: light.ink
                    font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font); font.weight: Font.DemiBold
                    font.features: { "tnum": 1 }
                }
                // Stop, in one click
                Rectangle {
                    visible: cap.canStop
                    anchors.verticalCenter: parent.verticalCenter
                    width: light.sz.cap - 8; height: width
                    radius: light.square ? 0 : light.mono ? 2 : width / 2
                    color: Qt.alpha(light.ink, stop.containsMouse ? 0.4 : 0.25)
                    Accessible.role: Accessible.Button
                    Accessible.name: cap.modelData.stopTip
                    Rectangle { anchors.centerIn: parent; width: 7; height: 7; radius: light.square || light.mono ? 0 : 1; color: light.ink }
                    MouseArea {
                        id: stop
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: cap.modelData.kind === "recording" ? Capture.stopRecording() : cap.modelData.kind === "friend" ? FriendHelp.stop() : Capture.stopSharing()
                    }
                    HoverTip { target: stop; hovered: stop.containsMouse; text: cap.modelData.stopTip }
                }
            }
        }
    }
}
