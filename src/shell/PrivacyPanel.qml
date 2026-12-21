import QtQuick
import Zirah.Ui
import Zirah.Shell

// The panel under the top bar's camera and microphone capsule (canvas board
// "Camera for other apps › While the camera is on"): who uses the camera and
// the microphone now, with Stop (PipeWire streams: the link is taken away) or
// Quit (a program that opened the camera itself can't be cut off mid-way),
// Mute for the microphone, today's uses as a small timeline, and Privacy.
Item {
    id: panel
    implicitWidth: 360
    implicitHeight: col.implicitHeight + 28
    readonly property var t: Theme.t
    readonly property var priv: Shell.privacy || ({})
    readonly property bool mono: t.style === "mono"
    readonly property color camC: mono ? "#000000" : ({ Glass: "#4ADE80", Gel: "#1E9E48", "Unix Classic": "#3F6E4C", "Gray Classic": "#008000" })[Theme.name] || "#16A34A"
    readonly property color micC: mono ? "#000000" : ({ Glass: "#FB923C", Gel: "#E35B0E", "Unix Classic": "#94562A", "Gray Classic": "#800000" })[Theme.name] || "#EA580C"
    property var direct: []
    property var uses: []
    function refresh() { direct = CameraGuard.directUsers(); uses = CameraGuard.todayUses() }
    Component.onCompleted: refresh()
    Connections { target: Shell; function onOpenPanelChanged() { if (Shell.openPanel === "privacy") panel.refresh() } }
    Timer { interval: 3000; repeat: true; running: Shell.openPanel === "privacy"; onTriggered: panel.refresh() }

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 10
        Text { text: qsTr("In use now"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }

        Repeater {
            model: [panel.priv.camera ? { what: "camera", label: qsTr("Camera · %1").arg(panel.priv.by || qsTr("an app")), c: panel.camC } : null,
                    panel.priv.mic ? { what: "mic", label: qsTr("Microphone · %1").arg(panel.priv.by || qsTr("an app")), c: panel.micC } : null].filter(x => x)
            delegate: Rectangle {
                required property var modelData
                readonly property bool directCam: modelData.what === "camera" && panel.direct.length > 0
                width: col.width; height: 54
                radius: panel.t.popRadius === 0 ? 0 : 10
                color: Qt.rgba(Qt.color(modelData.c).r, Qt.color(modelData.c).g, Qt.color(modelData.c).b, panel.mono ? 0 : 0.1)
                border.width: 1; border.color: Qt.rgba(Qt.color(modelData.c).r, Qt.color(modelData.c).g, Qt.color(modelData.c).b, panel.mono ? 1 : 0.3)
                Rectangle {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: 15; color: modelData.c
                    PathIcon {
                        anchors.centerIn: parent; size: 16; lineWidth: 2; color: "#FFFFFF"
                        path: modelData.what === "camera" ? "M3 7a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M16 10l5-3v10l-5-3"
                                                          : "M9 6a3 3 0 0 1 6 0v6a3 3 0 0 1-6 0z M5.5 11a6.5 6.5 0 0 0 13 0 M12 17.5V21"
                    }
                }
                Column {
                    x: 50; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 50 - action.width - 16
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.label; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: modelData.what === "mic" ? qsTr("Mute silences every microphone")
                              : directCam ? qsTr("%1 opened the camera itself: it can only be quit").arg(panel.direct.join(", "))
                              : qsTr("Through PipeWire, so Stop cuts it off")
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
                FButton {
                    id: action
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    text: modelData.what === "mic" ? qsTr("Mute") : directCam ? qsTr("Quit it") : qsTr("Stop")
                    danger: modelData.what === "camera"
                    onClicked: {
                        if (modelData.what === "mic") CameraGuard.muteMicrophones()
                        else if (parent.directCam) for (const n of panel.direct) CameraGuard.quitProgram(n)
                        else CameraGuard.stopCamera()
                    }
                }
            }
        }
        Text {
            visible: !panel.priv.camera && !panel.priv.mic
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("No app is using the camera or a microphone.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
        }

        // Today, as a small timeline (06:00 to now)
        Text { text: qsTr("Earlier today"); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; visible: panel.uses.length > 0 }
        Rectangle {
            visible: panel.uses.length > 0
            width: parent.width; height: 14 + 14 * Math.min(4, panel.uses.length)
            radius: panel.t.popRadius === 0 ? 0 : 8
            color: Theme.c.card
            border.width: 1; border.color: Theme.c.cardBorder
            Repeater {
                model: panel.uses.slice(0, 4)
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    x: 8 + (parent.width - 16) * modelData.from
                    y: 7 + index * 14
                    width: Math.max(4, (parent.width - 16) * (modelData.to - modelData.from)); height: 8
                    radius: 4
                    color: modelData.what === "camera" ? panel.camC : modelData.what === "mic" ? panel.micC : panel.t.accent
                }
            }
        }
        Repeater {
            model: panel.uses.slice(0, 4)
            delegate: Row {
                required property var modelData
                width: col.width
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: modelData.what === "camera" ? panel.camC : modelData.what === "mic" ? panel.micC : panel.t.accent }
                Text { leftPadding: 6; width: col.width * 0.55; elide: Text.ElideRight; text: modelData.app + " · " + modelData.whatLabel; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
                Text { width: col.width * 0.45 - 8; horizontalAlignment: Text.AlignRight; text: modelData.span; color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
        Text {
            text: qsTr("Privacy settings…"); color: panel.t.accent
            font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.togglePanel(""); Shell.openSettingsPage("privacy/camera") } }
        }
    }
}
