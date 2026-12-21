import QtQuick
import Zirah.Ui
import Zirah.Shell

// The red recording or sharing light in the top bar, opened: what records
// or sees the screen, since when, and Stop. (Remote desktop has its own
// "Screen shared" panel, ScreenSharedPanel.qml.)
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    width: 340
    height: col.implicitHeight + 32
    focus: true

    function since(secs) { return Say.date(new Date(secs * 1000), "hh:mm") }

    Column {
        id: col
        x: 16; y: 16
        width: parent.width - 32
        spacing: 12
        Repeater {
            // Casting has its own rose light and card (CastingPanel.qml)
            model: Capture.sessions.filter(s => s.kind !== "casting")
            delegate: Row {
                required property var modelData
                readonly property bool rec: modelData.kind === "recording"
                width: col.width
                spacing: 12
                Rectangle {
                    width: 38; height: 38
                    radius: panel.square ? 0 : 9
                    color: Qt.alpha(panel.t.danger, panel.mono ? 0 : 0.14)
                    border.width: panel.mono ? 1 : 0
                    border.color: panel.t.danger
                    // A record button, or a screen
                    PathIcon { anchors.centerIn: parent; size: 22; color: panel.t.danger
                               path: rec ? "M12 4a8 8 0 1 0 0 16a8 8 0 1 0 0-16z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z" : "M3 4h18v12H3z M8 20h8 M12 16v4" }
                }
                Column {
                    width: parent.width - 38 - (stopOne.visible ? stopOne.width + 12 : 0) - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: rec ? qsTr("Screenshot is recording the screen")
                                  : modelData.kind === "sharing" || modelData.kind === "friend" ? qsTr("%1 sees your screen").arg(modelData.label)
                                  : qsTr("%1 is capturing the screen").arg(modelData.label)
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: rec ? qsTr("Recording · %1").arg(Say.digits(modelData.time))
                                  : modelData.kind === "friend" ? qsTr("Help from a friend · since %1").arg(panel.since(modelData.since))
                                  : qsTr("Screen sharing · since %1").arg(panel.since(modelData.since))
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                        font.features: { "tnum": 1 }
                    }
                }
                PushButton {
                    id: stopOne
                    visible: modelData.kind !== "other"
                    anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12; padding: 12
                    danger: true
                    text: qsTr("Stop")
                    onClicked: { if (rec) Capture.stopRecording(); else if (modelData.kind === "friend") FriendHelp.stop(); else Capture.stopSharing(); Shell.closePanels() }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
            text: Capture.sessions.filter(s => s.kind !== "casting").length === 0 ? qsTr("Nothing records or sees your screen now.")
                  : FriendHelp.live ? qsTr("Stop ends it at once. Passwords, administrator questions, the lock screen and notifications stay covered.")
                  : Capture.sharingWith.length > 0 ? qsTr("Stop ends it at once. Apps see only what you picked, and passwords and other protected windows show black.")
                  : qsTr("Stop keeps the recording and opens it, so you can trim it before saving.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton {
                fontSize: 12; padding: 14
                text: qsTr("Screenshot & Recording settings")
                onClicked: { Shell.closePanels(); Shell.openSettingsPage("screenshot") }
            }
        }
    }
}
